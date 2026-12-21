"""Short, non-looping soundscapes from Fallout 2's master.dat."""
import array
import subprocess
import tempfile

import convert as c


# First and last regular level, source, audible RMS. Adjacent areas share
# machinery so that the transition from mine to Enclave base is gradual.
SOUNDS = (
    # Settlement. Outdoor sounds alternate with nearby activity in townsounds.tsv.
    (0, 0, 'brdchirp', 1100),
    (0, 0, 'brdswell', 1050),
    (0, 0, 'cricket', 950),
    (0, 0, 'gntlwind', 1000),
    (0, 0, 'dogbark2', 1050),
    (0, 0, 'brdchir1', 1050),
    # Temple. The faint outdoor sounds give way to vermin and movement below.
    (1, 2, 'chimes1', 950),
    (1, 3, 'gustwin1', 1050),
    (1, 4, 'pebble1', 1100),
    (1, 4, 'water', 1000),
    (1, 4, 'bats1', 1000),
    (1, 4, 'squeak', 950),
    (2, 4, 'animal1', 950),
    (3, 5, 'rattle', 1000),
    (3, 6, 'footstep', 1000),
    # Gang territory. The lower floors border the mine's machinery.
    (5, 6, 'dice1', 1050),
    (5, 7, 'drunklaf', 1050),
    (5, 8, 'shots1', 1050),
    (5, 8, 'clank1', 1100),
    (5, 8, 'sodoorsd', 1000),
    (6, 8, 'bangpipe', 1150),
    (7, 8, 'steam', 1050),
    (7, 8, 'mechpump', 1200),
    (8, 8, 'ore', 1100),
    # Caves and Enclave base.
    (9, 10, 'bats', 1150),
    (9, 11, 'water1', 1050),
    (9, 12, 'pebble', 1300),
    (9, 12, 'gustwind', 1200),
    (9, 12, 'ore1', 1250),
    (13, 14, 'hmxxxxbf', 1100),  # A distant cry, well below a nearby character.
    (10, 14, 'bangpip1', 1200),
    (11, 14, 'crane', 1350),
    (11, 16, 'mechpum1', 1350),
    (11, 16, 'steam1', 1100),
    (12, 16, 'vent', 1250),
    (12, 16, 'elevato1', 1350),
    (13, 16, 'scdoorsd', 1250),
    (13, 16, 'winddoor', 1200),
    (13, 16, 'electric', 1150),
    (14, 16, 'jupiter', 1300),
    (15, 16, 'clang1', 1150),
)
# Original voiced lines, kept whole. No boss lines, quest information or orders to the player.
RADIO = ('gate1', 'powr1', 'powr7_a')


# Mine-only layers. One human call per playlist. Trim the two combat
# recordings before the body hits the floor, then pitch and echo the call.
# First/last floor, output, source, source seconds, playback rate, low-pass Hz, RMS.
MINE_SOUNDS = (
    (9, 10, 'shaft_cry', 'hfxxxxbe', .78, 19600, 1750, 1700),
    (11, 12, 'depot_cry', 'hmxxxxbe', .84, 18700, 1480, 1750),
    (9, 10, 'tunnel_skitter', 'mascrpaa', None, 16400, 2900, 1620),
    (10, 11, 'lurker', 'mathngaa', None, 17500, 1550, 1850),
    (11, 12, 'deathclaw_growl', 'maclw2aa', None, 17900, 1350, 1980),
    (9, 9, 'mine_hoist', 'saturn', None, 11200, 900, 1650),
    (9, 11, 'hollow_steel', 'belltoll', None, 8700, 800, 1500),
    (10, 12, 'deep_resonance', 'jupiter', None, 10200, 680, 1900),
    (12, 12, 'pressure_drop', 'coolant', None, 12200, 1050, 1650),
)


