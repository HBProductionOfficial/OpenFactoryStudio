"""A type of None means the key was only seen, not read with a known reader; finished() turns those into "any"."""
import collections
import re

from .config import HAND_PATTERNS, INI_READERS, TYPED_READERS
from .goscan import (exp_type, eval_str, key_loops, key_of, loop_env, match_paren, merge, range_filtered,
                     range_patterns, read_type, split_args, sprintf_value, switch_head, switch_keywords)

# Typed readers are scanned on their own, so a plain section never follows them.
TYPED_FUNCS = {func for _, _, func in TYPED_READERS}
# Helpers that only pass a key on; the caller knows how its value is parsed.
PASS_ON = {'stateParam', 'paramValue', 'paramValueLoose', 'stateSec'}
GO_WORDS = {'if', 'for', 'switch', 'func', 'return', 'append', 'len', 'make', 'range'}
VIA = 'via:'  # a type to look up: "via:parser" or "via:helper:key"
PRESENCE = re.compile(r'(?:_, \w+ :?= |len\()$|^\] *[!=]= *""')


def finished(keys):
    return {k: t or 'any' for k, t in keys.items()}


def parse_calls(body, data):
    d = re.escape(data)
    calls = [(m.group(1), m.group(2)) for m in re.finditer(r'\bc\.scAdd\(sc, \w+, %s, (VT_\w+), (\d+)\)' % d, body)]
    calls += [(m.group(1), m.group(2)) for m in re.finditer(r'\bc\.exprs\(%s, (VT_\w+), (\d+)\)' % d, body)]
    calls += [(m.group(1), '1') for m in re.finditer(r'\bc\.(?:argExpression|fullExpression)\(&%s, (VT_\w+)\)' % d,
                                                   body)]
    return calls


def named_closures(body):
    out = {}
    for m in re.finditer(r'(\w+) := (func\(\w+ string\) error \{)', body):
        out[m.group(1)] = body[m.start(2):match_paren(body, m.end() - 1, '{', '}') + 1]
    return out


def closure_type(text, named=None, depth=0):
    """Named closures and ones that hand the value on ("return addExclude(data)") are followed."""
    named = named or {}
    if text.strip() in named and depth < 4:
        return closure_type(named[text.strip()], named, depth + 1)
    m = re.match(r'func\((\w+) string\) error \{(.*)\}$', text.strip(), re.S)
    if not m:
        return 'any'
    data, body = m.group(1), m.group(2).strip()
    d = re.escape(data)
    handed = re.search(r'\breturn (\w+)\(%s\)' % d, body)
    if handed and len(re.findall(r'\b%s\b' % d, body)) == 1 and handed.group(1) in named and depth < 4:
        return closure_type(named[handed.group(1)], named, depth + 1)
    parser = re.fullmatch(r'return c\.(\w+)\(sc, \w+, %s\b[^()]*\)' % d, body)
    if parser and parser.group(1) != 'scAdd':
        return VIA + parser.group(1)  # build.py gives it the type syntax.xml has for that parser
    calls = parse_calls(body, data)
    rest = re.sub(r'\bc\.(?:scAdd\(sc, \w+, |exprs\(|argExpression\(&|fullExpression\(&)%s\b' % d, '', body)
    if len(set(calls)) == 1 and not re.search(r'\b%s\b' % d, rest):
        return exp_type(*calls[0])
    words = switch_keywords(body, data)
    sw = switch_head(body, data)
    if words and sw:
        after = body[match_paren(body, sw.end() - 1, '{', '}') + 1:]
        if not re.search(r'\b%s\b' % d, body[:sw.start()] + after):
            return 'keyword|list=' + ','.join(words)
    return 'any'


