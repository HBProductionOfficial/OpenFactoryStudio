import re

GO_TOKENS = re.compile(r'"(?:\\.|[^"\\\n])*"|`[^`]*`|\'(?:\\.|[^\'\\\n])*\'|//[^\n]*|/\*.*?\*/', re.S)
FUNC_RE = re.compile(r'^func (?:\(\w+ \*?(\w+)\) )?(\w+)\(', re.M)
LOOP_RE = re.compile(r'for (\w+) := (\d+); \1 (<=?) (\d+); \1\+\+')
SPRINTF_RE = re.compile(r'(\w+) := fmt\.Sprintf\("([^"%]*)%[dv]([^"]*)", (\w+)\)')
REGEX_KEY_RE = re.compile(r'(\w+)(?:, _)? := regexp\.(?:Must)?Compile\(["`]\^(\w+)\[0-9\][*+](\w*)\$["`]\)')

# ReadI32 and ReadF32 read as many comma-separated values as they get outputs; the type gets that count ("int2").
# The stage readers cut a number at its decimal point instead of refusing it, so they take numbers with decimals.
READ_TYPES = {'readi32': 'int', 'readi32forstage': 'float', 'readi32forstageminlength': 'float',
              'readi32csvforstage': 'intvec', 'readbool': 'int', 'readf32': 'float', 'readf32forstage': 'float',
              'gettext': 'string', 'getstring': 'string', 'loadfile': 'file'}
EXP_KINDS = {'VT_Int': 'i', 'VT_Float': 'f', 'VT_Bool': 'b'}
EXP_TYPES = {'exp2i', 'exp3i', 'exp4i', 'exp2f', 'exp3f', 'exp4f', 'exp2b', 'exp3b'}


def strip_comments(text):
    """Blank out Go comments, keeping the line numbers."""
    def repl(m):
        s = m.group(0)
        return '\n' * s.count('\n') if s.startswith('/') else s
    return GO_TOKENS.sub(repl, text)


def match_paren(text, start, open_ch='(', close_ch=')'):
    depth, i, quote = 0, start, None
    while i < len(text):
        ch = text[i]
        if quote:
            if ch == '\\' and quote != '`':
                i += 1
            elif ch == quote:
                quote = None
        elif ch in '"`\'':
            quote = ch
        elif ch == open_ch:
            depth += 1
        elif ch == close_ch:
            depth -= 1
            if depth == 0:
                return i
        i += 1
    return len(text)


def split_args(text):
    args, depth, cur, quote = [], 0, '', None
    for ch in text:
        if quote:
            quote = None if ch == quote and not cur.endswith('\\') else quote
        elif ch in '"`':
            quote = ch
        elif ch in '([{':
            depth += 1
        elif ch in ')]}':
            depth -= 1
        elif ch == ',' and depth == 0:
            args.append(cur.strip())
            cur = ''
            continue
        cur += ch
    return args + [cur.strip()] if cur.strip() else args


def parse_functions(text):
    funcs = {}
    for m in FUNC_RE.finditer(text):
        pend = match_paren(text, m.end() - 1)
        start = text.find('{\n', pend)
        end = text.find('\n}\n', start)
        sig = text[m.end():pend]
        names, types, pending = [], [], []
        for part in split_args(sig):
            bits = part.split()
            pending.append(bits[0] if bits else '')
            if len(bits) >= 2:
                names += pending
                types += [' '.join(bits[1:])] * len(pending)
                pending = []
        key = (m.group(1) + '.' if m.group(1) else '') + m.group(2)
        funcs[key] = {'params': names + pending, 'types': types + [''] * len(pending), 'sig': sig,
                      'body': text[start:end + 2], 'line': text.count('\n', 0, start)}
    return funcs


def find(pattern, text, what):
    m = re.search(pattern, text, re.S)
    if not m:
        raise SystemExit('Could not find %s in the Ikemen GO source; the tool needs an update.' % what)
    return m.group(1)


def split_plus(expr):
    parts, cur, depth, quote = [], '', 0, None
    for ch in expr:
        if quote:
            quote = None if ch == quote and not cur.endswith('\\') else quote
        elif ch in '"`':
            quote = ch
        elif ch in '([{':
            depth += 1
        elif ch in ')]}':
            depth -= 1
        elif ch == '+' and depth == 0:
            parts.append(cur.strip())
            cur = ''
            continue
        cur += ch
    return parts + [cur.strip()]


def number_value(arg, env):
    """Loops bind their counters as "#name", so only fmt.Sprintf sees them."""
    m = re.fullmatch(r'(\w+)\s*(?:\+\s*(\d+))?', arg.strip())
    value = env.get('#' + m.group(1)) if m else None
    rng = re.fullmatch(r'\{(\d+)\.\.(\d+)\}', value or '')
    if rng and m.group(2):
        shift = int(m.group(2))
        return '{%d..%d}' % (int(rng.group(1)) + shift, int(rng.group(2)) + shift)
    return value


def sprintf_value(expr, env, before=''):
    """An argument the scanner can't tell becomes <n>, but at the very start of the key the whole value is None:
    a key that starts with a wildcard would take far too many keys."""
    m = re.fullmatch(r'fmt\.Sprintf\((.*)\)', expr.strip(), re.S)
    args = split_args(m.group(1)) if m else []
    text = re.fullmatch(r'"((?:[^"\\]|\\.)*)"', args[0]) if args else None
    if not text:
        return None
    pieces = re.split(r'%[vds]', text.group(1))
    if '%' in ''.join(pieces) or len(args) < len(pieces):
        return None
    out = pieces[0]
    for arg, piece in zip(args[1:], pieces[1:]):
        value = eval_str(arg, env)
        value = value if value is not None else number_value(arg, env)
        value = '<n>' if value is None else value
        if value == '<n>' and not before + out:
            return None
        out += value + piece
    return out


