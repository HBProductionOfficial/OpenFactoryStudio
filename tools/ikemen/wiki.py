"""The Ikemen GO wiki pages: headings, anchors and the doc links built from them."""
import collections
import functools
import re

from .config import WIKI

HEAD_RE = re.compile(r'^(#{1,6})\s+(.*)$')
ANCHOR_RE = re.compile(r'<a name="([^"]+)">(.*?)</a>')


def parse_wiki(page, text):
    """Headings of one wiki page with their anchors, bodies and parent headings."""
    entries, cur, fence, parents = [], None, False, {}
    for line in text.split('\n'):
        if line.lstrip().startswith('```'):
            fence = not fence
        elif not fence and HEAD_RE.match(line):
            m = HEAD_RE.match(line)
            level, a = len(m.group(1)), ANCHOR_RE.search(m.group(2))
            title = a.group(2) if a else re.sub(r'<[^>]+>', '', m.group(2))
            parents = {k: v for k, v in parents.items() if k < level}
            cur = {'page': page, 'level': level, 'anchor': a.group(1) if a else None,
                   'title': title.strip(), 'body': '', 'up': dict(parents), 'kids': []}
            for parent in parents.values():
                parent['kids'].append(cur)
            parents[level] = cur
            entries.append(cur)
            continue
        if cur is not None:
            cur['body'] += line + '\n'
    return entries


def squash(s):
    return re.sub(r'[\s._]', '', s.lower())


def title_names(title):
    t = re.sub(r'\(.*?\)', '', title).strip()
    t = re.sub(r'\s+parameters?$', '', t, flags=re.I)
    return [x.strip() for x in t.split(',') if x.strip()]


class Wiki:
    def __init__(self, pages):
        self.pages = {p: parse_wiki(p, t) for p, t in pages.items()}
        words = collections.Counter(w for t in pages.values() for w in re.findall(r'\b[A-Za-z]\w*\b', t)
                                    if w != w.lower())
        self.casing = {}
        for w, n in sorted(words.items()):
            if n > words.get(self.casing.get(w.lower()), 0):
                self.casing[w.lower()] = w

    def named(self, page, prefix):
        """{lower name: entry} for level 2 headings whose anchor starts with prefix."""
        out = {}
        for e in self.pages.get(page, []):
            if e['level'] == 2 and (e['anchor'] or '').startswith(prefix):
                for n in title_names(e['title']):
                    out.setdefault(n.lower(), e)
        return out

    def sections(self, docs):
        """Headings of (page, anchor prefix, level) triples, the ones named "new_..." first."""
        found = [e for page, prefix, level in docs for e in self.pages.get(page, [])
                 if e['level'] == level and (e['anchor'] or '').startswith(prefix)]
        return sorted(found, key=lambda e: not (e['anchor'] or '').startswith('new'))

    @staticmethod
    def url(e):
        return WIKI + e['page'] + ('#' + e['anchor'] if e['anchor'] else '') if e else None


def match_heading(key, heads):
    """The heading that documents key: same name, digits as X, or the part before the first dot."""
    def norm(t):
        return squash(re.sub(r'\(changed\)', '', t, flags=re.I)).replace('parampx', 'paramx')
    sk = squash(key)
    for names in ((sk, re.sub(r'\d+', 'x', sk)), (re.sub(r'\d+$', '', sk), squash(key.split('.')[0]))):
        for h in heads:
            if h['anchor'] and norm(h['title']) in names:
                return h
    return None


def key_heading(key, heads):
    """The heading of an INI key: same name, then a name the key adds a number to ("font0"),
    then a name the key ends with ("p*facing" under "Facing (P5-P8)")."""
    k = squash(key)
    tests = (lambda t: t in (k, k.replace('*', 'x')),
             lambda t: k.startswith(t) and k[len(t):][:1] in '0123456789*',
             lambda t: len(t) > 4 and k.endswith(t))
    titles = [(h, title_key(h['title'])) for h in heads if h['anchor']]
    for test in tests:
        for h, t in titles:
            if t and test(t):
                return h
    return None


@functools.lru_cache(maxsize=None)
def title_key(title):
    return squash(re.sub(r'\(.*?\)', '', title))


def section_doc(entries, section, keys):
    """(heading, sub headings) of an INI section: its [Name] titles, else a mention of [Name] in
    the text, else the heading with the most sub headings that match keys."""
    s = section.strip()

    def bracket(title):  # "[RemapPreset X]" names [RemapPreset] and "[Simul Face]" [Simul Face]
        m = re.match(r'\[([^\]]+)\]', title)
        return {m.group(1).lower(), m.group(1).split()[0].lower()} if m else set()
    named = [e for e in entries if s in bracket(e['title'])]
    if not named:
        named = [e for e in entries if '[%s]' % s in e['body'].lower()][:1]
    if not named:
        hits = {id(e): sum(1 for k in keys if key_heading(k, e['kids'])) for e in entries}
        best = max(entries, key=lambda e: hits[id(e)], default=None)
        named = [best] if best and hits[id(best)] else []
    kids = [h for e in named for h in e['kids']]
    doc = max(named, key=lambda e: sum(1 for k in keys if key_heading(k, e['kids'])), default=None)
    return doc, kids


def arg_names(title, arg):
    """True when a Triggers-(changed) heading such as "air.velocity.x (y, z)" covers arg."""
    t = title.lower()
    yz = '(y, z)' in t
    for p in [x.strip() for x in re.sub(r'\(.*?\)', '', t).split(',') if x.strip()]:
        names = [p] + ([p[:-2] + '.y', p[:-2] + '.z'] if yz and p.endswith('.x') else [])
        if any(arg == n or arg.startswith(n + '.') for n in names):
            return True
    return False