def range_value_type(body):
    calls = set()
    for m in re.finditer(r'for \w+, (\w+) := range is\b[^{\n]*\{', body):
        loop = body[m.end() - 1:match_paren(body, m.end() - 1, '{', '}') + 1]
        names = {m.group(1)} | set(re.findall(r'(\w+) :?= %s\s*$' % m.group(1), loop, re.M))
        calls |= {c for n in names for c in parse_calls(loop, n)}
    return exp_type(*calls.pop()) if len(calls) == 1 else 'any'


def controller_keys(funcs, name, env, notes, seen, depth=0, quiet=False):
    sig = (name, tuple(sorted(env.items())))
    if sig in seen or depth > 25 or name not in funcs:
        return {}
    seen.add(sig)
    short = name.split('.')[-1]
    body = funcs[name]['body']
    named = named_closures(body)
    env = dict(env, **loop_env(body))
    keys = dict.fromkeys(HAND_PATTERNS.get(short, []), 'any')
    quiet = quiet or short in HAND_PATTERNS
    if short != 'stateSec' and re.search(r'range is\b', body):
        found = range_patterns(body, env)
        merge(keys, dict.fromkeys(found, range_value_type(body)))
        if not found and not keys:
            notes.add('loop over all keys in ' + short)
        quiet = True
    for m in re.finditer(r'\bis\[', body):
        expr = body[m.end():match_paren(body, m.end() - 1, '[', ']')]
        val = eval_str(expr, env)
        if val is not None:
            merge(keys, {val.lower(): None if short in PASS_ON else 'any'})
        elif not quiet:
            notes.add('%s reads is[%s]' % (short, expr))
    for m in re.finditer(r'\bc\.(\w+)\(', body):
        callee = 'CharCompiler.' + m.group(1)
        args = split_args(body[m.end():match_paren(body, m.end() - 1)])
        if callee not in funcs or not args or args[0] != 'is':
            continue
        if short not in PASS_ON:
            if m.group(1) in ('paramValue', 'paramValueLoose') and len(args) >= 6:
                key, kind = eval_str(args[2], env), exp_type(args[4], args[5])
            elif m.group(1) == 'stateParam' and len(args) >= 4:
                key, kind = eval_str(args[1], env), closure_type(args[3], named)
            else:
                key = None
            if key:
                merge(keys, {key.lower(): kind})
        cenv = {p: eval_str(a, env) for p, a in zip(funcs[callee]['params'], args)}
        sub = controller_keys(funcs, callee, {k: v for k, v in cenv.items() if v is not None},
                              notes, seen, depth + 1, quiet)
        # An untyped key of a shared helper ("hitDefSub") is marked with it, so build.py can type it from syntax.xml.
        merge(keys, {k: VIA + '%s:%s' % (m.group(1), k) if t == 'any' and m.group(1) not in PASS_ON else t
                     for k, t in sub.items()})
    return keys


def closures_of(body):
    out = {}
    for m in re.finditer(r'(\w+) := func\((\w+) (string|IniSection)\b', body):
        rest = body[m.end():]
        start = rest.find('{')
        out[m.group(1)] = ('string' if m.group(3) == 'string' else 'section', m.group(2),
                           rest[start:match_paren(rest, start, '{', '}') + 1])
    for m in re.finditer(r'(\w+) := func\([^)]*\) IniSection \{', body):
        out[m.group(1)] = ('maker', '', body[m.end() - 1:match_paren(body, m.end() - 1, '{', '}') + 1])
    return out


def func_closures(body):
    out = {}
    for m in re.finditer(r'(\w+) := func\(([^)]*)\)', body):
        names, types, pending = [], [], []
        for part in split_args(m.group(2)):
            bits = part.split()
            pending.append(bits[0] if bits else '')
            if len(bits) >= 2:
                names += pending
                types += [' '.join(bits[1:])] * len(pending)
                pending = []
        start = body.find('{', m.end())
        if start >= 0 and '\n' not in body[m.end():start]:
            out[m.group(1)] = (names + pending, types + [''] * len(pending),
                               body[start:match_paren(body, start, '{', '}') + 1])
    return out


