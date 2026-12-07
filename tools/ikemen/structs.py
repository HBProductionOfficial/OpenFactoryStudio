"""Ikemen GO's iniutils.go matches "section.key.part" against the `ini:"..."` tags of its structs, one dot at a time."""
import re

from .config import ITEM_MENUS
from .goscan import match_paren, merge

INTS = {'int', 'int8', 'int16', 'int32', 'int64', 'uint8', 'uint16', 'uint32'}
FLOATS = {'float32', 'float64'}
BOOL = 'keyword|list=0,1,true,false'


def parse_tags(text):
    return dict(re.findall(r'(\w+):"([^"]*)"', text or ''))


def from_file(gotype, tags):
    """Untagged fields like *Sff and map[int]*Fnt hold data the loader makes."""
    if 'ini' in tags or isinstance(gotype, tuple):
        return True
    base = re.sub(r'^\*|^\[\d*\]|^map\[string\]\*?', '', gotype)
    return base.endswith('Properties') or (base in INTS | FLOATS | {'string', 'bool'} and '*' not in gotype)


def fields_of(body):
    """name is "" for an embedded struct; an inline struct's type is ("struct", what comes before "struct", fields)."""
    fields, pos = [], 0
    while pos < len(body):
        nl = body.find('\n', pos)
        nl = len(body) if nl < 0 else nl
        line = body[pos:nl].strip()
        inline = re.match(r'(\w+)\s+([^\s{]*?)struct \{$', line)
        if inline:
            start = pos + body[pos:nl].index('struct {') + len('struct {') - 1
            end = match_paren(body, start, '{', '}')
            tail = body.find('\n', end)
            tail = len(body) if tail < 0 else tail
            fields.append((inline.group(1), ('struct', inline.group(2), fields_of(body[start + 1:end])),
                           parse_tags(body[end + 1:tail])))
            pos = tail + 1
            continue
        code, _, tags = line.partition('`')
        words = code.split()
        if len(words) == 1 and re.fullmatch(r'\*?\w+', words[0]):
            fields.append(('', words[0].lstrip('*'), parse_tags(tags)))
        elif len(words) >= 2 and re.fullmatch(r'\w+', words[0]):
            fields.append((words[0], ''.join(words[1:]), parse_tags(tags)))
        pos = nl + 1
    return fields


def parse_structs(text):
    out = {}
    for m in re.finditer(r'^type (\w+) struct \{', text, re.M):
        end = match_paren(text, m.end() - 1, '{', '}')
        out[m.group(1)] = fields_of(text[m.end():end])
    return out


def regexp_wildcard(pattern):
    p = re.sub(r'^\^?(\(\?i\))?|\$$', '', pattern)
    # "scene(_.*)?" is [Scene] or [Scene <anything>]: a plain section name says that already.
    p = re.sub(r'\(_\.\*\)\?$', '', p)
    p = re.sub(r'_\?\[0-9\]\+|\[0-9\*?\]\+|\.\+|\.\*', '*', p)
    p = re.sub(r'\*+', '*', p)
    return p if re.fullmatch(r'[\w*-]+', p) else None


def leaf_type(gotype, key, tags):
    t = gotype.lstrip('*')
    if key.endswith('font') or 'lookup' in tags and t != 'string':
        return 'any'  # fonts may name a font file; lookups resolve paths
    if t == 'string':
        return 'file' if 'lookup' in tags else 'string'
    if t in INTS:
        return 'int'
    if t in FLOATS:
        return 'float'
    if t == 'bool':
        return BOOL
    arr = re.fullmatch(r'\[(\d+)\](\w+)', t)
    if arr:
        n, elem = int(arr.group(1)), arr.group(2)
        if elem in INTS:
            return 'int' if n == 1 else 'int%d' % n if n <= 4 else 'intvec|max=%d' % n
        if elem in FLOATS and n <= 4:
            return 'float' if n == 1 else 'float%d' % n
    # syntax.xml has no type for a list of numbers with decimals, so those stay "any".
    if t == '[]string':
        return 'string'
    if t[2:] in INTS and t.startswith('[]'):
        return 'intvec'
    return 'any'


def default_field(fields):
    """The first field without an ini name takes the struct's own value when its tag says so: Bgm []string `ini:""`."""
    first = next(((t, g) for n, t, g in fields if n and not g.get('ini')), None)
    return first[0] if first and 'ini' in first[1] else None


