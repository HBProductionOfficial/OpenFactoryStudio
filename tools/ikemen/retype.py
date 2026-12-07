"""The program gives Ikemen GO projects the type, max and list of an overlay param that names a syntax.xml param.
Only wider Ikemen GO readings go in; a narrower one is left alone, so no new error comes from it."""
import re

# Keys whose value Ikemen GO may give as a file name instead of numbers ("font = f.fnt, 0").
FREE_KEYS = re.compile(r'(^|\.)font\d*$')
NUMBERS = re.compile(r'(int|float)(\d?)$')
EXPRESSIONS = re.compile(r'exp(\d?)([ifb]?)$')
NO_MAX = 1024  # what the checker allows when a vector has no max
# The expression types syntax.xml has (tools/validate_syntax.py PARAM_TYPES).
EXP_NAMES = {'exp', 'expi', 'expf', 'expb', 'exp2', 'exp3', 'exp4', 'exp2i', 'exp3i', 'exp4i', 'exp2f', 'exp3f',
             'exp4f', 'exp2b', 'exp3b'}


def parse(kind):
    kind, *extra = (kind or '').split('|')
    out = {'type': kind}
    out.update(e.split('=', 1) for e in extra)
    return out


def shape(attrs):
    """None for types the checker leaves alone or checks in its own way."""
    t = attrs['type']
    m = NUMBERS.fullmatch(t)
    if m:
        return 'num', m.group(1), int(m.group(2) or 1)
    if t == 'ifloat3':
        return 'num', 'ifloat', 3
    if t == 'intvec':
        return 'num', 'int', int(attrs.get('max') or 0) or NO_MAX
    m = EXPRESSIONS.fullmatch(t)
    if m:
        return 'exp', m.group(2), int(m.group(1) or 1)
    if t == 'expvec':
        return 'exp', '', int(attrs.get('max') or 0) or NO_MAX
    return None


def kind_of(family, element, count):
    if family == 'num':
        if count == 1:
            return element
        if count <= 4:
            return '%s%d' % (element, count)
        return 'intvec' + ('' if count >= NO_MAX else '|max=%d' % count) if element == 'int' else 'any'
    name = 'exp%s%s' % ('' if count == 1 else count, element)
    if count > 4 or name not in EXP_NAMES:
        return 'expvec' + ('' if count >= NO_MAX else '|max=%d' % count)
    return name


def widen(new, old, name):
    """None when old already takes every value Ikemen GO takes."""
    if not new or new == old:
        return None
    n, o = parse(new), parse(old)
    if o['type'] in ('', 'any', 'string', 'ustring', 'file'):
        return None  # syntax.xml checks nothing
    if n['type'] == 'any':
        return 'any' if FREE_KEYS.search(name) else None
    if n['type'] == 'keyword' and o['type'] == 'keyword':
        words = o.get('list', '').split(',')
        more = [w for w in n.get('list', '').split(',') if w and w.lower() not in {x.lower() for x in words}]
        return 'keyword|list=' + ','.join(words + more) if more else None
    if n['type'] in ('string', 'ustring', 'file'):
        return n['type']  # Ikemen GO takes any text here
    ns, os_ = shape(n), shape(o)
    if (n['type'] == 'keyword' and os_ and os_[0] == 'num') or (o['type'] == 'keyword' and ns and ns[0] == 'num'):
        return new  # words where syntax.xml wants numbers, or numbers where it wants words
    if not ns or not os_:
        return None
    if ns[0] == 'exp' and os_[0] == 'num':
        # Ikemen GO reads this number as an expression: it takes expressions there, and as many values as it reads.
        element = ns[1] if ns[1] != 'i' or os_[1] == 'int' else 'f'
        return kind_of('exp', element, max(ns[2], os_[2]))
    if ns[0] != os_[0]:
        return None
    family, count = ns[0], max(ns[2], os_[2])
    pair = {ns[1], os_[1]}
    if family == 'num':
        element = 'float' if 'float' in pair else 'ifloat' if 'ifloat' in pair else 'int'
    else:
        element = 'f' if 'f' in pair else '' if '' in pair else os_[1]
    if (element, count) == (os_[1], os_[2]):
        return None
    if element == 'ifloat':
        return 'ifloat3' if count == 3 else kind_of(family, 'float', count)
    return kind_of(family, element, count)


def wider(a, b, name):
    return widen(b, a, name) or a


def changed_attrs(new, old):
    """A vector that loses its max gets max="0", which the checker reads as no limit."""
    n, o = parse(new), parse(old)
    out = []
    if n['type'] != o['type']:
        out.append(('type', n['type']))
    if n.get('max') != o.get('max') and (n['type'] in ('intvec', 'expvec')):
        out.append(('max', n.get('max', '0')))
    if n.get('list') != o.get('list') and n['type'] == 'keyword':
        out.append(('list', n.get('list', '')))
    return out
