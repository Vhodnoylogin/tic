"""Seamless diffuse and tangent space normal fields for TIC's original props."""
from math import atan2, cos, sin, sqrt, floor, tau
from random import Random


def grain(grid_size, generator):
    grid = [[generator.uniform(-1, 1) for _ in range(grid_size)] for _ in range(grid_size)]

    def tile(u, v):
        x, y = u * grid_size, v * grid_size
        i, j = floor(x), floor(y)
        a, b = x - i, y - j
        a, b = a * a * (3 - 2 * a), b * b * (3 - 2 * b)
        top, bottom = grid[j % grid_size], grid[(j + 1) % grid_size]
        return ((1 - b) * ((1 - a) * top[i % grid_size] + a * top[(i + 1) % grid_size])
                + b * ((1 - a) * bottom[i % grid_size] + a * bottom[(i + 1) % grid_size]))
    return tile


LIQUIDS = {
    'wine': (128, 46, 66), 'mead': (186, 110, 38), 'water': (43, 110, 134),
    'elixir': (183, 55, 62), 'magicka': (65, 130, 179), 'stamina': (81, 152, 67),
}


def generate_surfaces(dds, folder):
    size = 128
    random = Random(0x544943)
    knots, fine, pits, fragments = [grain(scale, random) for scale in (5, 17, 39, 91)]
    materials = {
        'wood': ((117, 73, 39), 76, .80),
        'stone': ((87, 82, 79), 51, 1.15),
        'metal': ((117, 123, 128), 192, .41),
        'coal': ((95, 31, 10), 28, 1.6),
        'water': (LIQUIDS['water'], 172, .58),
    }
    for material, (base, gloss, strength) in materials.items():
        height = []
        for y in range(size):
            for x in range(size):
                u, v = x / size, y / size
                a, b, c, d = knots(u, v), fine(u, v), pits(u, v), fragments(u, v)
                if material == 'water':
                    # A curved highlight follows the rotating surface. Fade the
                    # wave at the centre and lip to keep both seams smooth.
                    dx, dy = u-.5, v-.5
                    r = sqrt(dx*dx + dy*dy)
                    wave = 4*atan2(dy,dx) + r*46 + 2.2*a + .42*b
                    edge = min(1, 15*r, max(0, 14*(.5-r)))
                    value = .39*a + .18*b + .09*c + edge*(.48*sin(wave) + .16*sin(2*wave))
                elif material == 'wood':
                    wave = tau * (v * 12 + .38 * a + .15 * sin(tau * u))
                    value = (.30 * sin(wave) + .17 * sin(3 * wave) + .25 * a
                             + .24 * pits(.09 * sin(tau * u), v) + .14 * d)
                elif material == 'metal':
                    value = .26 * a + .3 * b + .28 * c + .16 * d + .07 * sin(y * tau * 44 / size + a)
                elif material == 'coal':
                    value = min(1, abs(a + .63 * b + .33 * c)) + .23 * d
                else:
                    value = .46 * a + .31 * b + .29 * c + .27 * d
                height.append(value)

        def at(x, y):
            return height[(y % size) * size + x % size]

        def normal(x, y):
            dx = (at(x - 1, y) - at(x + 1, y)) * strength
            dy = (at(x, y - 1) - at(x, y + 1)) * strength
            length = sqrt(dx * dx + dy * dy + 1)
            return tuple(round(127.5 * (1 + v / length)) for v in (dx, dy, 1)) + (gloss,)

        # The liquids share their wave field and gloss. Only the colour varies.
        palette = LIQUIDS if material == 'water' else {material: base}
        for name, tint in palette.items():
            def diffuse(x, y, colour=tint):
                factor = 1 + at(x, y) * (.26 if material == 'metal' else .46)
                return tuple(max(0, min(255, round(c * factor))) for c in colour) + (255,)

            dds(folder / (name + '.dds'), size, size, diffuse)
        dds(folder / (material + '_n.dds'), size, size, normal)
