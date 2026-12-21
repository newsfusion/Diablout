"""Run headless checks against an installed candidate, using disposable profiles."""
import concurrent.futures
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import wave

demo = '--demo' in sys.argv
if demo:
    sys.argv.remove('--demo')
root = Path(sys.argv[1]).resolve()
data = root / ('userdata-demo' if demo else 'userdata')
intro = data / 'mods/fallout/music/dintro.wav'
with wave.open(str(intro), 'rb') as music:
    if (music.getnchannels(), music.getsampwidth(), music.getframerate()) != (2, 2, 22050):
        sys.exit(f'Invalid menu music format: {intro}')
    if music.getnframes() < 10 * music.getframerate() or not any(music.readframes(22050)):
        sys.exit(f'Short or silent menu music: {intro}')
build = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else root / 'build'
exe = build / 'devilutionx.app/Contents/MacOS/devilutionx'
out = Path(tempfile.mkdtemp(prefix='diablout-qa-'))
print(out, flush=True)
env = {k: v for k, v in os.environ.items() if not k.startswith('FALLOUT_')}
env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', SDL_RENDER_DRIVER='software',
           FALLOUT_AUTOTEST='1', DIABLOUT_ALPHA='1', UBSAN_OPTIONS='halt_on_error=1')

env.pop('DIABLOUT_DEMO', None)
if demo:
    env['DIABLOUT_DEMO'] = '1'


def run(case):
    key, value, floor, seed = case.split(':')
    profile = out / case.replace(':', '-')
    (profile / 'mods').mkdir(parents=True)
    (profile / 'mods/fallout').symlink_to(data / 'mods/fallout')
    (profile / 'diablo.ini').write_text('[Language]\nCode=en\n[Mods]\nfallout=1\n[Game]\nSpeed=50\nRandomize Quests=0\n[Graphics]\nFullscreen=0\nWidth=1280\nHeight=800\n')
    log = profile / 'test.log'
    with log.open('w') as stream:
        try:
            result = subprocess.run([exe, '--data-dir', root, '--config-dir', profile,
                                     '--save-dir', profile, '--diablo', '-n', '--verbose'],
                                    env={**env, 'FALLOUT_HERO_MODEL': 'female' if seed == '42' else 'male', 'FALLOUT_START_LEVEL': floor, 'FALLOUT_AUTOTEST_SEED': seed,
                                         'FALLOUT_AUTOTEST_' + key: value}, stdout=stream,
                                    stderr=subprocess.STDOUT, timeout=420)
        except subprocess.TimeoutExpired:
            print(case, 'TIMEOUT', flush=True)
            return False
    text = log.read_text(errors='replace')
    passed = [line.split('AUTOTEST PASS ')[1] for line in text.splitlines() if 'AUTOTEST PASS ' in line]
    expected = value if value in ('stress', 'effects') else key.lower()
    ok = result.returncode == 0 and 'AUTOTEST FAIL' not in text and any(x.startswith(expected) for x in passed)
    ok &= '/mods/fallout/music/dintro.wav' in text.lower()
    if demo:
        ok &= 'found: spawn in' in text.lower() and 'found: diabdat in' not in text.lower()
        if key in ('TEMPLE', 'GUNS', 'CRITS'):
            track = 'dtowne' if floor == '0' else 'dlvla'
            size = (data / f'mods/fallout/music/{track}.wav').stat().st_size
            ok &= 'AUTOTEST music playing=true' in text and f'level_bytes={size} ' in text
        if key == 'TEMPLE':
            ok &= 'AUTOTEST demo blocked level 3 and shaft' in text
    print(case, 'OK' if ok else 'CHECK', result.returncode, passed[-3:], flush=True)
    return ok

cases = ['SAVES:cases:0:1', 'SAVES:stress:9:1', 'GEAR:1:1:1', 'GEAR:1:1:42']
if build == root / 'build':
    cases += [k + ':1:1:1' for k in ('ACTION', 'AMMO', 'HUD', 'SWAP', 'CRITS', 'TRAPS', 'RADS', 'GROUND')]
    cases += ['SKILLS:effects:1:1', 'DEATHS:1:9:1']
    cases += [f'AMBIENCE:1:{floor}:1' for floor in (0, 1, 5, 9, 13)]
if demo:
    cases = [f'{key}:1:{floor}:{seed}' for seed in (1, 42) for key, floor in (
        ('TEMPLE', 0), ('GUNS', 1), ('AMMO', 0), ('AMMO', 1), ('CRITS', 2), ('AMBIENCE', 0), ('AMBIENCE', 2))]
cases += ['DEATHSCREEN:new:1:1', 'DEATHSCREEN:saved:1:42']
with concurrent.futures.ThreadPoolExecutor(3) as pool:
    sys.exit(int(not all(list(pool.map(run, cases)))))
