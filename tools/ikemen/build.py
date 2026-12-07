import collections
import re

from .config import (BUILT_IN_SECTIONS, CF, DOC_ALSO, KIND_DOCS, KIND_PAGES, KIND_TYPES, SCC, SCN, TC, TN,
                     TYPED_READERS)
from .goscan import merge
from .overlay import names_of, typed_names, wild
from .readers import VIA
from .wiki import Wiki, arg_names, key_heading, match_heading, section_doc, title_names


def controller_docs(wiki, base, name, new_entry):
    redirect = wiki.named(SCN, 'changed_all').get('redirectid')
    changed = wiki.named(SCC, 'changed_')
    others = [k.split('>')[-1] for _, k in base.chain('state', 'state>' + name)[1:]] + DOC_ALSO.get(name, [])
    secs = [new_entry] if new_entry else [changed[n] for n in [name] + others if n in changed]
    heads = [h for s in secs for h in s['kids']]

    def doc(key):
        if key == 'redirectid' and redirect:
            return Wiki.url(redirect)
        h = match_heading(key, heads)
        group = key.split('.')[0]
        if not h and '.' in key and group in changed:
            h = match_heading(key.split('.', 1)[1], changed[group]['kids']) or changed[group]
        return Wiki.url(h or (secs[0] if secs else None))
    return doc


def via_types(base, controllers):
    """A "via:" type becomes the type syntax.xml gives the M.U.G.E.N controllers that read their key the same way."""
    seen = collections.defaultdict(set)
    for name, keys in controllers.items():
        if 'state>' + name in base.files['state']:
            chain = base.chain('state', 'state>' + name)
            kinds = {p: k for ft, b in chain for p, k in base.files[ft][b]['kinds'].items()}
            for k, t in keys.items():
                if t.startswith(VIA) and kinds.get(k):
                    seen[t].add(kinds[k])
    def pick(kinds):
        if len(kinds) == 1:
            return next(iter(kinds))
        # One flag parser reads HitDef's hitflag and guardflag: hitflags takes the letters of both.
        return 'hitflags' if kinds == {'hitflags', 'guardflags'} else 'any'
    return {name: {k: pick(seen[t]) if t.startswith(VIA) else t for k, t in keys.items()}
            for name, keys in controllers.items()}


def add_controllers(ov, src):
    base, wiki = ov.base, ov.wiki
    new_docs = wiki.named(SCN, 'new_')
    names = [b['name'].split('>')[1] for k, b in base.files['state'].items() if '>' in k]
    controllers = via_types(base, src['controllers'])
    for name in sorted(controllers):
        key = 'state>' + name
        entry = new_docs.get(name)
        if key in base.files['state']:
            title = base.files['state'][key]['name']
            ov.add_params('state', key, title, controllers[name], controller_docs(wiki, base, name, None))
        else:
            title = 'State>' + ov.cased(name, names, entry and title_names(entry['title'])[0])
            doc = controller_docs(wiki, base, name, entry)
            ov.add_params('state', key, title, controllers[name], doc, Wiki.url(entry))
    own = base.files['state'].get('statedef', {}).get('kinds', {})
    statedef = {k: own.get(k) or 'any' if t.startswith(VIA) else t for k, t in src['statedef'].items()}
    ov.add_params('state', 'statedef', 'StateDef', statedef, lambda n: None)


def section_match(section, block_key):
    if '*' in section:
        return wild(section, block_key)
    return block_key.startswith(section) if section.endswith(' ') else block_key == section


def section_name(ov, section, names, sec):
    title = sec and re.match(r'\[([^\]]+)\]', sec['title'])
    if title and '*' not in section:
        words = title.group(1).split()
        if title.group(1).lower() == section.strip() or words[0].lower() == section.strip():
            return title.group(1) if title.group(1).lower() == section.strip() else words[0]
    known = {w.lower(): w for n in names for w in re.split(r'[\s*>]+', n) if w}

    def word(w):
        if w.lower() in known:
            return known[w.lower()]
        # The casing of a known word's ending: "attractbgdef" ends like "TitleBGDef".
        ends = [k[i:] for k in known.values() for i in range(len(k) - 3) if w.lower().endswith(k[i:].lower())]
        end = max(ends, key=len, default='')
        return ov.cased(w[:len(w) - len(end)], []) + end if end and len(end) < len(w) else ov.cased(w, [])
    return re.sub(r'[^\s*]+', lambda m: word(m.group(0)), section.strip())