def alternatives(values):
    return values[0] if len(set(values)) == 1 else '{%s}' % '|'.join(values)


def literal_lists(chunk):
    lists, structs = {}, {}
    for m in re.finditer(r'(\w+) := \[\]string\{([^}]*)\}', chunk):
        items = [re.fullmatch(r'"((?:[^"\\]|\\.)*)"', a) for a in split_args(m.group(2))]
        if items and all(items):
            lists[m.group(1)] = [i.group(1) for i in items]
    for m in re.finditer(r'(\w+) := \[\]struct \{', chunk):
        end = match_paren(chunk, m.end() - 1, '{', '}')
        fields = [line.split()[0] for line in chunk[m.end():end].split('\n') if line.strip()]
        if chunk[end + 1:end + 2] != '{':
            continue
        rows = [split_args(e.strip()[1:-1]) for e in split_args(chunk[end + 2:match_paren(chunk, end + 1, '{', '}')])
                if e.strip().startswith('{')]
        for i, field in enumerate(fields):
            values = [re.fullmatch(r'"((?:[^"\\]|\\.)*)"', r[i]) if i < len(r) else None for r in rows]
            if rows and all(values):
                structs.setdefault(m.group(1), {})[field] = [v.group(1) for v in values]
    return lists, structs


def loop_bindings(chunk, var, calls):
    """Counters are bound as "#i", which only fmt.Sprintf reads; the key parts a closure gathers are any text."""
    out = []

    def body_of(m):
        start = chunk.find('{', m.end())
        return start, match_paren(chunk, start, '{', '}')
    for m in re.finditer(r'for (\w+) := (\d+); \1 (<=?) (\d+); \1\+\+', chunk):
        out.append(body_of(m) + ({'#' + m.group(1): '{%s..%d}' % (m.group(2), int(m.group(4)) - (m.group(3) == '<'))},))
    lists, structs = literal_lists(chunk)
    parts = {m.group(1) for m in re.finditer(r'(\w+) := (\w+)\(', chunk)
             if m.group(2) in calls and re.search(r'range %s\b' % re.escape(var), calls[m.group(2)][2])}
    for m in re.finditer(r'for (\w+)(?:, (\w+))? := range ([\w.]+)', chunk):
        index, value, target = m.groups()
        if target == var:
            continue
        env = {'#' + index: '<n>'} if index != '_' and (value or target not in parts) else {}
        item = value or index
        if target in lists:
            env[item] = alternatives(lists[target])
        elif target in structs:
            env.update({item + '.' + f: alternatives(v) for f, v in structs[target].items()})
        elif target in parts:
            env[item] = '<n>'
        out.append(body_of(m) + (env,))
    return sorted(out, key=lambda x: (x[0], -x[1]))


def bound_at(loops, pos=None):
    """With no place, the names every loop gives one value; a counter bound two ways is just a number, <n>."""
    if pos is not None:
        return {k: v for start, end, env in loops if start <= pos <= end for k, v in env.items()}
    values = collections.defaultdict(set)
    for _, _, env in loops:
        for k, v in env.items():
            values[k].add(v)
    return {k: vs.pop() if len(vs) == 1 else '<n>' for k, vs in values.items() if len(vs) == 1 or k[0] == '#'}


def sprintf_names(chunk, env, loops):
    env, out = dict(env), {}
    for m in re.finditer(r'^[ \t]*(?:if )?(\w+(?:, \w+)*) :?= (fmt\.Sprintf\(.*)$', chunk, re.M):
        names, values = [n.strip() for n in m.group(1).split(',')], split_args(m.group(2).split(';')[0])
        here = {**env, **bound_at(loops, m.start())}
        for name, value in zip(names, values) if len(names) == len(values) else ():
            found = sprintf_value(value, here)
            if found is not None:
                env[name] = here[name] = out[name] = found
    return out


