"""Assemble a local candidate from explicitly selected converter inputs."""
from pathlib import Path
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / 'tools/fallout'))
import convert

dest = Path(sys.argv[1]).resolve()
dest.mkdir(parents=True, exist_ok=False)

def copy(src, rel):
    target = dest / rel
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, target)

for pattern in convert.STAMP_FILES:
    if pattern in ('Diablout-Logo.png', 'Diablout-Gate.png'):
        continue
    paths = list(root.glob(pattern))
    if not paths:
        raise FileNotFoundError(pattern)
    for path in paths:
        copy(path, path.relative_to(root))
for folder in convert.STAMP_FOLDERS:
    for path in (root / folder).rglob('*'):
        if path.is_file() and not path.name.startswith('.'):
            copy(path, path.relative_to(root))
app = 'build/devilutionx.app'
shutil.copytree(root / app, dest / app, ignore=shutil.ignore_patterns('.DS_Store'))
# The linker signs only the executable. Seal the whole bundle, or macOS reports a downloaded app as damaged.
subprocess.run(['codesign', '--force', '--deep', '--sign', '-', dest / app], check=True)
subprocess.run(['codesign', '--verify', '--deep', '--strict', dest / app], check=True)

for file in ('play.sh', 'launcher.py'):
    copy(root / file, file)
(dest / 'play.sh').chmod(0o755)
if (root / 'LICENSE.md').read_bytes() != (root / 'src/LICENSE.md').read_bytes():
    raise ValueError('Diablout and DevilutionX license texts differ. Review before packaging.')
for file in ('README.md', 'BUILD.md', 'LICENSE.md', 'NOTICE.md'):
    copy(root / file, file)
for path in (root / 'src/Packaging/resources').glob('*.txt'):
    copy(path, 'licenses/' + path.name)
for path in (root / 'licenses').glob('*.txt'):
    copy(path, 'licenses/' + path.name)
for folder in (root / 'build/_deps').glob('*-src'):
    for path in folder.iterdir():
        if path.is_file() and path.name.startswith(('COPYING', 'LICENSE', 'NOTICE')):
            copy(path, 'licenses/' + folder.name + '/' + path.name)
copy(root / 'build/_deps/lua-src/lua-5.4.7/doc/readme.html', 'licenses/lua.html')

import hashlib
import zipfile

def revision():
    if not (root / '.git').exists():
        return 'source archive'
    return subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip()

(dest / 'BUILD.txt').write_text(
    'Diablout Alpha 1 RC · modified DevilutionX · macOS arm64\n'
    'Release NONET=ON USE_SDL1=OFF BUILD_TESTING=OFF BUILD_ASSETS_MPQ=OFF DISCORD_INTEGRATION=OFF\n'
    + 'Diablout ' + revision() + '\n')
files = sorted(p for p in dest.rglob('*') if p.is_file())
for path in dest.rglob('*'):
    if ('mods/fallout/' in path.relative_to(dest).as_posix() or path.is_symlink() or path.suffix.lower() in ('.mpq', '.sv', '.dat', '.acm', '.ini', '.log')
            or set(path.relative_to(dest).parts) & {'userdata', 'userdata-demo', '.git', 'fallout-gamedata', '__pycache__', 'fallout.tmp'}):
        raise ValueError(path)
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
manifest = dest / 'SHA256SUMS'
manifest.write_text(''.join(f'{digest(p)}  {p.relative_to(dest)}\n' for p in files))
archive = dest.with_suffix('.zip')
with zipfile.ZipFile(archive, 'x', zipfile.ZIP_DEFLATED) as out:
    for path in files + [manifest]:
        out.write(path, path.relative_to(dest.parent))
with zipfile.ZipFile(archive) as check:
    if check.testzip() is not None:
        raise ValueError('ZIP checksum error')
archive.with_suffix('.zip.sha256').write_text(f'{digest(archive)}  {archive.name}\n')
print(archive, len(files), digest(archive))
