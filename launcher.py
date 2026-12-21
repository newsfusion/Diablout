"""Diablout Alpha 1. Run from the unpacked package."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import sys
import time
import zlib

root = Path(__file__).resolve().parent
os.chdir(root)
full = root / 'DIABDAT.MPQ'
demo = not os.path.lexists(full)
if demo:
    os.environ['DIABLOUT_DEMO'] = '1'
else:
    os.environ.pop('DIABLOUT_DEMO', None)

sys.path.insert(0, str(root / 'tools/fallout'))
try:
    import convert
except ModuleNotFoundError as e:
    sys.exit(f'{e}. Bitte Installation in README.md prüfen.')

args = argparse.ArgumentParser()
args.add_argument('--repair', action='store_true')
args.add_argument('--check', action='store_true', help='Installieren und prüfen, ohne zu spielen')
options = args.parse_args()
exe = root / 'build/devilutionx.app/Contents/MacOS/devilutionx'
data = Path(convert.PROFILE)
archive = Path(convert.ARCHIVE)
mod = Path(convert.MOD_FINAL)
state = data / 'installation.json'
ini = data / 'diablo.ini'
games = [Path(convert.GAMEDATA) / 'master.dat',
         Path(convert.GAMEDATA) / 'critter.dat']
games.extend(Path(convert.MUSIC_DIR) / (track + '.acm') for track in convert.MUSIC.values())
missing = [str(p) for p in games + [exe] if not p.is_file() or not p.stat().st_size]
if missing:
    sys.exit('Fehlende oder leere Dateien (siehe README.md)\n' + '\n'.join(missing))
try:
    with convert.f2dat.Dat(games[0]) as master:
        if not master.read('text/english/game/combat.msg'):
            raise ValueError('combat.msg')
    with convert.f2dat.Dat(games[1]) as critter:
        if not critter.entries:
            raise ValueError('critter.dat')
except (OSError, KeyError, ValueError, struct.error, zlib.error) as error:
    sys.exit(f'Englische Fallout-2-Daten fehlen oder sind beschädigt. Bitte DAT-Dateien erneut kopieren. {error}')
if not os.access(exe, os.X_OK):
    sys.exit('Spiel nicht ausführbar. ZIP erneut entpacken.')
for line in subprocess.check_output(['otool', '-L', exe], text=True).splitlines()[1:]:
    lib = line.strip().split(' (')[0]
    if lib.startswith('/opt/homebrew/') and not Path(lib).exists():
        sys.exit(f'{lib} fehlt. Bitte brew install sdl2-compat sdl2_image ausführen.')
if not shutil.which('ffmpeg') or 'interplayacm' not in subprocess.check_output(
        ['ffmpeg', '-hide_banner', '-decoders'], text=True):
    sys.exit('FFmpeg mit Interplay ACM fehlt. Bitte brew install ffmpeg ausführen.')

SPAWN_URL = 'https://github.com/diasurgical/devilutionx-assets/releases/latest/download/spawn.mpq'
SPAWN_SHA256 = '64427cd7c1ba904eaa2e0031c16a6b136d0ecef9abc888c5ff8344b459356e38'


def digest(path):
    checksum = hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            checksum.update(chunk)
    return checksum.hexdigest()


def prepare_archive():
    if not demo:
        try:
            mpq = convert.d1mpq.MpqArchive(full)
            try:
                if (max(offset + size for offset, size, _, _ in mpq.blocks) > full.stat().st_size
                        or any(len(mpq.read(fr'levels\{area}data\{area}_1.pal')) != 768
                               for area in ('l1', 'l2', 'l3', 'l4'))):
                    raise ValueError('Unvollständiges Archiv')
            finally:
                mpq.close()
        except (OSError, KeyError, ValueError, IndexError, struct.error, zlib.error) as error:
            sys.exit(f'DIABDAT.MPQ defekt. Original neu kopieren und ./play.sh --repair starten. '
                     f'Für die Demo DIABDAT.MPQ aus diesem Ordner verschieben. {error}')
        return digest(full)
    if os.path.lexists(archive):
        if archive.is_file() and digest(archive) == SPAWN_SHA256:
            return SPAWN_SHA256
        sys.exit('spawn.mpq hat eine falsche Prüfsumme. Datei aus dem Ordner verschieben und erneut starten.')
    print('Diablout-Demo bis Ebene 2. Lade spawn.mpq von GitHub (ca. 25 MB).')
    with tempfile.TemporaryDirectory(dir=root) as folder:
        temp = Path(folder) / 'spawn.mpq'
        try:
            subprocess.run(['curl', '-q', '--fail', '--location', '--proto', '=https',
                            '--connect-timeout', '15', '--max-time', '300', '--output', temp,
                            SPAWN_URL], check=True)
        except subprocess.CalledProcessError:
            sys.exit('Download unterbrochen. Verbindung prüfen und ./play.sh erneut starten.')
        if digest(temp) != SPAWN_SHA256:
            sys.exit('Falsche SHA-256-Prüfsumme. Download verworfen. Bitte später erneut starten.')
        temp.replace(archive)
    return SPAWN_SHA256


def inventory():
    return {str(p.relative_to(mod)): p.stat().st_size for p in mod.rglob('*')
            if p.is_file() and not p.name.startswith('.')}

def install():
    protected = (data, mod.parent, mod, Path(convert.MOD), ini, state, state.with_suffix('.tmp'), data / '.lock')
    if any(path.is_symlink() for path in protected):
        sys.exit('Profil oder Mod ist verlinkt. Bitte getrennte lokale Profilordner verwenden.')
    data.mkdir(exist_ok=True)
    lock = (data / '.lock').open('a')
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        sys.exit('Diablout läuft bereits.')
    os.set_inheritable(lock.fileno(), True)
    winds = [Path(convert.MUSIC_DIR) / (track + '.acm') for track in convert.MENU_WINDS]
    source = {
        'winds': [digest(path) if path.is_file() else None for path in winds],
        'archive': archive.name,
        'sha256': prepare_archive(),
        'fallout': [[p.stat().st_size, p.stat().st_mtime_ns] for p in games],
    }
    stamp = convert.stamp()
    try:
        last = json.loads(state.read_text())
        current = (mod / 'stamp').read_text().strip()
    except (OSError, ValueError):
        last, current = {}, ''
    if (options.repair or current != stamp or not isinstance(last, dict)
            or last.get('games') != source or last.get('files') != inventory()):
        if shutil.disk_usage(data).free < 2 * 1024**3:
            sys.exit('Für die Konvertierung bitte 2 GiB freigeben.')
        print('Diablout erzeugt Spieldaten. Dies dauert mehrere Minuten.')
        start = time.monotonic()
        try:
            subprocess.run([sys.executable, '-Bu', 'tools/fallout/convert.py'], check=True)
        except subprocess.CalledProcessError:
            sys.exit(f'Konvertierung fehlgeschlagen. {archive.name} und Fallout-2-Daten prüfen, '
                     'beschädigte Dateien ersetzen und ./play.sh --repair erneut starten.')
        if (mod / 'stamp').read_text().strip() != stamp:
            sys.exit('Paket während Installation geändert. Bitte erneut starten.')
        temp = state.with_suffix('.tmp')
        temp.write_text(json.dumps(dict(games=source, files=inventory())))
        temp.replace(state)
        print(f'Konvertierung in {time.monotonic()-start:.0f} Sekunden abgeschlossen.')
    if not ini.exists() or ini.read_text().strip() == '[Mods]\nfallout=1':
        ini.write_text('[Mods]\nfallout=1\n[Language]\nCode=en\n[Graphics]\nWidth=1280\nHeight=800\nFullscreen=0\n')
    if 'fallout=1' not in ini.read_text().splitlines():
        sys.exit('Fallout deaktiviert. Zum Schutz der Spielstände bitte ./play.sh --repair starten.')
    print('Diablout Alpha 1 bereit.', archive.name, data.name)
    if not options.check:
        os.environ.update(DIABLOUT_ALPHA='1', FALLOUT_TITLE='1')
        for key in list(os.environ):
            if key.startswith('FALLOUT_') and key != 'FALLOUT_TITLE':
                del os.environ[key]
        os.execv(exe, [str(exe), '--data-dir', str(root), '--config-dir', str(data),
                       '--save-dir', str(data), '--diablo', '-n'])

try:
    install()
except (OSError, subprocess.CalledProcessError) as err:
    sys.exit(f'{err}\nBitte Dateien und Schreibrechte prüfen. Siehe README.md.')