def raw_type(chunk, m, var):
    """None for "is it there" tests."""
    before, after = chunk[max(0, m.start() - 12):m.start()], chunk[m.end():]
    close = after.find(']')
    if PRESENCE.search(before) or PRESENCE.match(after[close:close + 8] if close >= 0 else ''):
        return None
    if close >= 0 and re.match(r'\s*=[^=]', after[close + 1:]):
        return None  # the program sets the key itself
    wrapped = re.search(r'\b(%s)\($' % '|'.join(PARSERS), chunk[max(0, m.start() - 24):m.start()])
    if wrapped:
        return PARSERS[wrapped.group(1)]
    bound = re.search(r'(\w+)(?:, \w+)? :?= $', chunk[max(0, m.start() - 24):m.start()])
    if bound:
        return used_type(chunk, m.end(), bound.group(1))
    return 'any'


PARSERS = {'Atoi': 'int', 'Atof': 'float', 'decodeShiftJIS': 'string', 'ParseIkemenVersion': 'string',
           'ParseMugenVersion': 'string'}


def used_type(chunk, end, name):
    """Reads the body of the "if name := is[...]" it is in, or the code up to the next time name is set."""
    rest = chunk[end:end + 4000]
    line_end = rest.find('\n')
    head = rest[:line_end if line_end >= 0 else len(rest)]
    if head.rstrip().endswith('{') and re.search(r'\bif\b', chunk[max(0, end - 200):end].rsplit('\n', 1)[-1]):
        start = rest.find('{')
        scope = rest[start:match_paren(rest, start, '{', '}') + 1]
    else:
        again = re.search(r'\b%s :?= ' % re.escape(name), rest)
        scope = rest[:again.start() if again else 600]
    words = switch_keywords(scope, name)
    if words:
        return 'keyword|list=' + ','.join(words)
    uses = set(re.findall(r'\b(Atoi|Atof)\(\s*%s\s*\)' % re.escape(name), scope))
    if uses and not re.search(r'\b%s\b' % re.escape(name), re.sub(r'\b(?:Atoi|Atof)\(\s*%s\s*\)|\blen\(%s\)'
                                                                  % ((re.escape(name),) * 2), '', scope)):
        return 'float' if 'Atof' in uses else 'int'
    return 'any'


def ini_reader_keys(funcs, name):
    """A list of numbers with decimals has no syntax.xml type, so it stays "any"."""
    body = funcs[name]['body']
    calls = func_closures(body)
    keys = {}
    for m in re.finditer(r'\bcase ([^:\n]+):(.*?)(?=\n\s*(?:case |default:)|\Z)', body, re.S):
        used = [calls[c][2] for c in re.findall(r'\b(\w+)\([^()\n]*\bvalues\b', m.group(2)) if c in calls]
        if used:
            kind = 'intvec' if all('Atoi(' in u and 'Atof(' not in u for u in used) else 'any'
        else:
            kind = 'string' if re.search(r'= append\([\w.]+, values\.\.\.\)', m.group(2)) else 'any'
        for label in re.findall(r'"([^"]+)"', m.group(1)):
            keys.update({p + label: kind for p in ('', '<name>.')})
    return keys


def ini_reader_sections(funcs, body):
    out = {}
    for name in INI_READERS:
        for m in re.finditer(r'\b%s\((.*)' % name, body):
            section = re.search(r'"([^"]+)"', m.group(1))
            if name in funcs and section:
                out[section.group(1).lower()] = ini_reader_keys(funcs, name)
    return out


