"""Check or refresh only the five versioned README links and release label."""

import argparse
import re
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('tag')
parser.add_argument('packages', type=Path)
parser.add_argument('--write', action='store_true')
args = parser.parse_args()

readme = Path('README.md')
original = readme.read_text()
prefix = 'https://github.com/qduc/fcitx5-unikey/releases/download/'
pattern = re.escape(prefix) + r'qduc-(\d+\.\d+\.\d+-\d+)/([^)]+)'
links = re.findall(pattern, original)
if len(links) != 5 or len({version for version, _ in links}) != 1:
    parser.error('Expected five download links for one release')
old = links[0][0]
if original.count(f'**{old}**') != 1:
    parser.error('Expected a single matching version label')
updated = original.replace(f'**{old}**', f'**{args.tag.removeprefix("qduc-")}**')
for suffix in ('.fc44.x86_64.rpm', '.fc45.x86_64.rpm', '-x86_64.pkg.tar.zst', '_amd64.deb', 'SHA256SUMS'):
    previous, = (name for _, name in links if name.endswith(suffix))
    asset, = args.packages.glob('*' + suffix)
    updated = updated.replace(f'{prefix}qduc-{old}/{previous}', f'{prefix}{args.tag}/{asset.name}')

if updated != original:
    if not args.write:
        parser.error('README downloads do not match the published release')
    readme.write_text(updated)
