"""Tristram re-dressed with Fallout 2 art, plus Fallout townsfolk.

Reads the town map from the user's DIABDAT.MPQ at convert time. Tiles keep Tristram's collision and purpose (streets clear the few rocks in their way):
houses stay houses, trees stay trees, the rivers stay rivers. NPC spots, stairs and portals are untouched.
"""
import collections
import struct

import convert as c
import d1gfx
import level
import temple
import townart
import townvault

SIZE = 48  # Megatiles; the four Tristram sectors together.
TILES = SIZE * 2
SECTORS = [('sector4s', 0, 0, 23, 23), ('sector2s', 23, 0, 25, 23), ('sector3s', 0, 23, 23, 25), ('sector1s', 23, 23, 25, 25)]
NPCS = [(62, 63), (55, 79), (24, 32), (55, 62), (62, 71), (71, 84), (80, 20), (43, 66), (11, 53), (58, 16), (56, 14), (59, 20)]
ENTRIES = [(75, 68), (25, 31), (49, 22), (18, 69), (41, 81), (57, 40), (59, 40), (61, 40), (63, 40)]
TRIGGERS = [(25, 29), (49, 21), (17, 69), (41, 80)]  # Tristram's; the first, the stairs down, is the temple's doorway now (temple.py).
SHAFT = (57, 40)  # Where the maintenance shaft the hero opens comes out: player 1's DefaultTristramPortalPositions (town_data.h). A closed hatch until then.
WARPS = TRIGGERS[1:]  # Catacombs, caves, hell: closed until the hero has been there (IsWarpOpen). Same order in FalloutDrawTownTile.
# Piece ids the engine treats specially in town, or fills empty space with.
RESERVED = {116, 127, 128, 129, 155, 156, 157, 159, 161, 211, 213, 215, 216, 218, 357, 359, 426}
# Tristram's buildings, drawn with continuous Fallout walls and roofs. Rectangles stop short of the NPC spots.
# look -> wall family, column ranges of its joined strip to use, wall height on screen, rows of a baked parapet to drop, soften.
# The ranges hold one material each: a family joins corner posts, braces, vents and other materials, which made one wall a
# patchwork (barn boards with and without braces, a shanty of four sheet kinds, the church's lighter corner stone).
HIDEOUT = (46, 12, 52, 20)
GATE = [(WARPS[0][0] + dx, WARPS[0][1] - 1) for dx in (-1, 0, 1)]
WALLS = {'hideout': ('adw', ((56, 184),), 181, 16, False),
         'adobe': ('adw', ((55, 236),), 112, 16, True), 'plank': ('cni', ((178, 238), (275, 338), (550, 668)), 104, 12, False),
         'shed': ('ware', ((117, 177), (182, 280), (330, 396), (520, 562)), 112, 0, False), 'shanty': ('jcs', ((2, 48),), 100, 0, False),
         'hide': ('ylf', ((150, 245),), 92, 0, False)}
FLAP_DOORS = {'hide'}  # A tent has an opening, not a plank door.
# look -> window kind (arch, pane = glass, one in three lit, board = boarded up), half width, sill and top above the ground, spacing; all in pixels.
WINDOWS = {'hideout': None, 'adobe': ('pane', 7, 46, 66, 80), 'plank': ('board', 8, 44, 66, 80), 'shed': ('pane', 9, 72, 86, 96), 'shanty': ('board', 6, 46, 62, 64), 'hide': None}
ROOFS = {look: (['ruf%d' % n for n in family], percent) for look, family, percent in (
    ('hideout', range(2000, 2014), 63), ('adobe', range(1000, 1014), 92), ('plank', range(2000, 2014), 74),
    ('shed', range(1000, 1014), 62), ('shanty', range(2000, 2014), 86), ('hide', range(1000, 1014), 70))}
