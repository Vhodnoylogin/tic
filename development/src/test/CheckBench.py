"""Check working clearances at the generated workstations, without a game or renderer."""
from argparse import ArgumentParser
from math import cos, hypot, pi
from pathlib import Path
import subprocess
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


def bounds(points):
    return tuple((min(axis), max(axis)) for axis in zip(*points))


def check_trough(mesh, sections):
    bath = mesh('trough')
    brine, _ = bath['Brine']
    (lo, hi), (front, back), (floor, top) = bounds(brine)
    radius, centre, stretch = hi, (front + back)/2, (back - front)/(hi - lo)
    if abs(hi + lo) > .001 or abs(top - 3.45) > .001 or top >= 3.48:
        raise ValueError('Bath centre or water height does not match the splash')

    # Undo the measured oval so the same conservative radial tests used
    # on the round brewing vessels apply, including between adjacent staves.
    def polar(x, y, z):
        return x, (y-centre)/stretch, z

    shell, faces = bath['Staves']
    for vertices, radii in ((brine, (0, radius)), ([p for p in shell if p[2] == 4], (19, 21))):
        if not vertices or any(min(abs(hypot(*polar(*p)[:2])-r) for r in radii) > .001 for p in vertices):
            raise ValueError('Brine and wooden rim do not follow the same oval')
    circular = [polar(*p) for p in shell], faces
    inner, outer = radial_limits(circular, 0, 0, top)
    foot, base = radial_limits(circular, 0, 0, floor)
    if radius*cos(pi/32) < inner or radius > min(outer, base)*cos(pi/20):
        raise ValueError('Brine leaves a gap or protrudes through the wood')
    clearance = min(foot, inner)*cos(pi/20)
    wave, _ = mesh('ripple')['Ripple']
    for x, y, z in wave:
        # Scene::Present hides each wave at .72 seconds, growing at 24/s.
        if z < 0 or hypot(*polar(x*.72*24, y*.72*24, 0)[:2]) >= clearance:
            raise ValueError('Quench ripple crosses the staves')
    for label, rows in sections.items():
        for y, left, right in rows:
            if any(hypot(*polar(x, y, 0)[:2]) >= clearance for x in (left, right)):
                raise ValueError(f'Centred {label} crosses the bath at {y}')


def lateral_extents(parts):
    """Conservative widths by face height for either handedness."""
    spans = set()
    for points, triangles in parts.values():
        for face in triangles:
            (left, right), _, (bottom, top) = bounds([points[i] for i in face])
            spans.add((bottom, top, max(abs(left), abs(right))))
    return spans


def check_gap_view(hammer, markers):
    """Trace a centred blank through the actual VR inspection pose for each hand."""
    from AutotestScenarios import finish_weapon
    from CheckVirtualHands import local

    # The inward tip and two outer ends of each chevron on gap.nif.
    targets = []
    for sign in (-1, 1):
        part = [p for p in markers if sign*p[0] > 0]
        targets.extend((min(part, key=lambda p: abs(p[0])), min(part, key=lambda p: p[1]),
                        max(part, key=lambda p: p[1])))

    def triangles(grip):
        # Scene::Hammer for the horizontal tool, forward +Y and up +Z.
        gx, gy, gz = grip
        for name, (points, indices) in hammer.items():
            turned = [(gx-y, gy+20+z, gz-x) for x, y, z in points]
            for i, j, k in indices:
                a = turned[i]
                yield name, a, subtract(turned[j], a), subtract(turned[k], a)

    count = 0
    for left in (False, True):
        moves = finish_weapon(True, gaps=True, left_handed=left)
        inspect = next(step for step in moves if step['name'] == 'Inspect gaps')
        hand = inspect['args']['frame']['left' if left else 'right']
        x, y, z, *basis = local(hand, True, left)
        if basis != [0, 1, 0, 0, 0, 1]:
            raise ValueError('Update the hammer orientation for the inspection pose')
        eyes = [(((7 if left else -7) + offset)/.78, -47/.78, 53/.78) for offset in (-2.3, 0, 2.3)]
        parked = list(triangles((x, y, z)))
        centred = list(triangles((0, y, z)))
        old_hits = 0
        for section in range(1, 32):
            # The blue guide floats 0.38 above the stock. Use the nominal
            # surface for each possible centre, before any deformation.
            for dx, dy, dz in targets:
                point = (dx, dy + (section-16)*36/32, dz + 3.38)
                for eye in eyes:
                    if obscured(eye, point, parked):
                        raise ValueError(f'Hammer obscures a guide at section {section}, left={left}')
                    count += 1
                if not old_hits and obscured(eyes[1], point, centred):
                    old_hits += 1
        if not old_hits:
            raise ValueError('The centred hammer should cover some guide positions')
    return count