def section_keys(chunk, var, funcs, closures, depth=0, env=None, calls=None):
    """calls holds the local func values of the code around it (func_closures)."""
    v = re.escape(var)
    calls = {**(calls or {}), **func_closures(chunk)}
    loops = loop_bindings(chunk, var, calls)
    env = {**(env or {}), **bound_at(loops)}
    env.update(sprintf_names(chunk, env, loops))
    # In "for k := range is { sp := strings.Split(k, ".") ... }" the first part is any name.
    for loop, word in key_loops(chunk, var):
        splits = re.finditer(r'(\w+) := strings\.Split\(%s, "\."\)' % word, loop)
        env.update({s.group(1) + '[0]': '<name>' for s in splits})
    keys = {}
    for m in re.finditer(r'\b%s(?:\.([Rr]ead\w*|get\w*|LoadFile)(\()|(\[))' % v, chunk):
        open_ch = m.group(2) or m.group(3)
        args = split_args(chunk[m.end():match_paren(chunk, m.end() - 1, open_ch, ')' if open_ch == '(' else ']')])
        key = key_of(args[0], env) if args else None
        if key:
            kind = read_type(m.group(1), len(args) - 1) if m.group(1) else raw_type(chunk, m, var)
            merge(keys, {key.lower(): kind})
    if re.search(r'\b%s\.ReadAutoTypeMap\(' % v, chunk):
        merge(keys, {'<name>': 'any'})
    for m in re.finditer(r'for \w+, (\w+) := range \[\d*\]string\{([^}]*)\}', chunk):
        use = re.search(r'\b%s\.(\w+)\(%s\b([^)]*)\)' % (v, m.group(1)), chunk)
        if use or re.search(r'\b%s\[%s\]' % (v, m.group(1)), chunk):
            kind = read_type(use.group(1), len(split_args(use.group(2)))) if use else 'any'
            merge(keys, dict.fromkeys((k.lower() for k in re.findall(r'"([^"]+)"', m.group(2))), kind))
    reads_param = set()
    for name, (kind, param, body) in closures.items():
        args = call_args(chunk, name)
        if kind == 'string' and re.search(r'\b%s\[%s\]' % (v, param), body):
            reads_param.add(name)
            sw = re.search(r'switch strings\.ToLower\(%s\[%s\]\)' % (v, param), body)
            words = switch_keywords(body, '%s[%s]' % (var, param)) if sw else None
            kinds = 'keyword|list=' + ','.join(words) if words else 'any'
            found = (key_of(a[0], env) for a in args if a)
            merge(keys, {k.lower(): kinds for k in found if k})
        elif kind == 'section' and args and depth < 6:
            merge(keys, section_keys(body, param, funcs, {}, depth + 1, env))
    if depth < 6:
        merge(keys, closure_call_keys(chunk, var, funcs, closures, depth, env, calls, reads_param))
        for m in re.finditer(r'\b\w+\.(\w+) = %s\s*$' % v, chunk, re.M):
            merge(keys, stored_section_keys(m.group(1), funcs, depth))
    for name in INI_READERS:
        if name in funcs and re.search(r'\b%s\(' % name, chunk):
            merge(keys, ini_reader_keys(funcs, name))
    if depth < 6:
        merge(keys, helper_keys(chunk, var, funcs, closures, depth, env))
    if re.search(r'range (?:SortedKeys\()?%s\b' % v, chunk):
        # A loop that picks keys by a test adds only what it names; a loop with no test takes every key ([Shaders]).
        found = range_patterns(chunk, env, v)
        named = any(k.startswith('<name>.') for k in keys)
        if found or not (range_filtered(chunk, v) or named):
            merge(keys, dict.fromkeys(found or ['<name>'], 'any'))
    return keys


def call_args(chunk, name):
    return [split_args(chunk[m.end():match_paren(chunk, m.end() - 1)])
            for m in re.finditer(r'(?<![\w.])%s\(' % re.escape(name), chunk)]