# look -> roof shape (gable, pyramid, lean = one slope, parapet = flat behind a rim) and its rise in pixels per tile (parapet: depth of the roof behind the rim).
SHAPES = {'hideout': ('gable', 13), 'adobe': ('parapet', 7), 'plank': ('gable', 7), 'shed': ('gable', 5), 'shanty': ('lean', 4), 'hide': ('pyramid', 6)}
BUILDINGS = [
    ([temple.RECT], 'temple', None),  # Tristram's church with its tower; the facade is Fallout's (temple.py), so no door is painted.
    ([(46, 40, 53, 46)], 'plank', 'left'), ([(26, 48, 30, 52)], 'shanty', 'right'), ([(46, 54, 56, 60)], 'adobe', 'left'),
    ([(60, 56, 70, 61)], 'shed', 'left'), ([(36, 64, 41, 69)], 'plank', 'right'), ([(70, 66, 74, 72)], 'shanty', 'left'),
    ([(46, 74, 53, 81)], 'adobe', 'right'), ([(68, 78, 72, 82)], 'shed', 'left'), ([HIDEOUT], 'hideout', None), ([(74, 16, 78, 21)], 'hide', 'right'),
]
TRISTRAM_HOUSES = [(46, 54, 56, 64), (60, 56, 70, 64), (36, 64, 42, 69), (46, 74, 55, 81), (48, 18, 50, 20), (74, 16, 79, 21)]
# Own street plan over Tristram's trails: (width in tiles, points).
# One connected net: main street from the church door east, then south past the tavern to the square; a side street off it
# to the portals. A wall hides the ground up to (its height / 32) tiles to its north-west, so streets pass houses only on
# their south or east side; the alley between tavern and workshop would be invisible.
ROADS = [(3, [(25, 33), (25, 43), (41, 43), (41, 62), (58, 62)]), (3, [(41, 48), (58, 48), (58, 41)])]
FIELDS = [(76, 37, 82, 41), (44, 27, 52, 34)]
# Wrecks on open ground, away from the streets. A placement that would block a path is skipped.
WRECK_SPOTS = [(36, 34), (66, 44), (20, 56), (36, 56), (76, 56), (56, 34), (34, 74), (78, 32), (66, 28)]
# Scenery beside house fronts, chosen by position.
DECOR = ['boxes1', 'crate1', 'trash1', 'barrel', 'junk1', 'crate2', 'boxes3', 'trash3', 'junk3']
LAMPS = ['strlit1', 'strlit3']
CORN = ['corn1', 'corn2', 'corn3', 'corn4', 'corn5']
# Rivers as rough center lines; solid tiles near them become water.
RIVERS = [
    [(3, 0), (4, 3), (6, 6), (7, 8), (5, 12), (7, 16), (9, 21), (10, 27), (11, 29), (10, 33), (9, 36), (11, 41), (13, 44), (15, 48), (17, 52), (19, 56), (21, 61), (23, 65), (25, 71), (27, 75), (29, 79), (31, 82), (33, 86), (32, 91), (33, 95)],
    [(63, 0), (65, 7), (67, 10), (68, 15), (69, 19), (69, 24), (71, 27), (69, 31), (70, 38), (71, 42), (72, 46), (73, 49), (75, 54), (77, 58), (79, 61), (80, 66), (82, 72), (83, 77), (83, 86), (84, 95)],
    [(83, 0), (84, 6), (85, 11), (87, 15), (87, 22), (86, 29), (85, 35), (85, 43), (84, 49), (82, 54), (80, 58), (79, 61)],
]
RIVER_REACH = 2
WATER_SOLID = 1  # Blocks walking only: shots and light cross the rivers, as in Tristram.
# South and west of these the rock forest runs in straight rows too; those are not fences.
FOREST_ROWS = 60
FOREST_COLS = 11
FOREST_WEST = (25, 40)
VAULT_CONSOLE = (41, 78)  # Behind the shaft, clear of the return tile.
MIN_POOL = 4  # Smaller specks of water near a river are shore rocks.
GRAVEYARD = (33, 16, 40, 31)
SQUARE = (58, 70, 7)  # Packed dirt around the well: center and radius.
WELL = (60, 70)
TREES = ['tree1', 'tree2', 'tree3', 'tree5']
CROSSES = ['cross01', 'cross02', 'cross03', 'cross04', 'cross05', 'cross06']
RUBBLE = ['rock01', 'rock05', 'drock1', 'rock03', 'rock07']
# Larger scenery tried on free clusters of solid rock tiles.
WRECKS = ['car1', 'car3', 'carspec1', 'car2', 'carspec2', 'shorcar1', 'truck2', 'rock08', 'watrtank']
FENCE_EXTRAS = ['brl1000', 'tirs000', 'brl2000']
FENCE_FIRE = 'woodfire'
SIDE_FIRE_NEAR = (58, 66, 26)  # Burning barrels only close to where people live.
# Diablo asset -> (Fallout critter, frame count, facing, code).
TOWNERS = {
    'towners\\smith\\smithn': ('nmboxx', 16, 3, 'aa'),
    'towners\\healer\\healer': ('nmdocc', 20, 2, 'aa'),
    'towners\\butch\\deadguy': ('nmpeas', 8, 3, 'ba'),
    'towners\\twnf\\twnfn': ('nmfatt', 16, 3, 'aa'),
    'towners\\strytell\\strytell': ('narobe', 25, 3, 'aa'),  # The Arroyo elder's own critter: hooded, the voice is hers.
    'towners\\drunk\\twndrunk': ('nmlosr', 18, 3, 'aa'),
    'towners\\townwmn1\\witch': ('nflynn', 19, 3, 'aa'),  # Lynette, whose voice she has.
    'towners\\townwmn1\\wmnn': ('nfpeas', 18, 3, 'aa'),
    'towners\\townboy\\pegkid1': ('nachld', 20, 3, 'aa'),
}
NAMES = {
    'Griswold the Blacksmith': 'Slug the Gunsmith', 'Pepin the Healer': 'Doc Yarrow',
    'Wounded Townsman': 'Wounded Settler', 'Ogden the Tavern owner': 'Tubbs the Bartender',
    'Cain the Elder': 'Sage', 'Farnham the Drunk': 'Rotgut the Drunk',
    'Adria the Witch': 'Vesper the Chemist', 'Gillian the Barmaid': 'Dusty the Waitress',
    'Wirt the Peg-legged boy': 'Stub the Peg-legged Kid', 'TOWN_COW\tCow': 'TOWN_COW\tBrahmin',
}
# The townsfolk's short names, for dialog texts (voices.story). The engine has its own copy for the store menus
# (`FalloutText` in fallout_mod.cpp).
PEOPLE = {
    'Griswold': 'Slug', 'Pepin': 'Doc Yarrow', 'Ogden': 'Tubbs', 'Cain': 'Sage', 'Farnham': 'Rotgut',
    'Adria': 'Vesper', 'Gillian': 'Dusty', 'Wirt': 'Stub',
}
HEIGHT = 128


