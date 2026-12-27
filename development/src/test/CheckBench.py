"""Check working clearances on the generated alchemy bench, without a game or renderer."""
from argparse import ArgumentParser
from math import hypot
from pathlib import Path
import sys


def subtract(a, b):
    return a[0]-b[0], a[1]-b[1], a[2]-b[2]


def cross(a, b):
    return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])


def dot(a, b):
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]


def obscured(eye, point, triangles):
    """Two-sided segment intersections, excluding hits at the sample itself."""
    ray = subtract(point, eye)
    for name, a, edge, side in triangles:
        p = cross(ray, side)
        det = dot(edge, p)
        if abs(det) < 1e-8:
            continue
        r = subtract(eye, a)
        x = dot(r, p) / det
        if not 0 <= x <= 1:
            continue
        q = cross(r, edge)
        y = dot(ray, q) / det
        if 0 <= y <= 1 - x and 0 < dot(side, q) / det < .99999:
            return name
    return None


def radial_limits(geometry, x, y, z):
    """Radii of a lathed shell at z, along the seam pointing to +X."""
    points, faces = geometry
    hits = []
    for tri in faces:
        for i, j in zip(tri, tri[1:] + tri[:1]):
            a, b = points[i], points[j]
            if (abs(a[1] - y) > .0001 or abs(b[1] - y) > .0001 or a[0] < x or b[0] < x
                    or a[2] == b[2] or not min(a[2], b[2]) <= z <= max(a[2], b[2])):
                continue
            hits.append(a[0] - x + (b[0] - a[0]) * (z - a[2]) / (b[2] - a[2]))
    if not hits:
        raise ValueError(f'Missing vessel wall at {z}')
    return min(hits), max(hits)


def check_liquids(bench):
    # Check top contact and the full thickness of each surface. Allow for
    # arbitrary rotations of the 40-sided liquid against the 32-sided walls.
    from math import cos, pi
    samples = 0
    issues = {}
    for i in range(1, 101):
        fraction = i / 100
        for name, x, y, z, radius in (
                ('Cauldron', 0, 0, 3 + fraction*7, 10.9),
                ('Filter', -24, 13, 10.1 + fraction*5, .6 + fraction*4.95),
                ('CopperStill', 24, 13, 12.1 + fraction*3, 2 + fraction*2.8)):
            inner, outer = radial_limits(bench[name], x, y, z)
            _, foot = radial_limits(bench[name], x, y, z - .25*radius/10.9)
            air = inner - radius*cos(pi/40)
            leak = radius - min(outer, foot)*cos(pi/32)
            for key, distance in (('gap', air), ('leak', leak)):
                if distance > .001:
                    issues[name, key] = max(issues.get((name, key), 0), round(distance, 3))
            samples += 1
    if issues:
        raise ValueError(f'Liquid surfaces do not fit their vessel walls: {issues}')
    return samples


def verify(folder, reader):
    def mesh(name):
        nif = reader.NifFile(str(folder / (name + '.nif')))
        return {shape.name: (list(shape.verts), list(shape.tris)) for shape in nif.shapes}

    bench = mesh('apothecary')
    triangles = [(name, points[i], subtract(points[j], points[i]), subtract(points[k], points[i]))
                 for name, (points, indices) in bench.items() for i, j, k in indices]
    # The same two nominal eye positions used for the QASmoke camera and
    # RealmLorkhan test driver, in local space. Also sample both VR eyes.
    desktop = (0, -80, 50.5)
    eyes = [desktop, *((offset / .88, -47 / .88, 53 / .88) for offset in (-2.3, 0, 2.3))]
    # A negative control. The old right-hand location put the bottle behind
    # the near wall of the mortar. A lost table or broken ray test must fail.
    blocker = obscured(desktop, (24, 1, 2), triangles)
    if blocker not in ('Mortar', 'MortarRim'):
        raise ValueError(f'Expected the old location behind the mortar, got {blocker}')

    samples = 0
    for name in ('vial', 'magicka_vial', 'stamina_vial'):
        bottle = mesh(name)
        for x in (-9, 9):
            for vertices, _ in bottle.values():
                for a, b, c in vertices:
                    # Keep clear of the cauldron, cutting board, mortar and table edge.
                    if not (abs(x + 1.18*a) < 14 and -23 < -17 + 1.18*b < -13 and c >= 0):
                        raise ValueError(f'{name} exceeds its display strip')
            body = bottle['Bottle'][0]
            samples_on_mesh = (min(body), max(body), min(bottle['Seal'][0]), max(bottle['Cork'][0]))
            for eye in eyes:
                for a, b, c in samples_on_mesh:
                    blocker = obscured(eye, (x + a*1.18, -17 + b*1.18, c*1.18), triangles)
                    if blocker:
                        raise ValueError(f'{name} at {x} obscured by {blocker} from {eye}')
                    samples += 1

    # The liquid surfaces must meet the cup wall without leaking through the outside.
    cups, _ = bench['Receivers']
    for x in (-24, 24):
        rings = [(hypot(a-x, b-13), z) for a, b, z in cups if abs(a-x) < 4]
        for radius, z in ((2.8, .48), (2.8, 3.6), (3.2, 3.6)):
            if not any(abs(r-radius) < .01 and abs(h-z) < .01 for r, h in rings):
                raise ValueError(f'Unexpected receiver dimensions at {x}')
    for name in ('infusion', 'magicka_infusion', 'stamina_infusion'):
        points, _ = mesh(name)['infusion']
        radius = max(hypot(x, y) for x, y, z in points) * 2.81 / 10.9
        if not 2.8 <= radius < 3 or min(z for x, y, z in points)*2.81/10.9 + .55 < .48:
            raise ValueError(f'{name} does not fit the receiver')
    fills = check_liquids(bench)
    print(f'Verified {samples} bottle sightlines, old obstruction, {fills} liquid levels and both cups')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--pynifly', type=Path, required=True)
    parser.add_argument('--assets', type=Path, default=Path(__file__).resolve().parents[3] / 'target/assets/Data')
    args = parser.parse_args()
    library = args.pynifly.resolve(strict=True)
    if not (library / 'pyn/pynifly.py').is_file() or not (library / 'NiflyDLL.dll').is_file():
        parser.error('Expected the same io_scene_nifly as the asset build')
    sys.path.insert(0, str(library))
    from pyn import pynifly
    verify(args.assets.resolve(strict=True) / 'meshes/TIC', pynifly)