def kind_page(wiki, kind):
    page, anchor = KIND_PAGES.get(kind, (CF, kind))
    return next((e for e in wiki.pages.get(page, []) if e['level'] == 1 and e['anchor'] == anchor), None)


def add_file_keys(ov, src):
    """A wildcard section ("*results*screen") adds its keys to every block it matches."""
    base, wiki = ov.base, ov.wiki
    typed = {s for sections in src['typed'] for s in sections.split()}
    for kind, sections in sorted(src['files'].items()):
        ftype = KIND_TYPES.get(kind)
        blocks = base.files.get(ftype, {})
        if not any(section_match(s, k) for s in sections for k in blocks if '>' not in k):
            ov.report.append('%s files: no file type in syntax.xml holds their sections (%s), left out'
                             % (kind, ', '.join('[%s]' % s.strip() for s in sorted(sections))))
            continue
        group = kind_page(wiki, kind)
        entries = wiki.sections(KIND_DOCS.get(kind, []))
        names = [b['name'] for k, b in blocks.items() if '>' not in k]
        for s, keys in sorted(sections.items()):
            if s in typed:
                continue
            sec, kids = section_doc(entries, s, keys)

            def doc_of(n, kids=kids, sec=sec):
                return Wiki.url(key_heading(n, kids) or sec or group)
            matched = [bk for bk in sorted(blocks) if '>' not in bk and section_match(s, bk)]
            for bk in matched if '*' in s else matched[:1]:
                ov.add_params(ftype, bk, blocks[bk]['name'], keys, doc_of)
            if not matched or ('*' in s and s.replace('*', '') not in blocks):
                name = section_name(ov, s, names, sec)
                if name.lower() in BUILT_IN_SECTIONS:
                    ov.report.append('%s files: [%s] left out, the program checks that section without '
                                     'syntax.xml (keys Ikemen GO reads: %s)' % (kind, name, ', '.join(sorted(keys))))
                    continue
                ov.add_params(ftype, name.lower(), name, keys, doc_of, Wiki.url(sec or group))
    if src['air']:
        ov.report.append('air files: no file type in syntax.xml, left out (line keywords in the source: %s)'
                         % ', '.join(k.strip() for k in src['air']))


def add_typed_sections(ov, src):
    base, wiki = ov.base, ov.wiki
    entries = wiki.sections(KIND_DOCS['stage'])
    for sections, _, _ in TYPED_READERS:
        if sections not in src['typed']:
            continue
        per_type, display = src['typed'][sections]
        first, *more = sections.split()
        extra = src['files'].get('stage', {})
        keys = {t: merge(dict(k), extra.get(first, {})) for t, k in per_type.items()}
        ftype = KIND_TYPES['stage']
        blocks = {k: b for k, b in base.files[ftype].items() if k.startswith(first + '>')}
        if not blocks:
            ov.report.append('[%s] sections: no block in syntax.xml, left out' % first)
            continue
        named = [e for e in entries if re.match(r'\[%s\]' % first, e['title'], re.I)]
        root = next(k for k in sorted(blocks) if not blocks[k]['base'])
        for t in sorted(set(k.split('>')[1] for k in blocks) - set(keys)):
            ov.report.append('syntax.xml type %s is not a type Ikemen GO accepts' % blocks[first + '>' + t]['name'])
        for t in sorted(keys):
            doc = type_docs(named, t, display[t])
            bkey = first + '>' + t
            if bkey in blocks:
                # A base block only gets the keys that all the types built on it read.
                subtree = [u for u in keys if (ftype, bkey) in base.chain(ftype, first + '>' + u)]
                typed = [typed_names(keys[u]) for u in subtree]
                common = {}
                for n in sorted(set.intersection(*(set(t) for t in typed))):
                    for t in typed:
                        merge(common, {n: t[n][1]})
                ov.add_params(ftype, bkey, blocks[bkey]['name'], common, doc)
            else:
                name = '%s>%s:%s' % (blocks[root]['name'].split('>')[0], display[t], blocks[root]['name'].split('>')[1])
                ov.add_params(ftype, bkey, name, keys[t], doc, doc(''), inherit=(ftype, root))
        for other in more:
            sec = ov.cased(other, [b['name'].split('>')[0] for b in blocks.values()])
            for t in sorted(keys):
                bkey = first + '>' + t
                bname = (blocks.get(bkey) or ov.files[ftype][bkey])['name'].split(':')[0]
                ov.block(ftype, other + '>' + t, '%s>%s:%s' % (sec, display[t], bname), None)