def closure_call_keys(chunk, var, funcs, closures, depth, env, calls, skip):
    """The body is read again with the string parameters set to the arguments ("readATS(pPre, pre)")."""
    keys = {}
    for name, (params, types, body) in sorted(calls.items()):
        if name in skip or name in closures and closures[name][0] != 'string' or 'IniSection' in types:
            continue
        for args in call_args(chunk, name):
            bind = {p: key_of(a, env) for p, a, t in zip(params, args, types) if t == 'string'}
            bind = {p: x for p, x in bind.items() if x is not None}
            if bind:
                merge(keys, section_keys(body, var, funcs, closures, depth + 1, {**env, **bind}, calls))
    return keys


_STORED = {}  # (id(funcs), field) -> keys


def stored_section_keys(field, funcs, depth):
    """Every function that uses the field ("ac.is = is") reads it as a section."""
    memo = (id(funcs), field)
    if memo not in _STORED:
        _STORED[memo] = keys = {}
        for name in sorted(funcs):
            body = funcs[name]['body']
            for use in sorted(set(re.findall(r'\b(\w+\.%s)\b(?!\s*=[^=])' % re.escape(field), body))):
                merge(keys, section_keys(body, use, funcs, closures_of(body), depth + 1))
    return _STORED[memo]


_METHODS = {}  # id(funcs) -> {short name: ["Recv.name", ...]}
_HELPERS = {}  # (id(funcs), function, section parameter, names it gets) -> keys


def calls_with(chunk, names):
    starts = set()
    for m in re.finditer(r'\b(?:%s)\b\s*[,)(]' % '|'.join(map(re.escape, names)), chunk):
        depth, i = 0, m.start() - 1
        while i >= 0 and depth >= 0:
            depth += {')': 1, '(': -1}.get(chunk[i], 0)
            i -= 1
        if depth < 0:
            starts.add(i + 1)  # the "(" of the call around the argument
    for start in sorted(starts):
        m = re.search(r'(?:(\w*)(\.))?\b(\w+)$', chunk[max(0, start - 60):start])
        if m and m.group(3) not in GO_WORDS:
            yield (m.group(1) if m.group(2) else None), m.group(3), start + 1


def receiver_type(chunk, var):
    for pattern in (r'\b%s :?= new(\w+)\(', r'\b%s :?= &?(\w+)\{', r'\bvar %s \*?(\w+)', r'\b%s \*?(\w+)[,)]'):
        m = re.search(pattern % re.escape(var), chunk)
        if m:
            return m.group(1)
    return None


def helper_keys(chunk, var, funcs, closures, depth, env):
    """String arguments ("readLifeBar("p1.", is)") pass on as names the helper can join keys with."""
    keys = {}
    methods = _METHODS.get(id(funcs))
    if methods is None:
        methods = _METHODS[id(funcs)] = {}
        for k in sorted(funcs):
            methods.setdefault(k.split('.')[-1], []).append(k)
    for recv, call, end in calls_with(chunk, [var] + [n for n, c in closures.items() if c[0] == 'maker']):
        args = split_args(chunk[end:match_paren(chunk, end - 1)])
        makers = [closures.get(re.match(r'(\w*)', a).group(1), ('',))[0] == 'maker' and '(' in a for a in args]
        pos = next((i for i, a in enumerate(args) if a == var or makers[i]), None)
        if pos is None:
            continue
        # resolveLifebarPrefixOperators also takes "p*." and "p1|p2." for "p1.", so the number becomes a wildcard.
        operators = makers[pos] and 'PrefixOperators(' in closures[re.match(r'(\w*)', args[pos]).group(1)][2]
        base = re.match(r'\w+\("(\w+)"', args[pos]) if operators else None
        numbered = r'^%s\d+\.$' % re.escape(base.group(1)) if base else None
        names = [call]
        if recv is not None:
            # The receiver type's method, else every one of that name ("l.Read" may be Layout.Read or AnimLayout.Read).
            names = [k for k in methods.get(call, []) if '.' in k]
            own = ('%s.%s' % (receiver_type(chunk, recv), call)).lower() if recv else None
            names = [k for k in names if k.lower() == own] or names
        for name in (n for n in names if n in funcs and n not in TYPED_FUNCS):
            f = funcs[name]
            if pos < len(f['params']) and f['types'][pos] == 'IniSection':
                cenv = {}
                for p, a, t in zip(f['params'], args, f['types']):
                    value = key_of(a, env) if t == 'string' else None
                    if value is not None:
                        cenv[p] = re.sub(numbered, base.group(1) + '<name>.', value) if numbered else value
                memo = (id(funcs), name, f['params'][pos], tuple(sorted(cenv.items())))
                if memo not in _HELPERS:
                    _HELPERS[memo] = {}  # a helper that reaches itself again adds nothing
                    _HELPERS[memo] = section_keys(f['body'], f['params'][pos], funcs, closures_of(f['body']),
                                                  depth + 1, cenv)
                merge(keys, _HELPERS[memo])
                if len(names) == 1:
                    break
    return keys


