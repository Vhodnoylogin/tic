"""Recheck a local TIC playback against the saved scenario, observations and log."""
from argparse import ArgumentParser
from collections import Counter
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


def observations(path):
    """Keep the last answer for each tool at each scenario step, including polls."""
    rows = {}
    with path.open(encoding='utf-8') as lines:
        for line in lines:
            row = json.loads(line)
            step = row.get('scenarioStep')
            if not step or step['section'] != 'steps' or row['kind'] not in ('tool', 'driver'):
                continue
            tool = 'driver' if row['kind'] == 'driver' else row['tool']
            rows[step['index'], tool] = row['result']
    return rows


def check_wait(action, response):
    operation, = action['args']['steps']
    duration = operation['wait']
    require(action['args']['action'] == 'run' and set(operation) == {'wait'}
            and type(duration) is int and 0 < duration <= 6000, 'Unexpected passive wait')
    require(response['ok'] and not response['aborted'] and response['stepsRun'] == 1
            and len(response['results']) == 1, 'Incomplete wait')
    receipt = response['results'][0]
    require(receipt['kind'] == 'wait' and receipt['ok'] and receipt['ms'] == duration
            and receipt['elapsedMs'] >= duration, 'Incorrect wait receipt')


def intended_angles(action, response):
    turns = action['args']['steps']
    require([part['tool'] for part in turns] == ['console', 'console'], 'Unexpected aiming operation')
    angles = []
    require(len(response['results']) == 2 and not response['aborted'], 'Incomplete aiming request')
    for axis, part, receipt in zip(('z', 'x'), turns, response['results']):
        args = part['args']
        match = re.fullmatch(r'player\.setangle ' + axis + r' (-?\d+\.\d+)', args['command'])
        require(args['action'] == 'exec' and match, 'Expected yaw and pitch only')
        require(receipt['ok'] and receipt['tool'] == 'console' and receipt['result']['queued']
                and receipt['result']['command'] == args['command'], 'Angle command was not queued')
        angles.append(math.radians(float(match[1])))
    return angles[1], 0.0, angles[0]


def check_buttons(args, response, owner, held):
    """Verify acceptance and release, independently of the game-side effect."""
    action = args['action']
    if action not in ('tap', 'down', 'up'):
        return
    key = args['key']
    scan = {'mouseLeft': 256, 'mouseRight': 257}.get(key, key)
    require(response['action'] == action and response['scancode'] == scan, 'Wrong input event')
    if action == 'tap':
        require(response['durationMs'] == args['durationMs'], 'Tap duration changed')
    for event in (('down', 'up') if action == 'tap' else (action,)):
        point = response[event] if action == 'tap' else response
        require(point['accepted'] and not point['pending'] and point['owner'] == owner
                and point['scancode'] == scan, 'Unowned or incomplete key event')
        if event == 'down':
            require(scan not in held and point['released'] is False, 'Repeated key down')
            held[scan] = point
        else:
            start = held.pop(scan)
            require(point['released'] and start['generation'] == point['generation']
                    and start['frame'] < point['frame'], 'Missing matching key release')


