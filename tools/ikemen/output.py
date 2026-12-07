import collections
import difflib
import re
import xml.etree.ElementTree as ET

from .build import wiki_only
from .compact import BASE_MARK, compact
from .downloads import utc_day
from .versions import DEV, RELEASE

GROUPS = [('Ikemen GO keys of M.U.G.E.N sections', False, False), ('New sections', False, True),
          ('New controllers', True, True), ('Ikemen GO parameters of M.U.G.E.N controllers', True, False)]
STAGE_GROUPS = {'New controllers': 'New types', 'Ikemen GO parameters of M.U.G.E.N controllers':
                'Ikemen GO parameters of M.U.G.E.N types'}
BASES = 'Parameters that new sections share. No header matches a name that starts with "]"'


def element(tag, attrs, close=True):
    # Like syntax.xml, keep ">" as it is in attribute values ("State>Explod").
    text = ''.join(' %s="%s"' % (k, v.replace('&', '&amp;').replace('<', '&lt;').replace('"', '&quot;'))
                   for k, v in attrs if v is not None)
    return '<%s%s%s>' % (tag, text, '/' if close else '')


def type_attrs(kind):
    kind, *extra = (kind or '').split('|')
    return ([('type', kind)] if kind else []) + [tuple(e.split('=', 1)) for e in extra]


def block_lines(b):
    attrs = [('type', b['name']), ('minver', b['minver']), ('doc', b['doc'])]
    retype = b.get('retype', ())
    if not b['rows'] and not retype:
        return ['        ' + element('block', attrs)]
    lines = ['        ' + element('block', attrs, False)]
    for _, name, indexed, doc, kind, minver in b['rows']:
        lines.append('            ' + element('param', [('name', name)] + type_attrs(kind) + [
            ('format', 'indexed' if indexed else None), ('minver', None if minver == b['minver'] else minver),
            ('doc', doc)]))
    for name, changed in retype:
        lines.append('            ' + element('param', [('name', name)] + changed))
    return lines + ['        </block>']


def write_xml(ov, info):
    wiki_text = info['wiki'] if info['wiki'] else 'of ' + info['today']
    lines = ['<?xml version="1.0" encoding="UTF-8"?>',
             '<!-- Ikemen GO additions to syntax.xml, made by tools/ikemen_syntax.py from Ikemen GO %s (%s)'
             % (info['commit'] or 'unknown commit', utc_day(info['date'])),
             '     and its wiki %s, compared with %s (%s): what only the development branch has gets'
             % (wiki_text, info['release'], info['releasecommit'] or 'unknown commit'),
             '     minver="%s". Run the tool again to follow a newer Ikemen GO.' % DEV,
             '     Params of a new block take its minver, a param without a doc takes its block\'s, "p*." stands',
             '     for p1. to p8., and blocks whose names start with "]" only hold params that others inherit.',
             '     A param of a M.U.G.E.N block without minver, and a trigger without one, give Ikemen GO',
             '     projects the type or list Ikemen GO reads for a key or trigger syntax.xml has. -->',
             element('syntax', [('engine', 'ikemen'), ('commit', info['commit']),
                                ('releasecommit', info['releasecommit']), ('wikicommit', info['wiki'])], False)]
    files = compact(ov)
    for ftype in ov.base.types:
        blocks = files.get(ftype.lower())
        if not blocks:
            continue
        lines.append('    ' + element('file', [('type', ftype)], False))
        for comment, typed, new in GROUPS + [(BASES, None, True)]:
            chosen = sorted((b for b in blocks if b['new'] == new and (
                b['base'] if typed is None else not b['base'] and ('>' in b['key']) == typed)),
                key=lambda b: (b['name'].lower(), b['name']))
            if chosen:
                is_state = any(b['name'].startswith('State>') for b in chosen)
                lines.append('        <!-- %s -->' % (comment if is_state else STAGE_GROUPS.get(comment, comment)))
            for b in chosen:
                lines += block_lines(b)
        lines.append('    </file>')
    old = [g for g, _ in ov.base.consts.values() if g in ov.consts]
    new = sorted((g for g in ov.consts if g.lower() not in ov.base.consts), key=lambda g: (g.lower(), g))
    for comment, groups in (('New names in the constant groups', old), ('Argument names of new triggers', new)):
        if groups:
            lines.append('    <!-- %s -->' % comment)
        for group in groups:
            lines.append('    ' + element('consts', [('name', group)], False))
            lines += ['        ' + element('const', [('name', n), ('minver', DEV if (group, n) in ov.dev_consts
                                                                  else None), ('doc', d)])
                      for n, d in sorted(ov.consts[group].items())]
            lines.append('    </consts>')
    if ov.redirects:
        lines.append('    <!-- New redirects -->')
    for name, doc in sorted(ov.redirects.items(), key=lambda x: (x[0].lower(), x[0])):
        minver = DEV if name in ov.dev_redirects else None
        lines.append('    ' + element('redirect', [('name', name), ('minver', minver), ('doc', doc)]))
    if ov.triggers:
        lines.append('    <!-- New triggers -->')
    for name, (doc, kind) in sorted(ov.triggers.items(), key=lambda x: (x[0].lower(), x[0])):
        attrs = [('name', name)] + type_attrs(kind) + [('minver', DEV if name in ov.dev_triggers else RELEASE),
                                                       ('doc', doc)]
        lines.append('    ' + element('trigger', attrs))
    if ov.trigger_lists:
        lines.append('    <!-- Ikemen GO argument lists of M.U.G.E.N triggers -->')
    for name, words in sorted(ov.trigger_lists.items(), key=lambda x: (x[0].lower(), x[0])):
        lines.append('    ' + element('trigger', [('name', name), ('list', ','.join(words))]))
    lines.append('</syntax>')
    return '\n'.join(lines) + '\n'


