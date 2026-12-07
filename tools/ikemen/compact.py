"""Make the overlay smaller without changing what a real file is checked against."""
import collections
import functools
import os
import re

from .config import PLAYERS
from .overlay import wild
from .retype import changed_attrs
from .versions import DEV, RELEASE

PLAYER_KEY = re.compile(r'p(\d+)\.(.+)')
# A header ends at its first "]", so no header can match a section whose name starts with one.
BASE_MARK = ']'
BASE_COST = 160  # about the bytes of a base block's own lines
MIN_GAIN = 1000  # bytes a base block must save, so small ones don't make the file harder to read


@functools.lru_cache(maxsize=None)
def may_meet(a, b):
    """True when some key matches both param names (lowercase, "*" for any text)."""
    if '*' not in a or '*' not in b:
        return wild(b, a) if '*' not in a else wild(a, b)
    pa, pb = a.split('*'), b.split('*')
    head, tail = min(len(pa[0]), len(pb[0])), min(len(pa[-1]), len(pb[-1]))
    if pa[0][:head] != pb[0][:head] or pa[-1][len(pa[-1]) - tail:] != pb[-1][len(pb[-1]) - tail:]:
        return False

    @functools.lru_cache(maxsize=None)
    def meet(i, j):
        # Can a[i:] and b[j:] match one text? A "*" takes the other side's next character or nothing.
        if i == len(a) or j == len(b):
            return a[i:].strip('*') == '' and b[j:].strip('*') == ''
        if a[i] == '*':
            return meet(i + 1, j) or meet(i, j + 1)
        if b[j] == '*':
            return meet(i, j + 1) or meet(i + 1, j)
        return a[i] == b[j] and meet(i + 1, j + 1)
    return meet(0, 0)


def by_last_part(names):
    index, wild_ends = collections.defaultdict(list), []
    for n in names:
        last = n.rsplit('.', 1)[-1]
        (wild_ends if '*' in last else index[last]).append(n)
    return index, wild_ends


def fold_order(name):
    """The longest first, so a fold such as "p*.anim" comes after "p*.face.anim" and doesn't take its keys."""
    return -len(name.replace('*', '')), name


def row_order(name, value, folded):
    """Params only the development branch has go last, so a key the release takes finds a release param first."""
    return (value[3] == DEV, folded) + (fold_order(name) if folded else (0, name))


def fold_players(params, own, inherited):
    """"p*." in place of the p1. to p8. copies of a key that have one value. A "*" also matches dots, so a fold
    is left out when it may take a key another param finds now, or lose one to a param before it."""
    copies = collections.defaultdict(set)
    for name, value in params.items():
        m = PLAYER_KEY.fullmatch(name)
        if m:
            copies[(m.group(2), value)].add(int(m.group(1)))
    every = set(range(1, PLAYERS + 1))
    folds = {}
    for (rest, value), nums in copies.items():
        have = nums | {i for i in every if 'p%d.%s' % (i, rest) in own}
        if have == every and len(nums) > 1 and 'p*.' + rest not in params:
            folds['p*.' + rest] = (rest, value, nums)
    while folds:
        gone = {'p%d.%s' % (i, rest) for rest, _, nums in folds.values() for i in nums}
        values = {**{n: v for n, v in params.items() if n not in gone}, **{f: v for f, (_, v, _) in folds.items()}}
        order = (sorted(values, key=lambda n: row_order(n, values[n], n in folds))
                 + sorted(n for n in inherited if n not in params))
        pos = {n: i for i, n in enumerate(order)}
        index, wild_ends = by_last_part(order)

        def near(name):
            last = name.rsplit('.', 1)[-1]
            return wild_ends + (index[last] if '*' not in last else order)
        bad = set()
        for f, (rest, value, nums) in folds.items():
            takes = any(pos[n] > pos[f] and values.get(n) != value and may_meet(f, n) for n in near(f))
            keys = ['p%d.%s' % (i, rest) for i in nums]
            taken = any(pos[n] < pos[f] and values.get(n) != value and may_meet(n, k)
                        for k in keys for n in near(k))
            if takes or taken:
                bad.add(f)
        if not bad:
            break
        folds = {f: v for f, v in folds.items() if f not in bad}
    gone = {'p%d.%s' % (i, rest) for rest, _, nums in folds.values() for i in nums}
    out = {n: v for n, v in params.items() if n not in gone}
    out.update({f: v for f, (_, v, _) in folds.items()})
    return out, set(folds)


