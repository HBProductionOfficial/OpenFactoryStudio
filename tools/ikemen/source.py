import collections
import re
from pathlib import Path

from .config import GENERIC, GO_FILES, LOADERS, SELECT_SCRIPT, STRUCT_ROOTS, TYPED_READERS
from .goscan import find, match_paren, merge, parse_functions, split_args, strip_comments
from .readers import closures_of, controller_keys, finished, ini_reader_sections, section_keys, typed_keys
from .structs import parse_structs, struct_sections


def read_source(src_dir):
    """The select.def script goes in as "main.lua"."""
    root = Path(src_dir)
    src_dir = root / 'src' if (root / 'src' / 'compiler.go').exists() else root
    missing = [n for n in GO_FILES if not (src_dir / n).is_file()]
    if missing:
        raise SystemExit('Missing Ikemen GO source files in %s: %s' % (src_dir, ', '.join(missing)))
    src = {}
    for path in sorted(src_dir.glob('*.go')):
        raw = path.read_text(encoding='utf-8')
        src[path.name] = (raw, strip_comments(raw))
    script = src_dir.parent / SELECT_SCRIPT
    src['main.lua'] = (script.read_text(encoding='utf-8'),) * 2 if script.is_file() else ('', '')
    return src


def loader_part(src, funcs, gofile, fname, start, end, notes):
    f = funcs.get(fname)
    if not f:
        notes.add('loader %s not found' % fname)
        return None, None
    lines = f['body'].split('\n')
    raw = src[gofile][0].split('\n')[f['line']:f['line'] + len(lines)]
    first, last = 0, len(lines)
    for marker, is_start in ((start, True), (end, False)):
        hits = [i for i, l in enumerate(raw) if marker and l.strip() == marker]
        if marker and not hits:
            notes.add('marker "%s" not found in %s' % (marker, fname))
        elif hits:
            first, last = (hits[0], last) if is_start else (first, hits[0])
    return f, lines[first:last]


def case_chunks(lines, pattern):
    cases = [(len(m.group(1)), m.group(2), i) for i, l in enumerate(lines) for m in [re.match(pattern, l)] if m]
    top = min((c[0] for c in cases), default=0)
    for indent, labels, i in (c for c in cases if c[0] == top):
        j = i + 1
        while j < len(lines) and not re.match(r'\t{0,%d}(case |default:|\})' % indent, lines[j]):
            j += 1
        yield re.findall(r'"([^"]+)"', labels), lines[i:j]


def switch_sections(part, var, funcs, closures):
    """A case such as "turns " that tests subname[:7] == "lifebar" gives one section per test: "turns lifebar"."""
    out = {}
    for labels, chunk in case_chunks(part, r'(\t+)case ((?:"[^"]+",?\s*)+):'):
        subs = list(case_chunks(chunk[1:], r'(\t+)case len\(subname\) >= \d+ && subname\[:\d+\] == ("\w+"):'))
        for label in labels:
            for name, lines in ([(label + s[0][0], s[1]) for s in subs] if subs else [(label, chunk)]):
                keys = section_keys('\n'.join(lines), var, funcs, closures)
                if keys:
                    merge(out.setdefault(name, {}), keys)
    return out


def select_sections(lua):
    """The script matches [Options] keys as "%.<key>%s*=", so they are taken after any mode name."""
    out = {}
    options = re.findall(r"lineCase:match\('%\.(\w+)%s\*='\)", lua)
    if options:
        out['options'] = {'<name>.' + k: 'any' for k in options}
    arc = re.search(r'table\.insert\(main\.t_selStoryMode, \{([^}]*)\}\)', lua)
    if arc:
        out['storymode'] = {k: 'any' for k in re.findall(r'(\w+) =', arc.group(1))}
    return out


