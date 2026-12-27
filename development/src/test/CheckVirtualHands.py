"""Send scripted controller poses to TIC's compiled model. No headset or game required."""
from collections import Counter
from pathlib import Path
import subprocess
import sys

import AutotestScenarios as scripts


def local(hand, forge, left):
    # Invert the Core fixture's standing transform, station offset and scale.
    # OpenVR +Y points up, -Z is forward. Only the forge is offset sideways.
    m = hand['matrix']
    shift = (-7 if left else 7) if forge else 0
    scale = .78 if forge else .88
    grip = ((70*m[3] - shift) / scale, (-70*m[11] - 47) / scale, (70*(m[7] - 1.70) + 53) / scale)
    return (*grip, -m[2], m[10], -m[6], m[1], -m[9], m[5])


def sequence(steps, forge, left, cadence, publish_only=None):
    steps = list(steps)
    for index, step in enumerate(steps):
        args = step['args']
        if step['tool'] != 'driver' or args['action'] != 'publish':
            continue
        if step['name'] in ('Inspect blade', 'Neutral leave alchemy'):
            return
        # Exclude the entry gesture and idle controls before the bench exists.
        if 'enter ' in step['name']:
            continue
        frame = args['frame']
        tool = frame['left' if left else 'right']
        support = frame['right' if left else 'left']
        primary, secondary = (int(bool(item['controller']['pressed'] & scripts.TRIGGER)) for item in (tool, support))
        # Untimed publishes are replaced by the following action. Vary the
        # synthetic publish/observe interval, keeping explicit lease durations.
        duration = args['holdSeconds']
        if duration == 6:
            duration = cadence
            if publish_only is not None and step['name'].startswith('Stir '):
                # Model the cost of each synchronous observation from the
                # generated sequence, including the HUD read at one turn.
                duration = publish_only
                for following in steps[index+1:]:
                    if following['tool'] == 'driver':
                        break
                    duration += cadence - publish_only
        yield (duration, primary, secondary, *local(tool, forge, left), *local(support, forge, left))


def cases(slow):
    for left in (False, True):
        blades = ((False, False), (True, False), (True, True))
        for sword, gaps in blades:
            actions = scripts.finish_weapon(sword, gaps=gaps, left_handed=left)
            yield 'sword repair' if gaps else 'sword' if sword else 'dagger', left, True, actions, (
                0x12EB7 if sword else 0x1397E, 16 if gaps else 12, gaps, 0, 0, 0)
        for formula in ('health', 'magicka', 'stamina'):
            for distil in (False, True):
                actions = scripts.finish_potion(distil, formula, left_handed=left)
                # At 250 ms between poses the pot stays at full heat long
                # enough to lose tier II. It must still yield the right bottle.
                case = scripts.BrewCase(formula, distil)
                form = case.products[2 if distil else 0] if slow else case.expected
                yield formula + (' still' if distil else ' filter'), left, False, actions, (
                    int(form, 16), 0, False, 4, 4, 10)


def verify(executable, cadence, publish_only=None):
    problems = Counter()
    count = 0
    for name, left, forge, actions, expected in cases(slow=cadence == .25 and publish_only is None):
        if forge and publish_only is not None:
            continue
        poses = list(sequence(actions, forge, left, cadence, publish_only))
        rows = [(int(forge), int(left), len(poses)), *poses]
        payload = ''.join(' '.join(map(str, row)) + '\n' for row in rows)
        answers = subprocess.check_output([str(executable)], input=payload, text=True, timeout=15)
        samples = set()
        for answer in answers.splitlines():
            fps, z, form, hits, gap, cuts, pounds, stage, progress, fit = answer.split()
            point = int(fps), float(z)
            if point in samples:
                raise ValueError('Duplicate controller sample')
            samples.add(point)
            actual = tuple(int(x) for x in (form, hits, gap, cuts, pounds, stage))
            if actual != expected:
                problems[name, int(fps), actual, progress, fit] += 1
            count += 1
        if samples != {(fps, z) for fps in (30, 45, 60, 72, 90, 120, 144, 165, 180) for z in (-3.17, -2, 0, 2, 3.17)}:
            raise ValueError('Incomplete controller replay')
    if problems:
        print(f'Mismatches at {cadence} s by case, fps, (form, hits, gap, cuts, pounds, step), progress, fit')
        for key, failures in problems.most_common(15):
            print(key, failures)
        raise ValueError(f'{sum(problems.values())} of {count} virtual trajectories failed')
    return count


if __name__ == '__main__':
    model = Path(sys.argv[1]).resolve(strict=True)
    total = sum(verify(model, interval) for interval in (.075, .12, .20, .25))
    mixed = verify(model, .25, publish_only=.125)
    print(f'{total} fixed and {mixed} mixed-interval trajectories passed with both hands, '
          'nine rates and five height offsets.')