def block_doc(b, params):
    """The most used doc of a M.U.G.E.N block's Ikemen GO params (syntax.xml blocks have none)."""
    if b['new']:
        return b['doc']
    docs = collections.Counter(v[1] for v in params.values() if v[1])
    if not docs:
        return None
    best = min(docs.items(), key=lambda x: (-x[1], x[0]))
    return best[0] if best[1] > 1 else None


def merged_blocks(ov):
    out = {ft: [(k, b['name'], b['base']) for k, b in blocks.items()] for ft, blocks in ov.base.files.items()}
    for ftype, blocks in sorted(ov.files.items()):
        for key, b in sorted(blocks.items()):
            if b['new']:
                name, _, base = b['name'].replace('::', ':').partition(':')
                out.setdefault(ftype, []).append((key, name.strip(), base.strip()))
    return out


def resolve_base(names, types, ftype, key, name, base):
    """(file type, key) of a block's base, found the way SyntaxDatabase::resolveBase finds it."""
    file, want = ftype, base
    if '.' in want and want.split('.')[0].lower() in names:
        file, want = want.split('.')[0].lower(), want.split('.', 1)[1]
    found = names.get(file, {})
    if want.lower() in found:
        return file, found[want.lower()]
    if '.' in want:
        section, want = want.rsplit('.', 1)
        tries = [section + '>' + want] + ([section[:-3] + '>' + want] if section.lower().endswith('ctrldef') else [])
        for t in tries:
            if t.lower() in found:
                return file, found[t.lower()]
    typed = (name.split('>')[0].strip() + '>' + want).lower()
    if typed in found and (file, found[typed]) != (ftype, key):
        return file, found[typed]
    return (file, types[file][want.lower()]) if want.lower() in types.get(file, {}) else None


def inheritors(ov):
    """The blocks that get each block's params: itself and its inheritors, as the program follows bases (16 at most)."""
    merged = merged_blocks(ov)
    names, types = {}, {}
    for ft, blocks in merged.items():
        names[ft], types[ft] = {}, {}
        for key, name, _ in blocks:
            names[ft].setdefault(name.lower(), key)
            if '>' in name:
                types[ft].setdefault(name.split('>', 1)[1].strip().lower(), key)
    parent = {(ft, key): resolve_base(names, types, ft, key, name, base)
              for ft, blocks in merged.items() for key, name, base in blocks if base}
    out = collections.defaultdict(set)
    for ft, blocks in merged.items():
        for key, _, _ in blocks:
            node, chain = (ft, key), []
            while node and node not in chain and len(chain) <= 16:
                chain.append(node)
                out[node].add((ft, key))
                node = parent.get(node)
    return out


def param_rows(params, folds, doc, reach_docs):
    """No doc where every block that gets the param has that doc: the program then takes the block's doc."""
    return tuple(sorted((row_order(name, value, name in folds), name, value[0],
                         None if value[1] == doc and reach_docs == {value[1]} else value[1], value[2], value[3])
                        for name, value in params.items()))


def row_size(row):
    _, name, indexed, doc, kind, minver = row
    return 36 + len(name) + len(kind or '') + len(doc or '') + (17 if indexed else 0) + (20 if minver == DEV else 0)


def movable(shared, members):
    """Own params come before the base's, so a row stays when a later own row may take its keys with another type."""
    shared = set(shared)
    while True:
        stay = {s for b in members for r in b['rows'] if r not in shared for s in shared
                if r[0] > s[0] and r[2:] != s[2:] and may_meet(r[1], s[1])}
        if not stay:
            return shared
        shared -= stay


def suffix(word, size):
    s = word[len(word) - size:]
    return s[:1].upper() + s[1:]


def base_name(names, taken):
    words = [re.sub(r'\W+', ' ', n.split('>')[-1]).split() or ['Shared'] for n in names]
    common = [w for w in words[0] if all(w.lower() in {x.lower() for x in ws} for ws in words[1:])]
    last = sorted({ws[-1] for ws in words}, key=lambda w: (w.lower(), w))
    tail = len(os.path.commonprefix([w[::-1].lower() for w in last]))
    stem = (' '.join(common) if common else '/'.join(last) if len(last) <= 3 else
            suffix(last[0], tail) if tail > 2 else last[0] + ' etc')
    name, n = BASE_MARK + stem, 1
    while name.lower() in taken:
        n += 1
        name = '%s%s %d' % (BASE_MARK, stem, n)
    return name