def helper_sections(text, helper, funcs, closures):
    out = {}
    for m in re.finditer(r'\bif (\w+), \w+ :?= %s\("([^"]+)"\); \1 != nil \{' % re.escape(helper), text):
        block = text[m.end() - 1:match_paren(text, m.end() - 1, '{', '}') + 1]
        merge(out.setdefault(m.group(2), {}), section_keys(block, m.group(1), funcs, closures))
    return out


def loader_sections(src, funcs, notes):
    kinds = collections.defaultdict(dict)
    for kind, gofile, fname, start, end, how in LOADERS:
        f, part = loader_part(src, funcs, gofile, fname, start, end, notes)
        if part is None:
            continue
        text = '\n'.join(part)
        found = re.search(r'(\w+), \w+, \w+ :?= ReadIniSection\(', text) or re.search(
            r'(\w+), \w+, \w+ :?= ReadIniSection\(', f['body'])
        var = found.group(1) if found else 'is'
        closures = closures_of(f['body'])
        if how and how.endswith('()'):
            sections = helper_sections(text, how[:-2], funcs, closures)
        elif how:
            sections = {how: section_keys(text, var, funcs, closures)}
        else:
            sections = switch_sections(part, var, funcs, closures)
        if not sections:
            notes.add('no sections found in %s' % fname)
        for s, keys in sections.items():
            merge(kinds[kind].setdefault(s, {}), keys)
    return {kind: {s: finished(keys) for s, keys in secs.items()} for kind, secs in kinds.items()}


def typed_sections(funcs, notes):
    out = {}
    for sections, _, fname in TYPED_READERS:
        f = funcs.get(fname)
        per_type, names = typed_keys(f['body'], f['params'][0], funcs) if f else ({}, {})
        if not per_type:
            notes.add('no types found in %s' % fname)
            continue
        out[sections] = ({t: finished(k) for t, k in per_type.items()}, names)
    return out


def expvalue_triggers(text):
    body = find(r'\n(func \(c \*CharCompiler\) expValue\(.*?\n\tswitch c\.token \{\n.*?)\n\}\n', text,
                'the trigger switch of expValue')
    lines = body.split('\n')
    trigs, cur, i, end = {}, None, lines.index('\tswitch c.token {'), len(lines)
    while i + 1 < end:
        i += 1
        line = lines[i]
        if line == '\t}':
            break
        if line.startswith('\tcase ') or line.startswith('\tdefault:'):
            label = line
            while not label.rstrip().endswith(':'):
                i += 1
                label += ' ' + lines[i].strip()
            cur = (set(), [])
            for n in re.findall(r'"([^"]*)"', label):
                if re.fullmatch(r'[a-z][a-z0-9_]*', n):
                    trigs[n] = cur
            continue
        if cur is None:
            continue
        cur[1].append(line)
        if re.match(r'\t\tcase "', line):
            cur[0].update(n for n in re.findall(r'"([^"]*)"', line.split(':')[0]) if re.fullmatch(r'[a-z0-9_.]+', n))
    return {n: (labels, '\n'.join(b)) for n, (labels, b) in trigs.items()}


