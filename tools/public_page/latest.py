"""Writes latest.json, which tells the page and installed programs the newest versions, from the list of releases:

    gh api "repos/OWNER/NAME/releases?per_page=100" | python tools/public_page/latest.py [VERSION] > latest.json

It fails when VERSION is given and is not in the list yet. Installed programs read this format, so change it only together with them."""
import json
import re
import sys

FILES = {'windows': ('setup.exe', 'arm64-setup.exe'), 'linux': ('linux-x64.sh',), 'android': ('android.apk',)}


def number(version):
    found = re.fullmatch(r'(\d+)\.(\d+)\.(\d+)(?:-beta\.(\d+))?', version)
    return tuple(int(part or 0) for part in found.groups()) if found else None


def latest(releases):
    result = {'format': 1}
    for release in releases:
        version = release['tag_name'][1:]
        if release['draft'] or not number(version):
            continue
        kind = result.setdefault('beta' if '-' in version else 'final', {})
        names = {asset['name'] for asset in release['assets']}
        for system, endings in FILES.items():
            complete = all(f'Phausis-{version}-{ending}{more}' in names for ending in endings for more in ('', '.sha256'))
            if complete and (system not in kind or number(version) > number(kind[system]['version'])):
                kind[system] = {'version': version, 'page': release['html_url']}
    return {name: value for name, value in result.items() if value}


if __name__ == '__main__':
    found = latest(json.load(sys.stdin))
    if len(sys.argv) > 1 and sys.argv[1]:
        kind = found.get('beta' if '-' in sys.argv[1] else 'final', {})
        if any(kind.get(system, {}).get('version') != sys.argv[1] for system in FILES):
            sys.exit(f'{sys.argv[1]} is not the newest complete release yet')
    print(json.dumps(found))