def read_town(mpq):
    """Tristram as {tile: piece}, the collision table and piece statistics."""
    prefix = 'levels\\towndata\\town'
    tileset = d1gfx.Tileset(mpq.read(prefix + '.cel'), mpq.read(prefix + '.min'), mpq.read(prefix + '.til'), 16)
    pal = d1gfx.load_pal(mpq.read(prefix + '.pal'))
    pieces = {}
    for name, x0, y0, w, h in SECTORS:
        data = mpq.read('levels\\towndata\\%s.dun' % name)
        ids = struct.unpack_from('<%dH' % (w * h), data, 4)
        for y in range(h):
            for x in range(w):
                mega = ids[y * w + x]
                if mega:
                    tileset.mega_grid(mega - 1, (x0 + x) * 2, (y0 + y) * 2, pieces)
    stats = {}
    for piece in set(pieces.values()):
        image, mask = tileset.piece_image(piece)
        px, opaque = image.tobytes(), mask.tobytes()
        top, sums, n = 256, [0, 0, 0], 0
        for y in range(256):
            for x in range(64):
                if opaque[y * 64 + x]:
                    top = min(top, y)
                    if y >= 224:
                        for k in range(3):
                            sums[k] += pal[px[y * 64 + x]][k]
                        n += 1
        stats[piece] = ([v / max(1, n) for v in sums], 256 - top)
    return pieces, mpq.read(prefix + '.sol'), stats


