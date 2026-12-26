"""Recheck a local TIC playback against the saved scenario, observations and log."""
from argparse import ArgumentParser
from hashlib import sha256
from pathlib import Path
import json
import math
import re


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read(path):
    return json.loads(path.read_bytes())


def verify(scenario_path, report_path):
    script = read(scenario_path)
    report = read(report_path)
    directory = Path(report['run'])
    state, result = (read(directory / name) for name in ('state.json', 'result.json'))
    require(script['name'].startswith('TIC ') and script['requireSaveCustody'] is True, 'Expected a TIC scenario')
    require(sha256(scenario_path.read_bytes()).hexdigest() == state['scenarioHash'], 'Wrong scenario')
    require(directory.name == state['id'] == result['id'] and report['admissionId'] == result['admissionId'],
            'Mismatched run artifacts')
    for item in (report, state, result):
        require(item['result'] == 'passed' and item['restored'] is True, 'Failed or unrestored run')
    require(report['launchNoticeClosed'] is True and state['done'] is True, 'Run still open')
    require(result['scenarioResult'] == 'passed' and result['collectionComplete'] is True
            and not result['restoreErrors'] and not result['collectionErrors'], 'Incomplete run')
    require((directory / 'steps.jsonl').stat().st_size > 0, 'Empty action log')
    log = (directory / 'evidence/TIC.log').read_text(encoding='utf-8')
    vr = state['gameEdition'] == 'vr'
    require(('TIC ready: VR=' + str(vr).lower()) in log and 'TIC entered' in log and 'TIC exited' in log,
            'Missing station lifecycle')
    require('[error]' not in log and '[critical]' not in log, 'Check TIC.log for errors')
    require(log.count('TIC entered ') == log.count('TIC exited:'), 'A station remained open')
    heights = [float(eye) - float(table) for eye, table in
               re.findall(r'TIC placed .*?headZ=(-?[\d.]+) stationZ=(-?[\d.]+)', log)]
    if heights:
        require(vr and len(heights) == log.count('TIC entered '), 'Missing VR placement')
        require(all(abs(h - 53) < 0.05 for h in heights), 'Unexpected height for the default VR fixture')

    checks = 0
    positions, received = [], []
    camera_target = None
    free_camera = False
    for i, action in enumerate(script['steps']):
        response = read(directory / f'step-{i:03d}.json')
        for rule in action.get('assert', []):
            value = response
            for part in rule['path'].split('.'):
                value = value[part]
            if 'equals' in rule:
                expected = rule['equals']
                valid = value == expected and isinstance(value, bool) == isinstance(expected, bool)
            elif 'contains' in rule:
                valid = rule['contains'] in value
            else:
                raise ValueError('Unsupported condition')
            require(valid, f"Unexpected result for {i} {action['name']} at {rule['path']}")
            checks += 1
        if action['tool'] == 'inspect' and 'position' in response:
            positions.append(response['position'])
        if action['tool'] == 'camera':
            command = action['args']
            if command['action'] == 'freecam':
                free_camera = command['on']
                require(response['freeCam'] is free_camera, 'Free camera switch failed')
                camera_target = None
            elif command['action'] == 'drive':
                require(free_camera and response['queued'] is False, 'No synchronous camera drive')
                camera_target = command
            elif command['action'] == 'get':
                require(response['freeCam'] is free_camera, 'Unexpected camera state')
                if free_camera:
                    require(response['freeCamOwned'] and response['camAngles'] == 'freeCameraState',
                            'Unexpected camera owner or angle source')
                if camera_target:
                    for axis in ('x', 'y', 'z', 'pitch', 'yaw'):
                        actual = response['cam' + axis.capitalize()]
                        delta = actual - camera_target[axis]
                        if axis in ('pitch', 'yaw'):
                            delta = math.remainder(delta, math.tau)
                        require(abs(delta) < 0.001, f'Camera {axis} did not settle')
        if action['name'].startswith('Result ') and response['inventory']['quantity']['items'] == 1:
            received.append(action['name'].split()[1])

    require(not free_camera, 'Free camera left active')
    strikes = len(re.findall(r'TIC strike \d+', log))
    if script['name'].endswith('se-save'):
        require('TIC loaded: hits=1, brewStep=1' in log, 'Work not restored')
        require(len(positions) >= 2 and math.dist(positions[-2], positions[-1]) > 5,
                'No movement after leaving the workshop')
    require(len(received) == log.count('TIC crafted '), 'Inventory and craft log disagree')
    if {'1397E', '12EB7'}.intersection(received) or script['name'].endswith('se-guard'):
        zones = {int(z) for z in re.findall(r'TIC strike .*?zone=(\d+)', log)}
        require(zones == set(range(6)) and 'TIC quenched:' in log, 'Incomplete blade')
    if script['name'].endswith('se-guard'):
        require(not received and 'TIC exited: hits=0, brewStep=0' in log, 'Practice did not reset the blade')
    if received:
        for item in set(received).intersection({'3EADD', '3EADE', '3EAF2', '3EAF4'}):
            route = 8 if item in ('3EADD', '3EADE') else 9
            path = [*range(8), route, 10]
            actual = [(int(a), int(b)) for a, b in re.findall(r'TIC alchemy (\d+) -> (\d+)', log)]
            require(actual == list(zip(path, path[1:])), 'Wrong brewing route')
    require(checks > 0, 'No assertions')
    return {'run': directory.name, 'case': script['name'], 'steps': len(script['steps']),
            'assertions': checks, 'strikes': strikes, 'received': received, 'vrPlacements': len(heights)}


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('scenario', type=Path)
    parser.add_argument('report', type=Path, help='JSON stdout of the managed runner')
    args = parser.parse_args()
    print(json.dumps(verify(args.scenario, args.report)))