def eval_str(expr, env):
    out = []
    for part in split_plus(expr):
        m = re.fullmatch(r'"((?:[^"\\]|\\.)*)"', part)
        if m:
            out.append(m.group(1))
        elif part.startswith('fmt.Sprintf('):
            value = sprintf_value(part, env, ''.join(out))
            if value is None:
                return None
            out.append(value)
        elif env.get(part) is not None:
            out.append(env[part])
        else:
            return None
    return ''.join(out)


def key_of(expr, env):
    return eval_str(expr, env)


def loop_env(body):
    loops = {m.group(1): (int(m.group(2)), int(m.group(4)) - (m.group(3) == '<'))
             for m in LOOP_RE.finditer(body)}
    return {m.group(1): '%s{%d..%d}%s' % (m.group(2), *loops[m.group(4)], m.group(3))
            for m in SPRINTF_RE.finditer(body) if m.group(4) in loops}


def range_patterns(body, env, var='is'):
    pats = []
    regexes = {m.group(1): m.group(2) + '<n>' + m.group(3) for m in REGEX_KEY_RE.finditer(body)}
    for loop, word in key_loops(body, var):
        pats += [regexes[r] for r, n in re.findall(r'(\w+)\.MatchString\((\w+)\)', loop)
                 if r in regexes and re.fullmatch(word, n)]
        # sp := strings.Split(k, "."); if len(sp) == 3 && sp[1] == "enabled" -> "<name>.enabled.<name>"
        for split in re.finditer(r'(\w+) := strings\.Split\(%s, "\."\)' % word, loop):
            parts = dict(re.findall(r'\b%s\[(\d+)\] == "(\w+)"' % split.group(1), loop))
            size = re.search(r'\blen\(%s\) == (\d+)' % split.group(1), loop)
            if parts:
                count = int(size.group(1)) if size else max(map(int, parts)) + 2
                pats.append('.'.join(parts.get(str(i), '<name>') for i in range(count)))
        limit = re.search(r'\bidx > (\d+)', loop)
        for h in re.finditer(r'strings\.HasPrefix\(', loop):
            args = split_args(loop[h.end():match_paren(loop, h.end() - 1)])
            prefix = eval_str(args[1], env) if len(args) == 2 and re.search(word, args[0]) else None
            if not prefix:
                continue
            if prefix.endswith('('):
                pats.append(prefix[:-1] + '(<n>)')
            elif limit:
                pats.append('%s{0..%s}' % (prefix, limit.group(1)))
            else:
                pats.append(prefix + '<name>')
    return pats


def key_loops(body, var):
    """The key's names are the key and what is made from it, like lowered := strings.ToLower(k)."""
    for m in re.finditer(r'for (?:_, )?(\w+)(?:, \w+)? := range (?:SortedKeys\()?%s\b[^{\n]*\{' % var, body):
        loop = body[m.end() - 1:match_paren(body, m.end() - 1, '{', '}') + 1]
        names = {m.group(1)}
        for _ in range(2):
            word = r'\b(?:%s)\b' % '|'.join(sorted(names))
            names |= {a.group(1) for a in re.finditer(r'(\w+) :?= ([^\n]*)', loop) if re.search(word, a.group(2))}
        yield loop, r'\b(?:%s)\b' % '|'.join(sorted(names))


def range_filtered(body, var='is'):
    """True when a loop over all keys of var picks keys by a test, even a test that can't be read."""
    for loop, word in key_loops(body, var):
        if re.search(r'\.MatchString\(|strings\.HasPrefix\(|%s(?:\[\d+\])?\s*[!=]= "' % word, loop):
            return True
    return False


def merge(keys, more):
    """None (seen, type unknown) gives way to any real type."""
    for k, t in more.items():
        if keys.get(k) is None:
            keys[k] = t
        elif t is not None and t != keys[k]:
            keys[k] = 'any'
    return keys


def read_type(method, outputs):
    base = READ_TYPES.get(method.lower(), 'any')
    if base == 'int' and outputs > 4:
        return 'intvec|max=%d' % outputs
    if base in ('int', 'float'):
        return base if outputs == 1 else '%s%d' % (base, outputs) if 2 <= outputs <= 4 else 'any'
    return base


def exp_type(vt, count):
    if vt == 'VT_String' and count == '1':
        return 'string'
    kind = EXP_KINDS.get(vt)
    if not kind or not count.isdigit():
        return 'any'
    name = 'exp%s%s' % ('' if count == '1' else count, kind)
    return name if count == '1' or name in EXP_TYPES else 'expvec'


def switch_head(text, value):
    v = re.escape(value)
    return re.search(r'\bswitch (?:strings\.ToLower\((?:strings\.TrimSpace\()?%s\)?\)|(?:strings\.TrimSpace\()?%s\)?)'
                     r' \{' % (v, v), text)


def switch_keywords(text, value):
    """The case labels, only when every other value is an error or does nothing, so they are the whole list."""
    m = switch_head(text, value)
    if not m:
        return None
    body = text[m.end() - 1:match_paren(text, m.end() - 1, '{', '}')]
    labels, rest = [], body
    for c in re.finditer(r'\n\s*case ([^:\n]+):', body):
        words = re.findall(r'"([^"]*)"', c.group(1))
        if not words or not all(re.fullmatch(r'[A-Za-z][A-Za-z0-9_.]*', w) for w in words):
            return None
        labels += words
    default = re.search(r'\n\s*default:(.*?)(?=\n\s*case |\Z)', rest, re.S)
    if default and not re.search(r'\breturn\b[^\n]*Error\(', default.group(1)):
        return None
    return sorted(set(labels)) or None
