import bisect
import collections
import functools
import re
import xml.etree.ElementTree as ET

from .config import MAX_NAMES, UNSURE
from .retype import widen, wider


@functools.lru_cache(maxsize=None)
def wild_re(pattern):
    return re.compile(re.escape(pattern).replace(r'\*', '.*'), re.I)


def wild(pattern, name):
    return wild_re(pattern).fullmatch(name) is not None


def covered_by(wildcard, names, by_last):
    """names is sorted and lowercase. by_last maps the part after the last dot to the names that end with it."""
    parts = wildcard.lower().split('*')
    head, tail = parts[0], parts[-1]
    if '.' in tail:
        pool = by_last.get(tail.rsplit('.', 1)[1], [])
    else:
        i = bisect.bisect_left(names, head)
        j = bisect.bisect_left(names, head + chr(0x10FFFF))  # past every name that starts with head
        pool = names[i:j]
    return [n for n in pool if n != wildcard and n.startswith(head) and n.endswith(tail)
            and len(n) >= len(head) + len(tail) and wild(wildcard, n)]


def expand(pattern):
    m = re.fullmatch(r'([\w.]+)\(.*\)', pattern)
    if m:
        return [(m.group(1), True)]
    opt = re.search(r'\[([^\[\]]*)\]', pattern)
    if opt:
        head, tail = pattern[:opt.start()], pattern[opt.end():]
        return expand(head + tail) + expand(head + opt.group(1) + tail)
    alt = re.search(r'\{([^{}]*\|[^{}]*)\}', pattern)
    if alt:
        head, tail = pattern[:alt.start()], pattern[alt.end():]
        return [x for a in alt.group(1).split('|') for x in expand(head + a + tail)]
    rng = re.search(r'\{(\d+)\.\.(\w*)\}', pattern)
    if rng:
        a, b = rng.group(1), rng.group(2)
        head, tail = pattern[:rng.start()], pattern[rng.end():]
        if b.isdigit() and int(b) - int(a) < MAX_NAMES:
            return [x for i in range(int(a), int(b) + 1) for x in expand(head + str(i) + tail)]
        return expand(head + '*' + tail)
    return [(re.sub(r'<[^<>]*>', '*', pattern), False)]


def typed_names(patterns, cover=None):
    """cover, when given, gets {wildcard: names it covers}."""
    typed = patterns if isinstance(patterns, dict) else dict.fromkeys(patterns, 'any')
    out = {}
    for p, t in sorted(typed.items()):
        for name, indexed in expand(p):
            old = out.get(name.lower())
            out[name.lower()] = (bool(old and old[0]) or indexed, t if not old or old[1] == t else 'any')
    names = sorted(out)
    by_last = collections.defaultdict(list)
    for n in names:
        by_last[n.rsplit('.', 1)[-1]].append(n)
    dropped = set()
    for w in [n for n in names if '*' in n]:
        covered = covered_by(w, names, by_last)
        if {out[n][1] for n in covered} - {out[w][1]}:
            out[w] = (out[w][0], 'any')
        dropped.update(covered)
        if cover is not None and covered:
            cover[w] = covered
    return {n: v for n, v in out.items() if n not in dropped}


def expanded_kinds(patterns):
    """Keeps wildcards and the names they cover alike."""
    typed = patterns if isinstance(patterns, dict) else dict.fromkeys(patterns, 'any')
    out = {}
    for p, t in sorted(typed.items()):
        for name, _ in expand(p):
            n = name.lower()
            out[n] = t if out.get(n, t) == t else 'any'
    return out


def names_of(patterns):
    return {n: v[0] for n, v in typed_names(patterns).items()}