# Same fields as MINE_SOUNDS. Add only a few motifs to each floor so
# ordinary environmental sounds still separate the unsettling ones.
TEMPLE_SOUNDS = (
    (1, 3, 'stone_chimes', 'chimes', None, 9200, 1700, 1320),
    (1, 4, 'wall_swarm', 'maanttaa', None, 15700, 3150, 1420),
    (2, 4, 'buried_breath', 'mamtntaa', None, 15900, 1500, 1450),
    (3, 4, 'crypt_wail', 'hfxxxxbd', .79, 15900, 1630, 1550),
    (4, 4, 'crypt_throat', 'malienaa', None, 17300, 1290, 1570),
)
HIDEOUT_SOUNDS = (
    (5, 6, 'behind_wall', 'laughte1', None, 15300, 740, 1300),
    (5, 8, 'dragging', 'animal', None, 17000, 1560, 1510),
    (5, 8, 'room_cry', 'hmxxxxbd', .88, 20700, 1240, 1650),
    (6, 8, 'locked_gate', 'clank', None, 14800, 1200, 1420),
    (7, 8, 'slow_steps', 'footste1', None, 16000, 1250, 1550),
)
VAULT_SOUNDS = (
    (13, 16, 'shaft_motor', 'elv1_1', None, 11900, 860, 1710),
    (13, 16, 'servo_hunt', 'marobtaa', None, 14800, 1940, 1460),
    (14, 15, 'wet_lab', 'maquenaa', None, 16100, 1310, 1560),
    (15, 16, 'bulkhead', 'scdoorsb', None, 13500, 1240, 1650),
    (15, 16, 'core_pulse', 'electric', None, 9300, 1050, 1450),
)