def check_smithy(mesh, model):
    # The handle points along local +Z. Its striking face is +X.
    hammer, tongs, anvil = mesh('hammer'), mesh('tongs'), mesh('anvil')
    face = bounds(anvil['TICAnvilFace'][0])
    if face[:2] != ((-12, 12), (-28, 28)) or face[2][1] != 0:
        raise ValueError('Anvil top differs from the working rectangle')
    centre = lateral_extents(anvil)
    for name in ('forge', 'trough'):
        side = lateral_extents(mesh(name))
        if any(a+b >= 46 for z0, z1, a in centre for z2, z3, b in side if z0 <= z3 and z1 >= z2):
            raise ValueError(f'Anvil and {name} intersect at the mirrored station spacing')
    sections = {}
    if model:
        lines = subprocess.check_output([model, '--forge-sections'], text=True).splitlines()
        for line in lines:
            label, *values = line.split()
            sections.setdefault(label, []).append(tuple(map(float, values)))
        point, = sections.pop('hammer')
        grip, = sections.pop('grip')
        if set(sections) != {'stock', 'dagger', 'sword'} or any(len(s) != 33 for s in sections.values()):
            raise ValueError('Missing simulated blade sections')
        striking = bounds(hammer['TICHammerHead'][0])[0][1]
        low, high = bounds(hammer['Grip'][0])[2]
        if point != (0, 20, -striking) or not low <= -point[1]-8 < -point[1]+5 <= high:
            raise ValueError('Hammer strike plane or wrapped grip does not cover the hand')
        if grip != (0, -40, 1.5):
            raise ValueError('Support hand is not centred between the handles')
        for side, sign in (('Left', -1), ('Right', 1)):
            # The tongs are attached to the stock at (0,-17,1.5).
            jaw = tongs[f'TICTongs{side}0'][0]
            bar = bounds(tongs[f'TICTongs{side}3'][0])
            if not bar[1][0] < grip[1]+17 < bar[1][1] or any(not -2.1 <= x*sign < 0 for x in bar[0]):
                raise ValueError('Tongs extend outside the support grip')
            reach = min(sign*x for x, _, _ in jaw)
            span, thickness = bounds(jaw)[1:]
            if not thickness[0] < 0 < thickness[1]:
                raise ValueError('Jaw misses the stock mid-plane')
            for label, rows in sections.items():
                if not any(span[0] <= y+17 <= span[1] and (right if sign > 0 else -left) >= reach
                           for y, left, right in rows):
                    raise ValueError(f'{side} jaw misses the {label}')
        pivot = bounds(tongs['TICTongsPivot'][0])[2]
        if max(map(abs, pivot)) > 1.5:
            raise ValueError('Tongs pivot intersects the anvil after a flip')

    check_trough(mesh, sections)
    rays = check_gap_view(hammer, mesh('gap')['Gap'][0])
    print(f'Verified {rays} guide sightlines and centred hammer obstruction')
    print('Verified forge working face, bath and ripples' +
          (', hammer, tongs and three simulated profiles' if model else ''))


def verify(folder, reader, model=None):
    def mesh(name):
        nif = reader.NifFile(str(folder / (name + '.nif')))
        return {shape.name: (list(shape.verts), list(shape.tris)) for shape in nif.shapes}

    check_smithy(mesh, model)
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
    parser.add_argument('--model', type=Path, help='Compiled tic-workshop-tests for tool contacts and blade profiles')
    parser.add_argument('--assets', type=Path, default=Path(__file__).resolve().parents[3] / 'target/assets/Data')
    args = parser.parse_args()
    library = args.pynifly.resolve(strict=True)
    if not (library / 'pyn/pynifly.py').is_file() or not (library / 'NiflyDLL.dll').is_file():
        parser.error('Expected the same io_scene_nifly as the asset build')
    sys.path.insert(0, str(library))
    from pyn import pynifly
    verify(args.assets.resolve(strict=True) / 'meshes/TIC', pynifly, args.model)
