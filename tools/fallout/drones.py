"""Flight and impact art for the learned drones and tracking projectile."""

import convert as c
import gear
import props


def convert(dat, master, f2pal, cmap):
    """Match missile_sprites.tsv: firerun 8 x 12 and sklball 8 x 16 plus its 8-frame impact."""
    robot = c.Critter(dat, 'mafeye')
    dirs, _, shift = robot.load('ab')
    # Preserve the Eyebot's bob and remove its travel: missile velocity already moves it.
    tracks = c.placed(dirs, shift, True)

    def flight(direction, count, scale):
        frames = []
        track = tracks[direction]
        for i in c.retime(count, len(track), None, None):
            frame, x, y = track[i]
            image = gear.scaled(gear.rgba(frame, f2pal), scale)
            center = (48 + x * scale, 64 - 28 + (y + 27 - frame.h / 2) * scale)
            frames.append(gear.canvas_of(gear.placed(image, 96, 64, center), cmap))
        return frames

    gear.cl2('firerun', [flight(d, 12, 0.75) for d in c.DIR_MAP])
    seeker = [flight(d, 16, 0.53) for d in c.DIR_MAP]
    burst = props.pictures(master, f2pal, 'misc/expp')[:9]
    seeker.append([gear.canvas_of(gear.placed(gear.scaled(burst[i], 1.4), 96, 96, (51, 49)), cmap)
                   for i in c.retime(8, len(burst), None, None)])
    gear.cl2('sklball', seeker)