def filtered(data, filters, target):
    # Filter before setting level. Fade both ends, including the tail of the room echo.
    data = subprocess.run(['ffmpeg', '-v', 'error', '-i', 'pipe:0', '-af', filters,
                           '-ac', '1', '-ar', '22050', '-f', 's16le', 'pipe:1'],
                          input=data, stdout=subprocess.PIPE, check=True).stdout
    samples = array.array('h', data)
    fade = min(220, len(samples) // 2)
    for i in range(fade):
        for j in (i, -1 - i):
            samples[j] = round(samples[j] * i / fade)
    if not any(samples):
        raise ValueError('Silent ambience')
    return c.leveled(c.wav_bytes(samples.tobytes(), 22050), target)


def town_sources():
    """Position, hearing radius in tiles, Fallout effect, low-pass Hz and audible RMS."""
    from town import NPCS, WELL, GRAVEYARD
    smith, doc, _, bar, _, drunk, chemist, waitress, _, cow, _, calf = NPCS
    return (
        (bar, 10, 'saloon', 1800, 1460),
        (bar, 9, 'laughter', 1800, 1450),
        (bar, 8, 'dice', 2200, 1460),
        (waitress, 9, 'potspans', 1800, 1450),
        (smith, 11, 'carrepar', 2950, 1710),
        (smith, 10, 'clang', 1850, 1550),
        (WELL, 9, 'puddle1', 4200, 1630),
        (WELL, 8, 'water1', 3700, 1510),
        (doc, 8, 'potspan1', 2600, 1320),
        (chemist, 9, 'chemical', 3400, 1530),
        (drunk, 8, 'drunkla1', 1500, 1390),
        (cow, 13, 'mabromaa', 2400, 1790),
        (calf, 11, 'mabromaq', 1900, 1570),
        (GRAVEYARD[:2], 14, 'vulture', 3000, 1220),
    )


def convert(master):
    rows = ['first\tlast\tradio\tpath']

    def save(first, last, name, data, radio=False):
        path = 'sfx\\fallout\\ambience\\' + name + '.wav'
        c.write(path, data)
        rows.append(f'{first}\t{last}\t{int(radio)}\t{path}')

    with tempfile.TemporaryDirectory() as tmp:
        def sound(name):
            return c.decode_acm(master, name, tmp)

        local = ['x\ty\tradius\tpath']
        for (x, y), radius, source, cutoff, target in town_sources():
            # Give town its own mix when the same recording is used underground.
            path = f'sfx\\fallout\\ambience\\town_{source}.wav'
            c.write(path, filtered(sound(source), f'lowpass=f={cutoff}', target))
            local.append(f'{x}\t{y}\t{radius}\t{path}')
        c.write(r'txtdata\fallout\townsounds.tsv', ('\n'.join(local) + '\n').encode())

        for first, last, name, target in SOUNDS:
            # Slow the draft through a door into the low rumble of a ventilation duct.
            source = sound('winddoo1' if name == 'vent' else name)
            filters = 'asetrate=16000,aresample=22050,lowpass=f=650' if name == 'vent' else 'lowpass=f=3200'
            if name in ('shots1', 'footstep', 'sodoorsd', 'drunklaf'):
                filters = 'lowpass=f=1650'
            if name == 'hmxxxxbf':
                # Keep the existing Vault call but remove the shot and falling body.
                filters = 'atrim=start=0.16:end=0.82,asetpts=PTS-STARTPTS,afade=in:d=0.06,areverse,afade=in:d=0.12,areverse,lowpass=f=1450'
            if first == 0:
                # No stone-room reflections outdoors.
                filters = 'lowpass=f=6500'
            elif 5 <= first <= 8:
                filters += ',aecho=0.8:0.8:58|118:0.16|0.07'
            else:
                filters += ',aecho=0.8:0.75:103|247:0.24|0.11'
            save(first, last, name, filtered(source, filters, target))

        for first, last, name, source, end, rate, cutoff, target in (*MINE_SOUNDS, *TEMPLE_SOUNDS, *HIDEOUT_SOUNDS, *VAULT_SOUNDS):
            data = c.decode_acm(master, source, tmp, seconds=end)
            filters = f'asetrate={rate},aresample=22050,highpass=f=48,lowpass=f={cutoff}'
            if name in ('crypt_wail', 'room_cry'):
                filters = 'atrim=start=0.25,asetpts=PTS-STARTPTS,' + filters
            if name == 'lurker':
                # Start after the impact in the original attack sample.
                filters = 'atrim=start=0.62,' + filters
            if end is not None:
                filters += ',afade=in:d=0.075,areverse,afade=in:d=0.19,areverse'
            elif rate < 14000:
                # A slow swell rather than a nearby strike or a UI chime.
                filters += ',afade=in:d=0.48,areverse,afade=in:d=0.65,areverse'
            if first <= 4:
                filters += ',aecho=0.8:0.72:72|164|294|493|766|1080:0.41|0.32|0.23|0.17|0.105|0.05'
            elif first <= 8:
                filters += ',aecho=0.8:0.78:43|95|161:0.20|0.11|0.055'
            elif first <= 12:
                filters += ',aecho=0.78:0.72:83|191|367|629|953:0.36|0.28|0.20|0.12|0.06'
            else:
                filters += ',aecho=0.8:0.74:39|82|126|209|348:0.32|0.23|0.16|0.10|0.055'
            save(first, last, name, filtered(data, filters, target))

        # Build the radio squelch from the archive's electrical crackle and terminal chirp.
        crackle = c.pcm(sound('electric'))[0]
        noise = c.pcm(filtered(c.wav_bytes(crackle[:5500].tobytes(), 22050), 'highpass=f=650', 1150))[0]
        chirp = c.pcm(filtered(sound('nmselec1'), 'lowpass=f=2800', 1050))[0]
        for name in RADIO:
            speech = c.decode_acm(master, name, tmp, folder='sound/speech/power')
            voice = filtered(speech, 'highpass=f=350,lowpass=f=2950,aecho=0.8:0.8:72:0.13', 1900)
            samples = chirp + noise + c.pcm(voice)[0] + noise
            save(13, 16, name, c.wav_bytes(samples.tobytes(), 22050), radio=True)

    c.write('txtdata\\fallout\\ambience.tsv', ('\n'.join(rows) + '\n').encode())