def type_docs(named, t, display):
    own = [e for e in named if 'type = ' + t in e['title'].lower()]
    shared = [e for e in named if 'type =' not in e['title'].lower()]
    kids = [h for e in own + shared for h in e['kids']]
    head = next((h for h in kids if h['anchor'] and squash_eq(h['title'], display)), None)
    fallback = head or (own + shared or [None])[0]

    def doc(key):
        return Wiki.url((key_heading(key, kids) if key else None) or fallback)
    return doc


def squash_eq(title, name):
    return re.sub(r'\W', '', re.sub(r'\(.*?\)', '', title)).lower() == name.lower()


def add_triggers(ov, src):
    base, wiki = ov.base, ov.wiki
    docs = wiki.named(TN, 'new_')
    known = base.triggers + base.redirects
    for name in sorted(src['triggers']):
        if name in src['redirects'] or base.has(known, name):
            continue
        entry = docs.get(name) or next((e for n, e in sorted(docs.items()) if n.startswith(name)), None)
        wname = next((n for n in title_names(entry['title']) if n.lower() == name), None) if entry else None
        shown = ov.cased(name, base.triggers, wname)
        kind, words = src['shapes'].get(name, ('any', None))
        if kind == 'keyword':
            kind += '|list=' + ','.join(words)
        elif kind == 'const':
            # Like Const() and GetHitVar(), the words go in a consts group named after the trigger.
            ov.consts[shown] = dict.fromkeys(words, Wiki.url(entry))
        ov.triggers[shown] = (Wiki.url(entry), kind)
    rdocs = wiki.named(TN, 'redirection_')
    for name in sorted(src['redirects']):
        if not base.has(base.redirects, name):
            wname = next((n for n in title_names(rdocs[name]['title'])), None) if name in rdocs else None
            ov.redirects[ov.cased(name, base.redirects, wname)] = Wiki.url(rdocs.get(name))


def add_consts(ov, src):
    base, wiki = ov.base, ov.wiki
    changed_t, changed_c = wiki.named(TC, 'changed_'), wiki.named(SCC, 'changed_')
    for group, (gname, names) in sorted(base.consts.items()):
        if group in src['triggers']:
            values, sec = src['triggers'][group], changed_t.get(group)
        elif group in src['flags']:
            values, sec = src['flags'][group], changed_c.get(group)
        else:
            continue
        for v in sorted(values):
            if base.has(names, v):
                continue
            if v in ov.unsure.get('consts:' + group, {}):
                ov.skipped.append((ov.unsure['consts:' + group][v], gname[:1].upper() + gname[1:] + '()', v))
                continue
            h = next((h for h in (sec or {}).get('kids', []) if arg_names(h['title'], v)), None)
            ov.consts[gname][v] = Wiki.url(h or sec)
    for name, args in sorted(src['triggers'].items()):
        listed = [x.strip() for x in base.trigger_lists.get(name, '').split(',') if x.strip()]
        extra = sorted(a for a in args if listed and a not in {x.lower() for x in listed})
        if extra and name not in base.consts:
            upper = all(x.isupper() for x in listed)
            ov.trigger_lists[ov.cased(name, base.triggers)] = listed + [a.upper() if upper else a for a in extra]


def wiki_only(ov, src):
    out = []
    for page, prefix, have in ((SCN, 'new_', src['controllers']), (TN, 'new_', src['triggers'])):
        out += sorted(n for n in ov.wiki.named(page, prefix) if n not in have)
    for name, e in sorted(ov.wiki.named(SCN, 'new_').items()):
        keys = list(names_of(src['controllers'].get(name, ())))
        for line in e['body'].split('\n'):
            m = re.match(r'\*\*\s*([A-Za-z][\w.]*)\s*=', line.strip())
            # An X after a small letter stands for a number: shader.texX.spr
            rx = re.sub(r'(?<=[a-z])X', r'\\d+', re.escape(m.group(1)) if m else '')
            if m and name in src['controllers'] and not any(
                    re.fullmatch(rx, k, re.I) or wild(k, re.sub(r'(?<=[a-z])X', '1', m.group(1))) for k in keys):
                out.append('%s %s' % (name, m.group(1).lower()))
    return out


def build(ov, src):
    add_controllers(ov, src)
    add_file_keys(ov, src)
    add_typed_sections(ov, src)
    add_consts(ov, src)
    add_triggers(ov, src)
    ov.mirror_new_blocks()
    ov.drop_inherited(src['controllers'])