def trigger_shape(body, labels):
    code = [l.strip() for l in body.split('\n') if l.strip()]
    if all(re.fullmatch(r'out\.append(?:Value)?\([^()]*\)', l) for l in code):
        return '', None
    text = '\n'.join(code)
    calls = {w: text.count(w) for w in ('c.oneArg(', 'c.mathFunc(', 'c.expBoolOr(', 'c.tokenizer(in)',
                                        'checkOpeningParenthesis(in)', 'checkClosingParenthesis()', 'switch ')}
    if (calls['c.oneArg('] + calls['c.mathFunc(']) == 1 and not (
            calls['c.expBoolOr('] or calls['c.tokenizer(in)'] or calls['checkOpeningParenthesis(in)']):
        one = re.search(r'c\.oneArg\(', text)
        # A fifth argument is the value used when there are no parentheses: "NumText" or "NumText(5)".
        optional = one and len(split_args(text[one.end():match_paren(text, one.end() - 1)])) > 4
        return 'nilexp' if optional else 'exp', None
    opened = calls['checkOpeningParenthesis(in)'] == 1 and calls['checkClosingParenthesis()'] == 1
    count = calls['c.expBoolOr(']
    if opened and 1 <= count <= 3 and not calls['switch '] and 'c.token == ' not in text and (
            calls['c.tokenizer(in)'] == count - 1 and text.count('if c.token != ","') == count - 1):
        return ('exp', 'exp2', 'exp3')[count - 1], None
    words = sorted(labels)
    plain = words and all(re.fullmatch(r'[a-z][a-z0-9_.]*', w) for w in words) and '\t\t\tcase ' not in body
    errors = re.search(r'\n\t\tdefault:\n\t\t\treturn bvNone\(\), Error\(', '\n' + body)
    if plain and errors and calls['switch '] == 1 and not count and 'switch c.token {' in text:
        if not opened and calls['c.tokenizer(in)'] == 1 and code[0] == 'c.token = c.tokenizer(in)':
            return 'keyword', words
        if opened and calls['c.tokenizer(in)'] == 1 and code[0].startswith('if err := c.checkOpeningParenthesis(in)'):
            return 'const', words
    return 'any', None


def extract(src):
    notes = set()
    funcs, structs = {}, {}
    for name, (_, text) in sorted(src.items()):
        if name.endswith('.go'):
            funcs.update(parse_functions(text))
            structs.update(parse_structs(text))
    comp = src['compiler.go'][1]
    scmap = find(r'c\.scmap = map\[string\]scFunc\{(.*?)\n\t\}', comp, 'the state controller table')
    controllers, flags = {}, {}
    for name, func in re.findall(r'"(\w+)":\s*c\.(\w+),', scmap):
        keys = finished(controller_keys(funcs, 'CharCompiler.' + func, {}, notes, set()))
        controllers[name] = {k: t for k, t in keys.items() if not GENERIC.match(k)}
        # Values a controller compares with, such as the AssertSpecial flags.
        body = funcs.get('CharCompiler.' + func, {}).get('body', '')
        flags[name] = {n.lower() for n in re.findall(r'\bcase "([^"]+)"', body)}
    statedef = finished(controller_keys(funcs, 'CharCompiler.stateDef', {}, notes, set()))
    tmap = find(r'var triggerMap = map\[string\]int\{(.*?)\n\}', src['compiler.go'][0], 'the trigger table')
    redirects, group = set(), ''
    for line in tmap.split('\n'):
        group = line.strip()[2:].strip() if line.strip().startswith('//') else group
        m = re.match(r'\s*"(\w+)":', line)
        if m and 'redirect' in group.lower():
            redirects.add(m.group(1))
    cases = expvalue_triggers(comp)
    trigs = {n: labels for n, (labels, _) in cases.items()}
    shapes = {n: trigger_shape(body, labels) for n, (labels, body) in cases.items()}
    for name in re.findall(r'^\s*"(\w+)":', tmap, re.M):
        trigs.setdefault(name, set())
    air = sorted(set(re.findall(r'\bline\[:\d+\] == "([^"]+)"', src['anim.go'][1])))
    files = loader_sections(src, funcs, notes)
    for kind, root, loader in STRUCT_ROOTS:
        files[kind] = struct_sections(structs, root, notes)
        for section, keys in ini_reader_sections(funcs, funcs.get(loader, {}).get('body', '')).items():
            merge(files[kind].setdefault(section, {}), keys)
        if not files[kind]:
            notes.add('no sections found in the %s struct' % root)
    if src['main.lua'][0]:
        files['select'] = select_sections(src['main.lua'][0])
    else:
        notes.add('%s not found, select.def left out' % SELECT_SCRIPT)
    return {'controllers': controllers, 'statedef': statedef, 'flags': flags, 'redirects': redirects,
            'triggers': trigs, 'shapes': shapes, 'files': files,
            'typed': typed_sections(funcs, notes), 'air': air, 'notes': notes}