class Baseline:
    def __init__(self, path):
        root = ET.parse(path).getroot()
        self.types, self.files = [], {}
        for f in root.findall('file'):
            blocks = {}
            for b in f.findall('block'):
                name, _, base = b.get('type').replace('::', ':').partition(':')
                params = b.findall('param')
                blocks[name.strip().lower()] = {
                    'name': name.strip(), 'base': base.strip(), 'deprecated': b.get('deprecated'), 'doc': b.get('doc'),
                    'params': [p.get('name') for p in params],
                    'kinds': {p.get('name').lower(): p.get('type', '') + ''.join(
                        '|%s=%s' % (a, p.get(a)) for a in ('list', 'max') if p.get(a)) for p in params},
                    'old': {p.get('name').lower(): p.get('deprecated') for p in params if p.get('deprecated')}}
            self.types.append(f.get('type'))
            self.files[f.get('type').lower()] = blocks
        self.triggers = [t.get('name') for t in root.findall('trigger')]
        self.trigger_lists = {t.get('name').lower(): t.get('list', '') for t in root.findall('trigger')}
        self.redirects = [r.get('name') for r in root.findall('redirect')]
        self.consts = {c.get('name').lower(): (c.get('name'), [x.get('name') for x in c.findall('const')])
                       for c in root.findall('consts')}

    def resolve(self, ftype, key):
        """(file type, block key) of a block's base, as SyntaxDatabase::resolveBase finds it."""
        base, ft = self.files[ftype][key]['base'], ftype
        if '.' in base and base.split('.')[0].lower() in self.files:
            ft, base = base.split('.')[0].lower(), base.split('.', 1)[1]
        blocks = self.files[ft]
        for cand in (base.lower(), key.split('>')[0] + '>' + base.lower()):
            if cand in blocks and (ft, cand) != (ftype, key):
                return ft, cand
        return next(((ft, k) for k in blocks if k.split('>')[-1] == base.lower() and '>' in k), None)

    def chain(self, ftype, key):
        out = []
        while key in self.files.get(ftype, {}) and (ftype, key) not in out and len(out) < 16:
            out.append((ftype, key))
            if not self.files[ftype][key]['base']:
                break
            ftype, key = self.resolve(ftype, key) or (None, None)
        return out

    def params(self, ftype, key):
        return [p for ft, k in self.chain(ftype, key) for p in self.files[ft][k]['params']]

    def deprecated(self, ftype, key, name):
        return next(((self.files[ft][k]['name'], self.files[ft][k]['old'][n]) for ft, k in self.chain(ftype, key)
                     for n in self.files[ft][k]['old'] if n == name or wild(n, name)), None)

    def has(self, names, name):
        return any(p.lower() == name.lower() or ('*' not in name and wild(p, name)) for p in names)

    @staticmethod
    def known(names):
        exact = {p.lower() for p in names}
        wilds = [p for p in names if '*' in p]
        return lambda n: n.lower() in exact or ('*' not in n and any(wild(p, n) for p in wilds))