def line_points(points):
    out = []
    for (x0, y0), (x1, y1) in zip(points, points[1:]):
        steps = max(abs(x1 - x0), abs(y1 - y0), 1)
        out += [(x0 + (x1 - x0) * i // steps, y0 + (y1 - y0) * i // steps) for i in range(steps)]
    return out + [points[-1]]


def forecourt_tiles():
    x0, y0, x1, y1 = temple.FORECOURT
    return {(x, y) for x in range(x0, x1 + 1) for y in range(y0, y1 + 1)}


def road_tiles():
    out = set()
    for width, points in ROADS:
        reach = width // 2
        out |= {(x + a, y + b) for x, y in line_points(points) for a in range(-reach, reach + 1) for b in range(-reach, reach + 1)}
    return out


def neighbors(tile):
    x, y = tile
    return [(x + a, y + b) for a in (-1, 0, 1) for b in (-1, 0, 1) if a or b]


def components(tiles):
    left, out = set(tiles), []
    while left:
        start = left.pop()
        group, todo = {start}, [start]
        while todo:
            for n in neighbors(todo.pop()):
                if n in left:
                    left.remove(n)
                    group.add(n)
                    todo.append(n)
        out.append(group)
    return out


def iter_run(tiles, start, dx, dy):
    x, y = start[0] + dx, start[1] + dy
    while (x, y) in tiles:
        yield (x, y)
        x, y = x + dx, y + dy


def classify(pieces, sol, stats):
    """Sorts Tristram's tiles into building/water/bridge/fence/grave/tree/rock/path."""
    every = {(x, y) for x in range(TILES) for y in range(TILES)}
    solid = {t for t in pieces if sol[pieces[t]] & 1}
    height = lambda t: stats[pieces[t]][1]
    rgb = lambda t: stats[pieces[t]][0]
    kinds = {}
    # Tristram's houses reach up to the NPC spots; ours stop short, and the strip in between is open ground.
    for x0, y0, x1, y1 in TRISTRAM_HOUSES:
        solid -= {(x, y) for x in range(x0, x1 + 1) for y in range(y0, y1 + 1)}
    # A street that looks open must be open.
    # Clear the old rocks and tree from the threshold and its approaches.
    solid -= {(x, y) for x in range(48, 51) for y in (21, 22)}
    # Clear the old solid doorway behind the Vault shaft. Keep the rocks on either side.
    solid -= {(x, y) for x in range(39, 43) for y in (78, 79)}
    solid -= road_tiles()  # Also keeps scenery off the asphalt, see plan_scenery.
    solid -= forecourt_tiles()  # Tristram's churchyard wall and the old stairs' walls in front of the temple.
    for rects, look, _ in BUILDINGS:
        for x0, y0, x1, y1 in rects:
            for x in range(x0, x1 + 1):
                for y in range(y0, y1 + 1):
                    kinds[x, y] = ('building', look)
    # Standing room: NPCs and stairs, and the tiles a wall in front of them would hide them behind.
    for x, y in NPCS + WARPS + [SHAFT]:
        for a, b in [(0, 0), (1, 0), (0, 1), (-1, 0), (0, -1), (1, 1), (2, 2), (3, 3)]:
            if (x, y) == WARPS[0] and b == -1:
                continue  # The wall immediately behind the trigger carries the gate.
            if kinds.get((x + a, y + b), ('', 0))[0] == 'building':
                del kinds[x + a, y + b]
                solid.discard((x + a, y + b))
    for t in every - set(pieces) - set(kinds) - road_tiles():
        kinds[t] = ('rock', 0)
    # Tristram's two walkable bridge pieces. A gap near a river's
    # approximate center line can also be dry land inside a bend.
    for t, piece in pieces.items():
        if piece in (311, 312) and t not in solid:
            kinds[t] = ('bridge', 0)
    for river in RIVERS:
        line = line_points(river)
        band = {(x + a, y + b) for x, y in line for a in range(-RIVER_REACH - 1, RIVER_REACH + 2) for b in range(-RIVER_REACH - 1, RIVER_REACH + 2)}
        water = {t for t in band if t in pieces and t not in kinds and t in solid}
        for t in water:
            kinds[t] = ('water', 0)
    for group in components({t for t, k in kinds.items() if k[0] == 'water'}):
        if len(group) < MIN_POOL:
            for t in group:
                kinds[t] = ('rock', 0)
    x0, y0, x1, y1 = GRAVEYARD
    rest = solid - set(kinds)
    for t in rest:
        if t[1] >= FOREST_ROWS or t[0] < FOREST_COLS or (t[0] < FOREST_WEST[0] and t[1] >= FOREST_WEST[1]):
            continue
        for dx, dy in ((1, 0), (0, 1)):
            run = 1 + sum(1 for _ in iter_run(rest, t, dx, dy)) + sum(1 for _ in iter_run(rest, t, -dx, -dy))
            if run >= 7:
                kinds[t] = ('fence', 0)
    for t in solid - set(kinds):
        if x0 <= t[0] <= x1 and y0 <= t[1] <= y1:
            kinds[t] = ('grave', 0)
        elif height(t) >= 130:
            kinds[t] = ('tree', 0)
        else:
            kinds[t] = ('rock', 0)
    # Dense rock forest becomes a mountain painted on the ground. It stays solid.
    rocks = {t for t, k in kinds.items() if k[0] == 'rock'}
    for t in rocks:
        if sum(n in rocks for n in neighbors(t)) >= 5:
            kinds[t] = ('mountain', 0)
    for t in set(pieces) - set(kinds):
        r, g, b = rgb(t)
        cx, cy, radius = SQUARE
        if r > g * 1.16 or (t[0] - cx) ** 2 + (t[1] - cy) ** 2 <= radius ** 2:
            kinds[t] = ('path', 0)
    return kinds, solid


def tile_hash(t):
    return (t[0] * 73 + t[1] * 151 + t[0] * t[1]) & 0xFFFF


def shrink(image, width):
    """Scales rubble art down so that it sits on one tile."""
    w, h, px, base = image
    if w <= width:
        return image
    out_h = h * width // w
    out = [px[(y * h // out_h) * w + x * w // width] for y in range(out_h) for x in range(width)]
    return width, out_h, out, base * width // w


def scenery_images(master, f2pal):
    images = {}
    scrub = [name for _, name in temple.SCRUB]
    for name in set(scrub + TREES + CROSSES + RUBBLE + WRECKS + FENCE_EXTRAS + DECOR + LAMPS + CORN + [FENCE_FIRE, 'well2', 'doorcomp']):
        f, px = level.rgb_frame(master, 'art/scenery/%s.frm' % name, f2pal)
        images[name] = (f.w, f.h, px, 6)
    for name in sorted(set(scrub)) + RUBBLE + CROSSES + FENCE_EXTRAS + [FENCE_FIRE]:
        images[name] = shrink(images[name], 54)
    return images


def cut(image, single=False):
    """Cuts an image, anchored on tile (0, 0), into 64x256 piece columns per tile. Returns {(a, b): img}."""
    w, h, px, base = image
    lowest = {}
    for x in range(w):
        for y in range(h - 1, -1, -1):
            if px[y * w + x]:
                lowest[x] = y
                break
    corners = set()
    tall = h > w * 1.2  # Trees and signposts: only the trunk touches the ground.
    for x, y in lowest.items():
        if tall and y < h - 20:
            continue
        sx, sy = x - w // 2, y - h + base
        corners.add((round((sx / 32 + sy / 16) / 2), round((sy / 16 - sx / 32) / 2)))
    a0, a1 = min(a for a, _ in corners), max(a for a, _ in corners)
    b0, b1 = min(b for _, b in corners), max(b for _, b in corners)
    ground = {(a, b) for a in range(a0, a1 + 1) for b in range(b0, b1 + 1)}
    if single:
        ground = {(0, 0)}  # Takes exactly one tile, so that Tristram's collision stays as it is.
    # Overhang wider than the footprint goes on walkable tiles beneath it.
    canopy = set()
    for x in lowest:
        sx = x - w // 2
        if not any(0 <= sx - ((a - b) * 32 - 32) < 64 for a, b in ground | canopy):
            d = (sx + 32) // 32
            canopy.add(((d + 1) // 2, -(d // 2)))
    tiles = sorted(ground | canopy, key=lambda t: -(t[0] + t[1]))
    out = {t: [[None] * 64 for _ in range(256)] for t in tiles}
    lost = 0
    for y in range(h):
        for x in range(w):
            rgb = px[y * w + x]
            if rgb is None:
                continue
            sx, sy = x - w // 2, y - h + base
            for a, b in tiles:
                i = sx - ((a - b) * 32 - 32)
                j = sy - ((a + b) * 16 + 15) + 255
                if 0 <= i < 64 and 0 <= j < 256 and j <= 255 - (31 - (i if i < 32 else 63 - i)) // 2:
                    out[(a, b)][j][i] = rgb
                    break
            else:
                lost += 1
    if single:
        for tile, rows in out.items():
            if tile not in ground:
                rows[224:] = [[None] * 64 for _ in range(32)]  # A walkable piece may not paint its floor blocks.
    return out, lost, ground


def tracks_of(dat, name, code):
    dirs, _, shift = c.Critter(dat, name).load(code)
    return c.placed(dirs, shift, False)


def render(pts, count, width, cmap, last_only):
    frames = []
    picks = [len(pts) - 1] * count if last_only else c.retime(count, len(pts), None, None)
    for i in picks:
        f, x, y = pts[i]
        canvas = c.Canvas(width, HEIGHT)
        canvas.blit(f, width // 2 + x - f.w // 2, HEIGHT - c.FEET_MARGIN + y - f.h, cmap)
        frames.append(c.encode_cel_frame(canvas))
    return frames


def convert_townsfolk(dat, cmap):
    for path, (name, count, facing, code) in TOWNERS.items():
        c.write(path + '.cel', c.build_group(render(tracks_of(dat, name, code)[facing], count, 96, cmap, code == 'ba')))
    tracks = tracks_of(dat, 'mabrom', 'aa')
    c.write('towners\\animals\\cow.cel', c.build_cl2([render(tracks[d], 12, 128, cmap, False) for d in c.DIR_MAP]))
    text = c.read_tsv('towners/towners.tsv')
    for old, new in NAMES.items():
        if old not in text:
            raise SystemExit('towners.tsv: missing ' + old)
        text = text.replace(old, new)
    c.write('txtdata\\towners\\towners.tsv', text.encode('utf-8'))


def plan_scenery(kinds, cuts, grounds, blocked):
    """Picks art for each tile. Returns {tile: (name, part)} and the extra solid tiles it needs."""
    placed = {}
    solid_extra = set()
    streets = road_tiles()

    def put(name, tile, need_free_ground=None):
        ground = [(tile[0] + a, tile[1] + b) for a, b in grounds[name]]
        if any(t in streets for t in ground):
            return False
        if any((t in placed and placed[t][1] in grounds[placed[t][0]]) or kinds.get(t, ('', 0))[0] in ('building', 'water', 'bridge', 'mine') for t in ground):
            return False
        if need_free_ground is not None and sum(t in need_free_ground for t in ground) * 2 < len(ground):
            return False
        if not reachable(blocked | set(ground)):
            return False
        blocked.update(ground)
        for a, b in cuts[name]:
            spot = (tile[0] + a, tile[1] + b)
            if (a, b) in grounds[name]:
                placed[spot] = (name, (a, b))
            elif spot not in placed and kinds.get(spot, ('', 0))[0] in ('', 'path'):
                placed[spot] = (name, (a, b))  # Canopy over open ground; dropped where something else stands.
        solid_extra.update(ground)
        return True

    if not put('doorcomp', VAULT_CONSOLE):
        raise SystemExit('town layout: no room for the Vault terminal')
    if not put('well2', WELL):
        raise SystemExit('town layout: no room for the well')
    for tile in sorted(t for t, k in kinds.items() if k[0] == 'tree'):
        put(TREES[tile_hash(tile) % len(TREES)], tile)
    for tile in sorted(t for t, k in kinds.items() if k[0] == 'grave'):
        put(CROSSES[tile_hash(tile) % len(CROSSES)], tile)
    rocks = {t for t, k in kinds.items() if k[0] == 'rock'}
    wrecks = sum(bool(put(WRECKS[k % len(WRECKS)], spot)) for k, spot in enumerate(WRECK_SPOTS))
    print('town: wrecks', wrecks)
    def rubble(tile):
        nearby = {placed[t][0] for t in neighbors(tile) if t in placed}
        choices = [name for name in RUBBLE if name not in nearby] or RUBBLE
        return choices[townart.tile_hash(*tile) % len(choices)]

    for tile in sorted(rocks):
        if tile not in placed:
            put(rubble(tile), tile)
    # Fence dressing at irregular spacing. Fire only near the houses.
    gap = 0
    cx, cy, reach = SIDE_FIRE_NEAR
    fence = sorted(t for t, k in kinds.items() if k[0] == 'fence')
    for tile in fence:
        gap -= 1
        if gap <= 0:
            near = (tile[0] - cx) ** 2 + (tile[1] - cy) ** 2 < reach ** 2
            name = FENCE_FIRE if near and tile_hash(tile) % 3 == 0 else FENCE_EXTRAS[tile_hash(tile) % len(FENCE_EXTRAS)]
            kinds[tile] = ('fence-extra', name)
            put(name, tile)
            gap = 8 + tile_hash(tile) % 7
    for tile in sorted(t for t, k in kinds.items() if k[0] == 'mountain'):
        if tile_hash(tile) % 11 == 0:
            put(rubble(tile), tile)
    # House fronts: junk at irregular spacing, street lamps along the road side, corn in the fields.
    for tile, name in temple.SCRUB:
        if tile not in kinds and tile not in blocked:
            put(name, tile)
    for rects, look, _ in BUILDINGS:
        if look == 'temple':
            continue
        x0, y0, x1, y1 = rects[-1]
        front = [(x, y1 + 1) for x in range(x0, x1 + 1)] + [(x1 + 1, y) for y in range(y0, y1 + 1)]
        for k, tile in enumerate(front):
            if tile in kinds or tile in blocked:
                continue
            h = tile_hash(tile)
            if k == 1 or k == len(front) - 2:
                put(LAMPS[h % len(LAMPS)], tile)
            elif h % 4 == 0:
                put(DECOR[h % len(DECOR)], tile)
    for fx0, fy0, fx1, fy1 in FIELDS:
        for x in range(fx0, fx1 + 1, 2):
            for y in range(fy0, fy1 + 1):
                if (x, y) not in kinds and (x, y) not in blocked:
                    put(CORN[tile_hash((x, y)) % len(CORN)], (x, y))
    for tile, kind in kinds.items():
        if kind[0] in ('tree', 'grave', 'rock') and (tile not in placed or placed[tile][1] not in grounds[placed[tile][0]]):
            placed[tile] = (rubble(tile), (0, 0))  # Solid in Tristram, so it must stay solid and visible.
    return placed, solid_extra


def reachable(walls):
    start = (75, 68)
    seen, todo = {start}, collections.deque([start])
    while todo:
        x, y = todo.popleft()
        for n in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if 0 <= n[0] < TILES and 0 <= n[1] < TILES and n not in seen and n not in walls:
                seen.add(n)
                todo.append(n)
    return all(tile in seen for tile in NPCS + ENTRIES + WARPS + [SHAFT] + temple.DOORWAY + [temple.RETURN])


def fence_rows(kinds):
    """Fence tiles that get a rail, with its axis. Tristram's walls are two tiles thick: one rail runs between the rows."""
    fence = {t for t, k in kinds.items() if k[0] in ('fence', 'fence-extra')}
    rails = {}
    for x, y in fence:
        along_x = (x - 1, y) in fence or (x + 1, y) in fence
        along_y = (x, y - 1) in fence or (x, y + 1) in fence
        if along_x and not ((x, y - 1) in fence and (x, y + 1) not in fence and not along_y):
            if (x, y - 1) not in fence:
                rails[x, y] = 'x'
        if along_y and (x - 1, y) not in fence:
            rails.setdefault((x, y), 'y')
    return rails


def rail_rows(axis):
    """A wooden post-and-rail section across one tile, 256 rows tall like every column."""
    rows = [[None] * 64 for _ in range(256)]
    post, rail, dark = (86, 64, 42), (112, 86, 58), (40, 30, 22)

    def put(i, j, rgb):
        if 0 <= i < 64 and 0 <= j < 256:
            rows[j][i] = rgb

    for i in range(64):
        base = 247 + (i - 32) // 2 if axis == 'x' else 247 + (32 - i) // 2
        for lift in (34, 20):
            put(i, base - lift, rail)
            put(i, base - lift - 1, rail)
            put(i, base - lift + 1, dark)
    for i0 in (8, 40):
        base = 247 + (i0 - 32) // 2 if axis == 'x' else 247 + (32 - i0) // 2
        for j in range(base - 44, base):
            put(i0, j, dark)
            put(i0 + 1, j, post)
            put(i0 + 2, j, post)
    return rows


def convert(mpq, master, dat, f2pal, cmap, preview=None):
    """Writes the town into the mod. With `preview` it only saves the picture there."""
    pieces_orig, sol, stats = read_town(mpq)
    kinds, solid = classify(pieces_orig, sol, stats)
    if not set(townvault.MINE) <= solid:
        raise ValueError('Missing solid ground under the mine')
    for tile in townvault.MINE:
        kinds[tile] = ('mine', 0)
    images = scenery_images(master, f2pal)
    cuts, grounds = {}, {}
    for name, image in images.items():
        cuts[name], _, grounds[name] = cut(image, name not in WRECKS and name != 'well2')
    facade = temple.facade(master, f2pal)
    for t in temple.FIRE_BOWLS:
        kinds[t] = ('building', 'temple')
    walls = (solid | {t for t, k in kinds.items() if k[0] == 'building'}) - set(temple.DOORWAY)
    if not reachable(walls):
        raise SystemExit('town layout: an NPC or stair is walled in')
    placed, extra = plan_scenery(kinds, cuts, grounds, walls)
    walls |= extra
    # Picture.
    art = townart.Art(master, f2pal)
    buildings = [townart.Building(*b) for b in BUILDINGS]
    footprint = set().union(*(b.footprint() for b in buildings)) & {t for t, k in kinds.items() if k[0] == 'building'}
    slabs, apron, shadows = set(), set(), []
    for b in buildings:
        for x0, y0, x1, y1 in b.rects:
            if b.look == 'temple':
                # Only the eastern foot casts a visible shadow. Avoid a square behind the ridge.
                shadows.append(((x1 - 1, y0 + 2, x1, y1 - 1), 90))
                continue
            slabs |= {(x, y) for x in range(x0 - 2, x1 + 3) for y in range(y0 - 2, y1 + 3)}
            apron |= {(x, y) for x in range(x0 - 1, x1 + 2) for y in range(y0 - 1, y1 + 2)}
            rise = townart.roof_at(townart.roof_box((x0, y0, x1, y1), *SHAPES[b.look], None), (x0 + x1 + 1) / 2, (y0 + y1 + 1) / 2)[0]
            shadows.append(((x0, y0, x1, y1), WALLS[b.look][2] + max(0, int(rise))))
    shadows.append(((16, 68, 16, 70), 48))
    props = [t for t, (name, part) in placed.items() if part in grounds[name] and name not in CORN and kinds.get(t, ('', 0))[0] != 'building']
    cx, cy, radius = SQUARE
    slabs |= {(x, y) for x in range(TILES) for y in range(TILES) if (x - cx) ** 2 + (y - cy) ** 2 <= radius ** 2}
    fields = {(x, y) for x0, y0, x1, y1 in FIELDS for x in range(x0, x1 + 1) for y in range(y0, y1 + 1)}
    apron.update((x, y) for x in range(38, 45) for y in range(78, 83))
    plan = {'roads': ROADS, 'slabs': slabs, 'apron': apron, 'fields': fields, 'manholes': WARPS[1:2], 'shadows': shadows, 'props': props,
            'interior': temple.interior()}
    ground = townart.paint_ground(art, kinds, plan)
    ground.paste(facade.steps, temple.origin(facade, townart.iso), facade.steps)
    canvas = townart.paint_buildings(art, [b for b in buildings if b.look != 'temple'], townart.walls_for(master, f2pal, WALLS), ROOFS, SHAPES, WINDOWS, FLAP_DOORS)
    townart.hideout_facade(canvas, HIDEOUT, master, f2pal)
    temple.ridge(canvas, art, townart.iso, townart.noise_field)
    inside = temple.place(canvas, facade, townart.iso)
    # The doorway's pixels go to tiles drawn before anyone standing in it; those no such tile reaches stay out, the floor shows.
    first = min((x + y, x) for x, y in temple.DOORWAY)
    behind = {t for t in footprint if (t[0] + t[1], t[0]) < first}
    shaft = townvault.vault_shaft(master, f2pal, True)
    townart.manhole(ground, WARPS[2], shaft)
    mine = townvault.mine(master, f2pal)
    if preview:
        dropped = inside.copy()
        townart.Columns(lambda rgb: 1).slice_buildings(dropped, behind)
        inside.paste((0, 0, 0, 0), mask=dropped.getchannel('A'))
        picture = ground.convert('RGBA')
        picture.alpha_composite(inside)
        picture.alpha_composite(canvas)
        x, y = townart.iso(*WARPS[1])
        dx, dy = townvault.MINE_OFFSET
        picture.alpha_composite(mine, (x + dx, y + dy))
        picture.convert('RGB').save(preview)
        return
    c.write('txtdata\\fallout\\temple.tsv', temple.table(temple.click_tiles(inside, townart.tile_at)))
    # Palette: 1-127 from this picture, 128-255 shared with sprites and UI.
    extra_colors = []
    for name in sorted(images):
        w, h, px, _ = images[name]
        extra_colors += [p for p in px if p]
    extra_colors += [townart.MARK] * (len(extra_colors) // 40)  # The center line is thin; without this it loses its color.
    extra_colors += townart.PAINTED * (len(extra_colors) // 60)  # Doors and windows likewise.
    extra_colors += [townart.HIDEOUT_LIGHT] * 3500  # Keep the narrow lit panes amber after quantization.
    cover = townart.scenery(master, f2pal, *townart.COVER)
    import gear
    hatch = gear.closed_hatch(master, f2pal)
    extra_colors += [p[:3] for p in list(cover.getdata()) * 3 + list(hatch.getdata()) if p[3]]  # The trapdoors of warps not open yet, the shaft's hatch.
    closed = townvault.vault_shaft(master, f2pal, False)
    extra_colors += [v[:3] for im in (shaft, closed, mine) for v in im.getdata() if v[3] >= 128]
    colors = townart.palette_of(ground, canvas, extra_colors)
    base = mpq.read('levels\\towndata\\town.pal')
    palette = bytes(base[:3]) + bytes(colors) + bytes(base[128 * 3:])
    c.write('levels\\towndata\\town.pal', palette)
    # Cut for the engine.
    columns = townart.Columns(townart.nearest_in(colors))
    columns.slice_buildings(canvas, footprint)
    columns.slice_buildings(inside, behind)
    for tile, (name, part) in placed.items():
        if kinds.get(tile, ('', 0))[0] != 'building':
            columns.stamp(tile, cuts[name][part])
    for tile, axis in fence_rows(kinds).items():
        if kinds[tile][0] != 'fence-extra':  # A barrel, tires or a fire stand in the fence's line there; rails across them float.
            columns.stamp(tile, rail_rows(axis))
    alternative = townart.Columns(columns.nearest)
    townvault.stamp(columns, townvault.MINE, mine, WARPS[1], townvault.MINE_OFFSET)
    for tile in GATE:
        alternative.tiles[tile] = columns.tiles[tile].copy()
    canvas.paste((0, 0, 0, 0), (0, 0, *canvas.size))
    townart.hideout_shutter(canvas, WARPS[0])
    alternative.slice_buildings(canvas, GATE)
    # Frames after the map's: the warps' trapdoors while closed, then the maintenance shaft's hatch (order of Warps in FalloutDrawTownTile).
    covers = townart.cover_frames(ground, colors, [(WARPS[0], None), (WARPS[1], cover), (WARPS[2], closed), (SHAFT, hatch)], c.encode_cel_frame, c.Canvas)
    c.write('levels\\towndata\\fgrnd.cel', c.build_group(townart.ground_frames(townart.indexed_ground(ground, colors), c.encode_cel_frame, c.Canvas) + covers))
    frames = townart.column_frames(columns, c.encode_cel_frame, c.Canvas)
    frames += townart.column_frames(alternative, c.encode_cel_frame, c.Canvas, GATE)
    c.write('levels\\towndata\\fcols.cel', c.build_group(frames))
    # The tileset now only carries collision: blank pieces, solid or not.
    ts = level.Tileset(mpq, master, f2pal, 'towndata', 'town', 'town.pal', 16, gain=(1, 1), has_amp=False, palette=palette, reserved=RESERVED, mirrored=True)
    floor = ts.floor('edg5000')  # Only shows if fgrnd.cel/fcols.cel fail to load (FalloutDrawTownTile falls back to the tileset).
    water = ts.add_piece([0] * 16, WATER_SOLID)
    wall = ts.add_piece([0] * 16, 7)
    chosen = {}
    for x in range(TILES):
        for y in range(TILES):
            kind = kinds.get((x, y), ('', 0))[0]
            chosen[x, y] = water if kind == 'water' else wall if (x, y) in walls else floor
    made = {}
    ids = [[0] * SIZE for _ in range(SIZE)]
    for my in range(SIZE):
        for mx in range(SIZE):
            four = (chosen[mx * 2, my * 2], chosen[mx * 2 + 1, my * 2], chosen[mx * 2, my * 2 + 1], chosen[mx * 2 + 1, my * 2 + 1])
            if four not in made:
                made[four] = ts.add_mega(list(four))
            ids[my][mx] = made[four]
    print('town: megas', len(made))
    ts.save()
    for name, x0, y0, w, h in SECTORS:
        data = bytearray(struct.pack('<HH', w, h))
        for y in range(y0, y0 + h):
            for x in range(x0, x0 + w):
                data += struct.pack('<H', ids[y][x])
        c.write('levels\\towndata\\%s.dun' % name, bytes(data))
    # Automap: dungeon coordinates start at megatile 8. Id 1 draws a wall marker, 2 draws nothing.
    data = bytearray(struct.pack('<HH', 40, 40))
    for y in range(40):
        for x in range(40):
            data += struct.pack('<H', 1 if (x * 2 + 16, y * 2 + 16) in walls else 2)
    c.write('levels\\towndata\\automap.dun', bytes(data))
    # The engine patches fixed entries of this table in town, so keep the original's length.
    c.write('levels\\towndata\\automap.amp', struct.pack('<156H', 1, *[0] * 155))
    convert_townsfolk(dat, cmap)
