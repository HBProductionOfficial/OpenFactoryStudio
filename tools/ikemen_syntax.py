#!/usr/bin/env python3
"""Writes data/engines/mugen/syntax-ikemen.xml, the Ikemen GO additions to syntax.xml.

It reads the state controllers, triggers and the keys of character, stage, lifebar, screenpack,
select.def and storyboard files from the Ikemen GO source, with the value type of each where the
source makes it clear, takes the doc links from the Ikemen GO wiki and keeps only what syntax.xml
does not have yet, plus Ikemen GO's type or list where it reads a key or trigger of syntax.xml
with a wider one. It also reads the last release (v1.0.0): what only the development branch has
gets minver="ikemendev". To keep the file small, a param takes minver and doc from its block where
they are the same, "p*." stands for the p1. to p8. copies of a key, and new sections that repeat
params inherit them from base blocks whose names start with "]". By default it downloads the
sources and the wiki pages from GitHub. Standard library only, Python 3.9 or newer. The code is in
tools/ikemen/.

    python tools/ikemen_syntax.py                          download develop, v1.0.0 and the wiki
    python tools/ikemen_syntax.py --check                  exit with 1 when the overlay is out of date
    python tools/ikemen_syntax.py --source DIR --release DIR --wiki DIR
                                                           use local checkouts instead
"""
import argparse
import datetime
import sys
import tempfile
import time
from pathlib import Path

sys.dont_write_bytecode = True  # leave no __pycache__ folders in the repository
sys.path.insert(0, str(Path(__file__).resolve().parent))

from ikemen.build import build  # noqa: E402
from ikemen.config import BASELINE, OUTPUT, PAGES, RELEASE_REF  # noqa: E402
from ikemen.downloads import download_source, download_wiki, git_commit  # noqa: E402
from ikemen.output import check, print_report, write_xml  # noqa: E402
from ikemen.overlay import Baseline, Overlay  # noqa: E402
from ikemen.source import extract, read_source  # noqa: E402
from ikemen.versions import merge_release  # noqa: E402
from ikemen.wiki import Wiki  # noqa: E402


def load_source(local, ref, tmp):
    """(extracted source, commit, date) of a local checkout, or of ref downloaded into tmp."""
    if local:
        commit, date = git_commit(local)
        return extract(read_source(local)), commit, date
    print('Downloading Ikemen GO %s...' % ref)
    tmp.mkdir()
    src_dir, commit, date = download_source(ref, tmp)
    return extract(read_source(src_dir)), commit, date


def load_inputs(args):
    """Read the source of the development branch and of the release, and the wiki. Returns
    (extracted source, extracted release source, wiki pages, commit info)."""
    info = {'today': datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%d'), 'release': args.release_ref}
    with tempfile.TemporaryDirectory(prefix='ikemen-syntax-') as tmp:
        src, info['commit'], info['date'] = load_source(args.source, args.ref, Path(tmp) / 'dev')
        rel, info['releasecommit'], _ = load_source(args.release, args.release_ref, Path(tmp) / 'release')
    if args.wiki:
        try:
            pages = {p: (Path(args.wiki) / (p + '.md')).read_text(encoding='utf-8') for p in PAGES}
        except OSError as e:
            raise SystemExit('Missing wiki page: %s' % e)
        info['wiki'] = git_commit(args.wiki)[0]
    else:
        print('Downloading the wiki pages...')
        pages, info['wiki'] = download_wiki()
    return src, rel, pages, info


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--ref', default='develop', help='branch, tag or commit to download (default: develop)')
    ap.add_argument('--source', help='local Ikemen GO checkout instead of downloading')
    ap.add_argument('--release-ref', default=RELEASE_REF,
                    help='release tag to tell apart from the development branch (default: %(default)s)')
    ap.add_argument('--release', help='local checkout of that release instead of downloading')
    ap.add_argument('--wiki', help='local checkout of the Ikemen GO wiki instead of downloading')
    ap.add_argument('--output', default=str(OUTPUT), help='overlay to write (default: %(default)s)')
    ap.add_argument('--check', action='store_true',
                    help='compare with the existing overlay, exit 1 if the entries differ')
    args = ap.parse_args()
    started = time.time()
    src, rel_src, pages, info = load_inputs(args)
    base, wiki = Baseline(BASELINE), Wiki(pages)
    ov, rel = Overlay(base, wiki), Overlay(base, wiki)
    build(ov, src)
    build(rel, rel_src)
    info['versions'], info['release_src'] = merge_release(ov, rel), rel_src
    text = write_xml(ov, info)
    print_report(ov, src, text, info)
    out = Path(args.output)
    code = check(out, text) if args.check else 0
    if not args.check:
        with open(out, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
        print('Wrote %s' % out)
    print('Took %.1f s' % (time.time() - started))
    return code


if __name__ == '__main__':
    sys.exit(main())