def value_keys(structs, gotype, key, tags, notes, depth):
    if depth > 14:
        return {}
    if isinstance(gotype, tuple):
        _, before, fields = gotype
        if before.startswith('map['):
            return map_keys(structs, ('struct', '', fields), key, tags, notes, depth)
        keys = struct_keys(structs, fields, key + '.', notes, depth + 1)
        default = default_field(fields)
        if default and not isinstance(default, tuple):
            merge(keys, {key: leaf_type(default, key, tags)})  # "snd = 500,0" in an inline struct
        return keys
    t = gotype.lstrip('*')
    m = re.fullmatch(r'map\[string\]\*?(.+)', t)
    if m:
        return map_keys(structs, m.group(1), key, tags, notes, depth)
    if t in structs:
        keys = struct_keys(structs, structs[t], key + '.', notes, depth + 1)
        default = default_field(structs[t])
        if default and not isinstance(default, tuple):
            merge(keys, {key: leaf_type(default, key, tags)})
        return keys
    return {key: leaf_type(t, key, tags)}


def map_keys(structs, elem, key, tags, notes, depth):
    if tags.get('keyfirst', '').lower() in ('true', '1', 'yes'):
        head, _, last = key.rpartition('.')
        named = (head + '.' if head else '') + '<name>.' + last
    else:
        named = key + '.<name>'
    keys = value_keys(structs, elem, named, tags, notes, depth + 1)
    # Without a name the keys set the "default" entry: "bg.angle" as well as "bg.<name>.angle".
    if not isinstance(elem, tuple) and elem.lstrip('*') not in structs:
        keys[key] = leaf_type(elem, key, tags)
    else:
        merge(keys, value_keys(structs, elem, key, tags, notes, depth + 1))
    return keys


def struct_keys(structs, fields, prefix, notes, depth=0):
    keys = {}
    for name, gotype, tags in fields:
        tag = tags.get('ini', '')
        if tag == '-':
            continue
        if not name:
            if gotype in structs:
                merge(keys, struct_keys(structs, structs[gotype], prefix, notes, depth + 1))
            continue
        if not name[0].isupper() or not from_file(gotype, tags) or ('ini' in tags and not tag):
            continue  # an empty ini name takes the value of the struct's own key (default_field)
        if tag.lower().startswith('map:'):
            part = regexp_wildcard(tag[4:])
            if not part:
                notes.add('map pattern %s of %s left out' % (tag[4:], name))
                continue
            elem = gotype if isinstance(gotype, tuple) else re.sub(r'^map\[string\]\*?', '', gotype)
            base = prefix + part.replace('*', '<name>')
            merge(keys, value_keys(structs, elem, base, {}, notes, depth + 1))
            # "font1 = file.def": a value for the entry itself goes to its default field.
            default = default_field(structs.get(elem, [])) if isinstance(elem, str) else None
            if default and not isinstance(default, tuple):
                merge(keys, {base: leaf_type(default, base, {})})
            continue
        merge(keys, value_keys(structs, gotype, prefix + (tag or name).lower(), tags, notes, depth))
    return keys


def struct_sections(structs, root, notes):
    """Map sections come out as wildcard names ("*results*screen")."""
    out = {}
    for name, gotype, tags in structs.get(root, []):
        if not name or not name[0].isupper() or tags.get('ini') == '-' or not from_file(gotype, tags):
            continue
        tag = tags.get('ini', '') or name.lower()
        section = regexp_wildcard(tag[4:]) if tag.lower().startswith('map:') else tag.lower()
        if not section:
            notes.add('section pattern %s of %s left out' % (tag, root))
            continue
        t = gotype if isinstance(gotype, tuple) else gotype.lstrip('*')
        elem = re.sub(r'^map\[string\]\*?', '', t) if isinstance(t, str) else t
        if tags.get('literal') or (isinstance(t, str) and t.startswith('map[') and elem not in structs):
            keys = {'<name>': 'any'}  # any key ("[Languages]", the literal [Glyphs] keys)
        elif isinstance(elem, tuple) or elem in structs:
            fields = elem[2] if isinstance(elem, tuple) else structs[elem]
            keys = struct_keys(structs, fields, '', notes)
        else:
            continue  # a plain field such as Def holds no keys of its own
        for menu in ITEM_MENUS:
            if any(k.startswith(menu + '.') for k in keys):
                keys[menu + '.itemname.<name>'] = 'string'  # the text the menu shows
        out[section.replace('_', ' ')] = keys
    return out