def counts(text):
    root = ET.fromstring(text)
    rows = []
    for f in root.findall('file'):
        blocks = f.findall('block')
        bases = [b for b in blocks if b.get('type').startswith(BASE_MARK)]
        sharing = [b for b in blocks if ':' + BASE_MARK in b.get('type') and b not in bases]
        copies = [b for b in blocks if b.get('minver') and not b.findall('param') and ':' in b.get('type')
                  and b not in sharing]
        # A param without minver in a M.U.G.E.N block gives Ikemen GO's type to a syntax.xml key.
        retyped = [p for b in blocks if not b.get('minver') for p in b.findall('param') if not p.get('minver')]
        retyped_ids = {id(r) for r in retyped}
        params = [p for p in f.findall('.//param') if id(p) not in retyped_ids]
        dev = sum(1 for b in blocks if b.get('minver') == DEV) + sum(
            1 for b in blocks if b.get('minver') != DEV for p in b.findall('param') if p.get('minver') == DEV)
        rows.append((f.get('type'), '%d new blocks (%d share %d base blocks), %d M.U.G.E.N blocks with new '
                     'params or types, %d copies of new types; %d params, %d typed, %d "any"; %d Ikemen GO types '
                     'of M.U.G.E.N params; %d blocks and params only in the development branch' % (
                         sum(1 for b in blocks if b.get('minver')) - len(copies) - len(bases), len(sharing),
                         len(bases), sum(1 for b in blocks if not b.get('minver')), len(copies), len(params),
                         sum(1 for p in params if p.get('type') != 'any'),
                         sum(1 for p in params if p.get('type') == 'any'), len(retyped), dev)))
    trigs = [t for t in root.findall('trigger') if t.get('minver')]
    kinds = collections.Counter(t.get('type', 'none') for t in trigs)
    rows.append(('triggers', '%d: %s; %d only in the development branch; %d M.U.G.E.N triggers with more '
                 'arguments' % (len(trigs), ', '.join('%d %s' % (n, k) for k, n in sorted(kinds.items())),
                                sum(1 for t in trigs if t.get('minver') == DEV),
                                sum(1 for t in root.findall('trigger') if not t.get('minver')))))
    consts = root.findall('.//const')
    rows.append(('consts', '%d in %d groups, %d only in the development branch' % (
        len(consts), len(root.findall('consts')), sum(1 for c in consts if c.get('minver') == DEV))))
    redirects = root.findall('redirect')
    rows.append(('redirects', '%d, %d only in the development branch' % (
        len(redirects), sum(1 for r in redirects if r.get('minver') == DEV))))
    return rows


def short_list(names, limit=8):
    names = sorted(names)
    return ', '.join(names) if len(names) <= limit else '%d names (%s, ...)' % (len(names), ', '.join(names[:4]))


def print_report(ov, src, text, info):
    print('Ikemen GO %s (%s), wiki %s' % (info['commit'] or '?', utc_day(info['date']), info['wiki'] or '?'))
    for label, numbers in counts(text):
        print('  %-11s %s' % (label, numbers))
    v = info.get('versions', {})
    print('  %-11s %s' % ('release', '%s %s: only in the development branch %s; only in the release (kept) %s' % (
        info['release'], info['releasecommit'] or '?',
        ', '.join('%d %s' % (v[k], k.split()[1]) for k in v if k.startswith('dev')),
        ', '.join('%d %s' % (v[k], k.split()[1]) for k in v if k.startswith('release')))))
    skipped = collections.defaultdict(lambda: collections.defaultdict(list))
    for reason, where, name in ov.skipped:
        skipped[reason][where].append(name)
    for reason, places in sorted(skipped.items()):
        print('Skipped, %s: %s' % (reason, '; '.join(w + ' ' + short_list(n) for w, n in sorted(places.items()))))
    old = collections.defaultdict(list)
    for ftype, block, name, version in sorted(ov.old):
        old[ftype].append('%s %s (%s)' % (block, name, version) if name else '[%s] (%s)' % (block, version))
    for ftype, items in sorted(old.items()):
        print('Note: deprecated in syntax.xml, still read by Ikemen GO (%s): %s' % (ftype, ', '.join(items)))
    for line in ov.report + ['source not followed: ' + n for n in sorted(src['notes'])]:
        print('Note: ' + line)
    # Names the release takes (ShaderSet's old "shader" form) are in the overlay too.
    released = set(wiki_only(ov, info['release_src'])) if info.get('release_src') else None
    rejected = [n for n in wiki_only(ov, src) if released is None or n in released]
    if rejected:
        print('On the wiki but not accepted by either source, left out: ' + ', '.join(rejected))


def check(out, text):
    """Returns the exit code."""
    old = out.read_text(encoding='utf-8').replace('\r\n', '\n') if out.exists() else ''
    if old == text:
        print('%s is up to date.' % out)
        return 0

    def entries(t):
        return re.sub(r'\A.*?<syntax\b[^>]*>', '', t, flags=re.S)
    if old and entries(old) == entries(text):
        print('%s: entries match, only the commit changed.' % out)
        return 0
    diff = [l for l in difflib.unified_diff(old.split('\n'), text.split('\n'), lineterm='', n=0)
            if l[:1] in '+-' and not l.startswith(('+++', '---'))]
    print('%s differs: %d lines removed, %d added' % (out, sum(l[0] == '-' for l in diff),
                                                     sum(l[0] == '+' for l in diff)))
    for line in diff[:20]:
        print('  ' + line[:160])
    return 1