def check_materials(log, supplied, depleted, received):
    products = {'Iron dagger': '1397E', 'Iron sword': '12EB7',
                'Restore health I': '3EADD', 'Restore health II': '3EADE',
                'Fortify health I': '3EAF2', 'Fortify health II': '3EAF4'}
    charges = re.findall(r'TIC crafted (.+?) using ([0-9A-F]+) x(\d+) and ([0-9A-F]+)', log)
    require(log.count('TIC crafted ') == len(charges)
            and [products.get(name) for name, *_ in charges] == received, 'Inventory and craft log disagree')
    if not charges:
        require(not depleted, 'Materials consumed without a craft')
        return
    charged = Counter()
    for _, first, count, second in charges:
        charged[int(first, 16)] += int(count)
        charged[int(second, 16)] += 1
    require(dict(charged) == supplied and depleted == set(supplied),
            'Fixture quantities, logged costs and inventory observations disagree')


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
    answers = observations(directory / 'steps.jsonl')
    log = (directory / 'evidence/TIC.log').read_text(encoding='utf-8')
    edition = state['gameEdition']
    require(edition in ('se', 'vr') and script['name'].startswith('TIC workshop ' + edition), 'Wrong edition')
    vr = edition == 'vr'
    require(('TIC ready: VR=' + str(vr).lower()) in log and 'TIC entered' in log and 'TIC exited' in log,
            'Missing station lifecycle')
    require('[error]' not in log and '[critical]' not in log, 'Check TIC.log for errors')
    require(log.count('TIC entered ') == log.count('TIC exited:'), 'A station remained open')
    heights = [float(eye) - float(table) for eye, table in
               re.findall(r'TIC placed .*?headZ=(-?[\d.]+) stationZ=(-?[\d.]+)', log)]
    if vr or heights:
        require(vr and len(heights) == log.count('TIC entered '), 'Missing VR placement. Enable Trace for replay')
        require(all(abs(h - 53) < 0.05 for h in heights), 'Unexpected height for the default VR fixture')

    checks = 0
    positions, received = [], []
    supplied, depleted = {}, set()
    view_origin = None
    requested_angles, reference_position, verified_aims = None, None, 0
    held, initial_angles = {}, {}
    attack_states = set()
    max_drift = 0.0
    for i, action in enumerate(script['steps']):
        response = read(directory / f'step-{i:03d}.json')
        require(answers[i, action['tool']] == response, f'Step {i} does not match the action log')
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
        if action['tool'] == 'input':
            check_buttons(action['args'], response, directory.name, held)
        if action['tool'] == 'driver' and action['args']['action'] == 'release':
            require(response['released'] and response['controlsNeutral'], 'Virtual controls still held')
        if action['tool'] == 'inspect' and 'position' in response:
            positions.append(response['position'])
        if action['tool'] == 'papyrus' and action['args'].get('function', '').startswith('GetAngle'):
            initial_angles[action['args']['function'][-1]] = math.radians(response['returned'])
        if action['tool'] == 'scenario':
            require(not vr, 'Expected desktop playback')
            if len(action['args']['steps']) == 1:
                check_wait(action, response)
            else:
                requested_angles = intended_angles(action, response)
        if action['tool'] == 'inspect' and action['args'].get('formId') == '0x00000014':
            actor, = response['refs']
            require(int(actor['formId'], 16) == 0x14 and actor['formType'] == 'ACHR'
                    and int(actor['cell']['formId'], 16) == 0x32AE7 and actor['actor']['alive']
                    and actor['actor']['loaded3D'], 'Expected the active player in QASmoke')
            if reference_position is None:
                reference_position = actor['position']
                for index, axis in enumerate('XYZ'):
                    error = math.remainder(actor['rotation'][index] - initial_angles[axis], math.tau)
                    require(abs(error) < 0.015, 'Inconsistent initial player angles')
            drift = math.dist(reference_position, actor['position'])
            require(drift < 2, 'Actor left the brewing position')
            max_drift = max(max_drift, drift)
            attack_states.add(actor['actor']['attackState'])
            if requested_angles is not None:
                for axis in (0, 2):
                    error = math.remainder(actor['rotation'][axis] - requested_angles[axis], math.tau)
                    require(abs(error) < 0.015, f"Incorrect actor rotation at {action['name']}")
                verified_aims += 1
        if action['tool'] == 'camera':
            require(action['args']['action'] == 'get' and response['freeCam'] is False
                    and response['pov'] == 'first', 'Expected a first-person camera observation')
            eye = [response['cam' + axis] for axis in 'XYZ']
            if view_origin is None:
                view_origin = eye
            require(math.dist(view_origin, eye) < 2, 'Camera left the brewing position')
        if action['tool'] == 'platform' and action['name'].startswith(('Supply ', 'Initial ', 'Used ', 'Result ')):
            request = action['args']['request']
            item = request['item']
            label, form = action['name'].split()
            require(request['owner'] == 'player' and item == {'plugin': 'Skyrim.esm', 'localId': form},
                    'Mismatched item observation')
            quantity = response['inventory']['quantity']['items']
            if label == 'Supply':
                require(request['action'] == 'set_fixture_inventory_quantity', 'Expected a fixture supply')
                supplied[int(form, 16)] = quantity
            else:
                require(action['args']['operation'] == 'world.read', 'Expected inventory readback')
                if label == 'Initial':
                    require(quantity == 0, 'Product already present before craft')
                elif label == 'Used' and quantity == 0:
                    depleted.add(int(form, 16))
                elif label == 'Result' and quantity == 1:
                    received.append(form)

    require(not held, 'Keys held at the end of the scenario')
    if script['name'].endswith(('se-cycle', 'se-brew')):
        require(view_origin and verified_aims and len(initial_angles) == 3, 'Missing first-person aiming evidence')
    strikes = len(re.findall(r'TIC strike \d+', log))
    if script['name'].endswith('se-save'):
        require('TIC loaded: hits=1, brewStep=1' in log, 'Work not restored')
        require(len(positions) >= 2 and math.dist(positions[-2], positions[-1]) > 5,
                'No movement after leaving the workshop')
    check_materials(log, supplied, depleted, received)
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
            'assertions': checks, 'strikes': strikes, 'received': received, 'vrPlacements': len(heights),
            'verifiedAims': verified_aims, 'maxActorDrift': max_drift if reference_position else None,
            'sampledAttackStates': sorted(attack_states)}


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('scenario', type=Path)
    parser.add_argument('report', type=Path, help='JSON stdout of the managed runner')
    args = parser.parse_args()
    print(json.dumps(verify(args.scenario, args.report)))