def best_group(pool):
    sets = [set(b['rows']) for b in pool]
    options = {}
    for i in range(len(pool)):
        for j in range(i + 1, len(pool)):
            common = sets[i] & sets[j]
            if len(common) > 1:
                members = tuple(k for k in range(len(pool)) if common <= sets[k])
                options.setdefault(members, common)
    # By the most a group can save. movable() can only make that less.
    ranked = sorted(((len(m) - 1) * sum(map(row_size, c)), m, c) for m, c in options.items())
    best = None
    for bound, members, common in sorted(ranked, key=lambda o: -o[0]):
        if best and bound <= best[0]:
            break
        rows = movable(common, [pool[k] for k in members])
        gain = (len(members) - 1) * sum(map(row_size, rows)) - BASE_COST - 24 * len(members)
        if len(rows) > 1 and gain >= MIN_GAIN and (not best or gain > best[0]):
            best = (gain, members, rows)
    return (best[1], best[2]) if best else None


def share_params(blocks):
    """Equal param lists go first, so a family of sections shares one base."""
    blocks = list(blocks)
    taken = {b['name'].lower() for b in blocks}
    exact = True
    while True:
        pool = [i for i, b in enumerate(blocks) if b['new'] and ':' not in b['name'] and len(b['rows']) > 1]
        if exact:
            same = collections.defaultdict(list)
            for i in pool:
                same[blocks[i]['rows']].append(i)
            found = next(((tuple(m), set(rows)) for rows, m in sorted(
                same.items(), key=lambda x: (-len(x[1]) * len(x[0]), blocks[x[1][0]]['name']))
                if (len(m) - 1) * sum(map(row_size, rows)) >= MIN_GAIN), None)
        else:
            group = best_group([blocks[i] for i in pool])
            found = group and (tuple(pool[k] for k in group[0]), group[1])
        if not found:
            if not exact:
                return blocks
            exact = False
            continue
        members, rows = found
        family = sorted({n for i in members for n in blocks[i]['family']}, key=lambda n: (n.lower(), n))
        name = base_name(family, taken)
        taken.add(name.lower())
        docs = {blocks[i]['doc'] for i in members}
        for i in members:
            b = blocks[i]
            blocks[i] = dict(b, name=b['name'] + ':' + name, rows=tuple(r for r in b['rows'] if r not in rows))
        blocks.append({'name': name, 'new': True, 'minver': RELEASE, 'doc': docs.pop() if len(docs) == 1 else None,
                       'key': name.lower(),
                       'rows': tuple(sorted(rows)), 'base': True, 'family': family})


def compact(ov):
    folded, docs = {}, {}
    for ftype, blocks in ov.files.items():
        for key, b in blocks.items():
            exists = key in ov.base.files.get(ftype, {})
            own = {p.lower() for p in ov.base.files[ftype][key]['params']} if exists else set()
            chain = ov.base.chain(ftype, key)[1:] if exists else ov.base.chain(*b['inherit']) if b['inherit'] else []
            inherited = {p.lower() for ft, k in chain for p in ov.base.files[ft][k]['params']}
            folded[(ftype, key)] = fold_players(b['params'], own, inherited)
            docs[(ftype, key)] = block_doc(b, folded[(ftype, key)][0])
    for ftype, blocks in ov.base.files.items():
        for key, b in blocks.items():
            if b['doc'] or (ftype, key) not in docs:
                docs[(ftype, key)] = b['doc']  # the merge keeps a doc syntax.xml has
    reach = inheritors(ov)
    out = {}
    for ftype, blocks in ov.files.items():
        written = []
        for key, b in blocks.items():
            doc = docs[(ftype, key)]
            reach_docs = {docs.get(n) for n in reach[(ftype, key)]}
            minver = b.get('minver', RELEASE) if b['new'] else None
            written.append({'name': b['name'], 'new': b['new'], 'minver': minver, 'doc': doc, 'key': key, 'base': False,
                            'rows': param_rows(*folded[(ftype, key)], doc, reach_docs), 'family': [b['name']]})
        out[ftype] = share_params(written)
    return with_retypes(ov, out)


def with_retypes(ov, files):
    out = {ftype: list(blocks) for ftype, blocks in files.items()}
    for (ftype, key), params in sorted(ov.retype.items()):
        rows = tuple((name, attrs) for name, (kind, old) in sorted(params.items(), key=lambda x: x[0].lower())
                     for attrs in [changed_attrs(kind, old)] if attrs)
        if not rows:
            continue
        blocks = out.setdefault(ftype, [])
        at = next((i for i, b in enumerate(blocks) if b['key'] == key and not b['base']), None)
        if at is None:
            name = ov.base.files[ftype][key]['name']
            blocks.append({'name': name, 'new': False, 'minver': None, 'doc': None, 'key': key, 'base': False,
                           'rows': (),
                           'family': [name], 'retype': rows})
        else:
            blocks[at] = dict(blocks[at], retype=rows)
    return out
