"""The overlay is made from the development branch. What only the release has is added as well,
so files made for the release still pass."""
from .overlay import wild
from .retype import wider

RELEASE = 'ikemen'
DEV = 'ikemendev'


def accepted(name, names, wilds):
    return name in names or any(wild(r, name) for r in wilds)


def merge_params(params, rel_params, stats):
    out = {}
    rel_wilds = [r for r in rel_params if '*' in r]
    for name, (indexed, doc, kind) in params.items():
        if name in rel_params:
            r = rel_params[name]
            out[name] = (indexed or r[0], doc, wider(kind, r[2], name), RELEASE)
        elif accepted(name, rel_params, rel_wilds):
            out[name] = (indexed, doc, kind, RELEASE)
        else:
            out[name] = (indexed, doc, kind, DEV)
            stats['dev params'] += 1
    kept = {n for n, v in out.items() if v[3] == RELEASE}
    kept_wilds = [n for n in kept if '*' in n]
    for name, (indexed, doc, kind) in rel_params.items():
        if name not in out and not accepted(name, kept, kept_wilds):
            # The development branch reads it with a wider name (front. became front*.) or not at all.
            out[name] = (indexed, doc, kind, RELEASE)
            stats['release params'] += 1
    return out


def merge_release(ov, rel):
    """Returns counts for the report."""
    stats = dict.fromkeys(['dev blocks', 'dev params', 'release blocks', 'release params', 'dev triggers',
                           'release triggers', 'dev consts', 'release consts', 'dev redirects',
                           'release redirects'], 0)
    for ftype in sorted(set(ov.files) | set(rel.files)):
        blocks, rblocks = ov.files[ftype], rel.files.get(ftype, {})
        for key in sorted(set(blocks) | set(rblocks)):
            b, rb = blocks.get(key), rblocks.get(key)
            if b is None:
                blocks[key] = dict(rb, params={n: v + (RELEASE,) for n, v in rb['params'].items()})
                stats['release blocks'] += 1
            elif b['new'] and (rb is None or not rb['new']):
                blocks[key] = dict(b, minver=DEV, params={n: v + (DEV,) for n, v in b['params'].items()})
                stats['dev blocks'] += 1
            else:
                blocks[key] = dict(b, params=merge_params(b['params'], rb['params'] if rb else {}, stats))
    for (ftype, key), params in rel.retype.items():
        for name, (kind, old) in params.items():
            have = ov.retype[(ftype, key)].get(name)
            ov.retype[(ftype, key)][name] = (wider(have[0], kind, name), old) if have else (kind, old)
    for name, words in rel.trigger_lists.items():
        have = ov.trigger_lists.get(name, [])
        ov.trigger_lists[name] = have + [w for w in words if w.lower() not in {h.lower() for h in have}]
    ov.dev_triggers = {n for n in ov.triggers if n not in rel.triggers}
    stats['dev triggers'] = len(ov.dev_triggers)
    for name, value in rel.triggers.items():
        if name not in ov.triggers:
            ov.triggers[name] = value
            stats['release triggers'] += 1
    ov.dev_redirects = {n for n in ov.redirects if n not in rel.redirects}
    stats['dev redirects'] = len(ov.dev_redirects)
    for name, doc in rel.redirects.items():
        if name not in ov.redirects:
            ov.redirects[name] = doc
            stats['release redirects'] += 1
    ov.dev_consts = {(g, n) for g, names in ov.consts.items() for n in names if n not in rel.consts.get(g, {})}
    stats['dev consts'] = len(ov.dev_consts)
    for group, names in rel.consts.items():
        for name, doc in names.items():
            if name not in ov.consts[group]:
                ov.consts[group][name] = doc
                stats['release consts'] += 1
    return stats
