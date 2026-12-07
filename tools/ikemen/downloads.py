import datetime
import json
import re
import subprocess
import tarfile
import urllib.error
import urllib.parse
import urllib.request
from pathlib import PurePosixPath

from .config import (COMMIT_API, HOSTS, MAX_TARBALL, MAX_TEXT, PAGES, SELECT_SCRIPT, TARBALL, TIMEOUT,
                     WIKI_RAW, WIKI_REFS)


def check_url(url):
    parts = urllib.parse.urlparse(url)
    if parts.scheme != 'https' or parts.hostname not in HOSTS:
        raise SystemExit('Refusing to download from ' + url)


class SafeRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        check_url(newurl)
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def fetch(url, limit, accept=None):
    check_url(url)
    headers = {'User-Agent': 'ikemen-syntax-tool'}
    if accept:
        headers['Accept'] = accept
    opener = urllib.request.build_opener(SafeRedirect)
    try:
        with opener.open(urllib.request.Request(url, headers=headers), timeout=TIMEOUT) as resp:
            check_url(resp.geturl())
            if int(resp.headers.get('Content-Length') or 0) > limit:
                raise SystemExit('Too large: ' + url)
            data = bytearray()
            while True:
                chunk = resp.read(1 << 16)
                if not chunk:
                    return bytes(data)
                data += chunk
                if len(data) > limit:
                    raise SystemExit('Too large: ' + url)
    except (urllib.error.URLError, OSError) as e:
        raise SystemExit('Download failed: %s: %s' % (url, e))


def download_source(ref, tmp):
    try:
        info = json.loads(fetch(COMMIT_API + urllib.parse.quote(ref, safe=''), MAX_TEXT,
                                'application/vnd.github+json'))
        sha, date = info['sha'], info['commit']['committer']['date']
    except (ValueError, KeyError, TypeError):
        sha, date = '', ''
    if not re.fullmatch(r'[0-9a-f]{40}', sha):
        raise SystemExit('GitHub gave no commit for ' + ref)
    tarball = tmp / 'source.tar.gz'
    tarball.write_bytes(fetch(TARBALL + sha, MAX_TARBALL))
    src = tmp / 'src'
    src.mkdir()
    # Only plain files named src/<name>.go and the select.def script, written under names we chose.
    try:
        with tarfile.open(tarball, 'r:gz') as tf:
            for m in tf:
                parts = PurePosixPath(m.name).parts
                if not m.isfile() or m.name.startswith('/') or '..' in parts or m.size > MAX_TEXT:
                    continue
                if len(parts) == 3 and parts[1] == 'src' and re.fullmatch(r'[\w.-]+\.go', parts[2]):
                    (src / parts[2]).write_bytes(tf.extractfile(m).read())
                elif '/'.join(parts[1:]) == SELECT_SCRIPT:
                    script = tmp.joinpath(*SELECT_SCRIPT.split('/'))
                    script.parent.mkdir(parents=True, exist_ok=True)
                    script.write_bytes(tf.extractfile(m).read())
    except (tarfile.TarError, OSError) as e:
        raise SystemExit('Could not read the source archive: %s' % e)
    return src, sha, date


def download_wiki():
    """The wiki's commit is empty when GitHub doesn't say."""
    pages = {p: fetch(WIKI_RAW + urllib.parse.quote(p, safe='()-') + '.md', MAX_TEXT).decode('utf-8')
             for p in PAGES}
    try:
        refs = fetch(WIKI_REFS, 1 << 20).decode('latin-1')
        m = re.search(r'([0-9a-f]{40}) HEAD', refs)
        return pages, m.group(1) if m else ''
    except SystemExit as e:
        print('Note: no wiki commit (%s)' % e)
        return pages, ''


def git_commit(path):
    """(sha, date) of a local checkout, or empty strings."""
    try:
        out = subprocess.run(['git', '-C', str(path), 'log', '-1', '--format=%H %cI'],
                             capture_output=True, text=True, timeout=30)
        sha, date = out.stdout.split()
        return sha, date
    except (OSError, ValueError, subprocess.SubprocessError):
        return '', ''


def utc_day(iso):
    if not iso:
        return 'unknown date'
    d = datetime.datetime.fromisoformat(iso.replace('Z', '+00:00'))
    return d.astimezone(datetime.timezone.utc).strftime('%Y-%m-%d')