def type_switch(body):
    for m in re.finditer(r'\bswitch [^{\n]*\{', body):
        end = match_paren(body, m.end() - 1, '{', '}') + 1
        lines = body[m.start():end].split('\n')
        marks = [(i, len(c.group(1))) for i, l in enumerate(lines)
                 for c in [re.match(r'(\t+)(?:case .*|default):\s*$', l)] if c]
        top = min((ind for _, ind in marks), default=0)
        cuts = [i for i, ind in marks if ind == top] + [len(lines)]
        names, flags = {}, {}
        for a, b in zip(cuts, cuts[1:]):
            case = '\n'.join(lines[a:b])
            t = re.search(r'\._type = [A-Za-z]+_(\w+)', case)
            if t:
                names[t.group(1).lower()] = t.group(1)
                flags[t.group(1).lower()] = set(re.findall(r'\b(\w+) = true\b', case))
        if names:
            return m.start(), end, names, flags
    return None


def branch_types(cond, names, flags, claimed, chain_flags, first):
    """None when the first condition is not about the type."""
    eq = re.fullmatch(r'\w+\._type (==|!=) [A-Za-z]+_(\w+)', cond)
    if cond in {f for fs in flags.values() for f in fs}:
        chain_flags.add(cond)
        return {t for t in names if cond in flags[t]}
    if eq:
        t = eq.group(2).lower()
        return {t} if eq.group(1) == '==' else set(names) - {t} - claimed
    if first:
        return None
    # A last "else" after flag tests runs for the types that set none of those flags.
    return {t for t in names if not flags[t] & chain_flags} - claimed if chain_flags else set(names) - claimed


def typed_keys(body, var, funcs):
    found = type_switch(body)
    if not found:
        return {}, {}
    start, end, names, flags = found
    rest = body[:start] + body[end:]
    per_type = {t: {} for t in names}
    if_re, else_re = re.compile(r'\bif ([^{\n]+?) \{'), re.compile(r'\s*else(?: if ([^{\n]+?))? \{')
    pos = 0
    while True:
        m = if_re.search(rest, pos)
        if not m:
            break
        claimed, chain_flags, cond, head, end = set(), set(), m.group(1).strip(), m, None
        while head:
            types = branch_types(cond, names, flags, claimed, chain_flags, end is None)
            if types is None:
                break
            close = match_paren(rest, head.end() - 1, '{', '}')
            keys = section_keys(rest[head.start():close + 1], var, funcs, {})
            for t in types:
                merge(per_type[t], keys)
            claimed |= types
            end = close + 1
            head = else_re.match(rest, end)
            cond = (head.group(1) or '').strip() if head else ''
        if end is None:
            pos = m.end()
            continue
        rest = rest[:m.start()] + rest[end:]
        pos = m.start()
    common = section_keys(rest, var, funcs, {})
    common.pop('type', None)
    return {t: merge(dict(common), keys) for t, keys in per_type.items()}, names
