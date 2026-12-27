"""Project the desktop script's view angles onto a hot pot and exercise the compiled model."""
import math
from pathlib import Path
import subprocess
import sys

from AutotestScenarios import brew_desktop


def angles():
    steps = list(brew_desktop())
    names = [part['name'] for part in steps]
    start, end = names.index('Lower ladle'), names.index('Lift ladle')
    for index, action in ((start, 'down'), (end, 'up')):
        args = steps[index]['args']
        if args['action'] != action or args['key'] != 'mouseLeft':
            raise ValueError('Missing left-button hold during stirring')
    for step in steps[start - 1:end]:
        if step['tool'] == 'scenario':
            z, x = [part['args']['command'] for part in step['args']['steps']]
            if not z.startswith('player.setangle z ') or not x.startswith('player.setangle x '):
                raise ValueError('Expected yaw and pitch input')
            yield math.radians(float(z.split()[-1])), math.radians(float(x.split()[-1]))


def verify(executable, eye):
    points = []
    for yaw, pitch in angles():
        distance = (eye - 10) / math.tan(pitch)
        # QASmoke starts facing 4.541615 radians. The station centre is 80 units ahead.
        x, y = distance * math.sin(yaw - 4.541615), distance * math.cos(yaw - 4.541615) - 80
        points.append(f'{x} {y}')
    data = '\n'.join([str(len(points)), *points]) + '\n'
    result = subprocess.check_output([str(executable), '--desktop-stir'], input=data, text=True, timeout=5)
    samples = set()
    for row in result.splitlines():
        rate, scooping, turns = row.split()
        if scooping != '1' or abs(float(turns) - 2) > .001:
            raise ValueError(f'Incomplete stirring at eye {eye} and {rate} Hz ({turns} turns)')
        samples.add(int(rate))
    if samples != {30, 45, 60, 72, 90, 120, 144, 165, 180}:
        raise ValueError('Missing rates in desktop stirring replay')
    return len(samples)


if __name__ == '__main__':
    model = Path(sys.argv[1]).resolve(strict=True)
    total = sum(verify(model, height) for height in (50.25, 50.5, 50.75))
    print(f'{total} desktop stirring sequences reached the scoop step.')