class Overlay:
    def __init__(self, base, wiki):
        self.base, self.wiki = base, wiki
        self.files = collections.defaultdict(dict)   # file type: {block key: block}
        self.consts = collections.defaultdict(dict)  # group: {name: doc}
        self.redirects, self.triggers, self.skipped, self.report = {}, {}, [], []
        self.old = set()  # (file type, block, param) deprecated in syntax.xml but read by Ikemen GO
        self.retype = collections.defaultdict(dict)  # (file type, block key): {param: (kind, syntax.xml kind)}
        self.trigger_lists = {}  # M.U.G.E.N trigger: Ikemen GO's whole argument list
        # Names only the development branch has (versions.merge_release fills these).
        self.dev_triggers, self.dev_redirects, self.dev_consts = set(), set(), set()
        self.unsure = collections.defaultdict(dict)
        for where, names, reason in UNSURE:
            for w in where.lower().split():
                for n in names.split():
                    if n.startswith('@'):
                        for p in base.params('state', n[1:].lower()):
                            self.unsure[w][p.lower()] = reason
                    else:
                        self.unsure[w][n] = reason

    def cased(self, name, known, wiki_name=None):
        longer = sorted(w for k, w in self.wiki.casing.items()
                        if k.startswith(name) and len(k) > len(name) and w[len(name)].isupper())
        c = wiki_name or self.wiki.casing.get(name) or (longer[0][:len(name)] if longer else
                                                        name[:1].upper() + name[1:])
        best = max((k for k in known if 3 <= len(k) < len(c) and c.lower().startswith(k.lower())
                    and c[len(k)].isupper()), key=len, default='')
        c = best + c[len(best):]
        return c[:1].upper() + c[1:]

    def block(self, ftype, key, name, doc, inherit=None):
        new = key not in self.base.files.get(ftype, {})
        return self.files[ftype].setdefault(key, {'name': name, 'new': new, 'doc': doc if new else None,
                                                  'params': {}, 'inherit': inherit if new else None})

    def add_params(self, ftype, key, name, patterns, doc_of, block_doc=None, inherit=None):
        """inherit is the (file type, block key) a new block takes its base params from."""
        exists = key in self.base.files.get(ftype, {})
        has = Baseline.known(self.base.params(*((ftype, key) if exists else inherit or (ftype, key))))
        self.note_retypes(self.base.chain(*((ftype, key) if exists else inherit or (ftype, key))), patterns)
        found, cover = {}, {}
        for n, (indexed, kind) in sorted(typed_names(patterns, cover).items()):
            reason = self.unsure.get(key, {}).get(n)
            if has(n):
                old = exists and self.base.deprecated(ftype, key, n)
                if old:
                    self.old.add((ftype, old[0], n, old[1]))
                continue
            if '%' in n:
                reason = 'made with fmt.Sprintf from a value the scanner cannot follow'
            if reason:
                self.skipped.append((reason, name, n))
                continue
            if kind == 'any' and '*' in n:
                # A wildcard takes the type of the names it covers when syntax.xml gives them all one type.
                covered = {self.base.files[ft][k]['kinds'][p] for ft, k in self.base.chain(
                    *((ftype, key) if exists else inherit or (ftype, key)))
                    for p in self.base.files[ft][k]['kinds'] if wild(n, p)}
                kind = covered.pop() if len(covered) == 1 else kind
            # A wildcard keeps the doc of the names it covers when they share one.
            docs = {doc_of(c) for c in cover.get(n, ())}
            found[n] = (indexed, docs.pop() if len(docs) == 1 else doc_of(n), kind)
        if exists and patterns and self.base.files[ftype][key]['deprecated']:
            self.old.add((ftype, name, '', self.base.files[ftype][key]['deprecated']))
        if found or not exists:
            self.block(ftype, key, name, block_doc, inherit)['params'].update(found)

    def note_retypes(self, chain, patterns):
        """A param defined in a base block is noted there, for every block that gets it."""
        kinds = expanded_kinds(patterns)
        wilds = [(n, k) for n, k in kinds.items() if '*' in n]
        seen = set()
        for ft, k in chain:
            block = self.base.files[ft][k]
            for real in block['params']:
                low = real.lower()
                if low in seen or '*' in low:
                    continue
                seen.add(low)
                readings = [kinds[low]] if low in kinds else [t for n, t in wilds if wild(n, low)]
                old = block['kinds'][low]
                for t in readings:
                    new = widen(t, old, low)
                    if new:
                        have = self.retype[(ft, k)].get(real, (None, old))[0]
                        self.retype[(ft, k)][real] = (wider(have, new, low) if have else new, old)

    def mirror_new_blocks(self):
        """Repeats new typed blocks where syntax.xml repeats a whole section, like every controller for CMD files."""
        # (file type, section) -> {(file type, section): blocks} that inherit from its typed blocks
        copies = collections.defaultdict(lambda: collections.defaultdict(list))
        for gtype, gblocks in self.base.files.items():
            for gk, g in gblocks.items():
                r = self.base.resolve(gtype, gk) if '>' in gk and g['base'] else None
                if r and '>' in r[1] and (r[0], r[1].split('>')[0]) != (gtype, gk.split('>')[0]):
                    copies[(r[0], r[1].split('>')[0])][(gtype, gk.split('>')[0])].append(gk)
        new = [(ftype, key, b) for ftype, blocks in sorted(self.files.items())
               for key, b in sorted(blocks.items()) if b['new'] and '>' in key]
        for ftype, key, b in new:
            section, tname = key.split('>')[0], b['name'].split(':')[0].split('>')[1]
            sources = [k for k in self.base.files.get(ftype, {}) if k.startswith(section + '>')]
            for (gtype, gsec), gks in sorted(copies[(ftype, section)].items()):
                if len(gks) * 2 > len(sources):
                    example = self.base.files[gtype][sorted(gks)[0]]
                    name = '%s>%s:%s' % (example['name'].split('>')[0], tname,
                                         re.sub(r'[^>.]+$', tname, example['base']))
                    self.block(gtype, gsec + '>' + tname.lower(), name, b['doc'])

    def drop_inherited(self, controllers):
        for ftype, blocks in list(self.files.items()):
            for key, b in blocks.items():
                if b['new'] and not b['inherit']:
                    continue
                chain = self.base.chain(*b['inherit']) if b['new'] else self.base.chain(ftype, key)[1:]
                for ft, k in chain:
                    for p in self.files.get(ft, {}).get(k, {}).get('params', {}):
                        b['params'].pop(p, None)
            for key in [k for k, b in blocks.items() if not b['new'] and not b['params']]:
                del blocks[key]
        # A base block's new params also reach controllers that Ikemen GO doesn't give them to.
        for key, b in sorted(self.base.files['state'].items()):
            name = key.split('>')[-1]
            if '>' not in key or not b['base'] or name not in controllers:
                continue
            reads = names_of(controllers[name])
            for ft, k in self.base.chain('state', key)[1:]:
                extra = [p for p in self.files.get(ft, {}).get(k, {}).get('params', {})
                         if p not in reads and not any(wild(r, p) for r in reads)]
                if extra:
                    self.report.append('%s inherits %s from %s in syntax.xml, though Ikemen GO does not accept it there'
                                       % (b['name'], ', '.join(sorted(extra)), self.base.files[ft][k]['name']))
