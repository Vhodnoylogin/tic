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


def same_pose(a, b):
    # Inputs use metres and the readback is float32. A tolerance
    # of 0.1 mm covers rounding without accepting the adjacent stroke.
    return len(a) == len(b) == 12 and all(abs(x-y) <= 1e-4 for x, y in zip(a, b))


def check_tracked_pair(published, observed):
    """Compare the requested driver pose with DevBench's in-game OpenVR read."""
    require(observed['device'] == 'vrTrackedSet' and observed['action'] == 'observe',
            'Missing OpenVR tracking observation')
    frame = observed['frame']
    require(frame['originCode'] == published['originCode'], 'Changed tracking origin')
    devices = ('hmd', 'left', 'right')
    # OpenVR reserves index 0 for the HMD. Running_OK is 200. A valid
    # transform can still belong to a controller that has lost tracking.
    indices = [frame[name]['index'] for name in devices]
    require(indices[0] == 0 and all(type(i) is int and 0 <= i < 64 for i in indices)
            and len(set(indices)) == 3, 'Unexpected OpenVR device indices')
    for name in devices:
        expected, actual = published[name], frame[name]
        require(actual.get('trackingResult') == 200
                and all(actual[key] is True for key in ('valid', 'available', 'connected')),
                f'{name} was not tracked')
        if name != 'hmd':
            for button in ('pressed', 'touched', 'axes'):
                require(expected['controller'][button] == actual['controller'][button],
                        f'Unexpected {name} {button}')
    # Check buttons independently of position. Report both translations
    # when the first pose read does not match, including during a lift.
    for name in devices:
        a, b = published[name]['matrix'], frame[name]['matrix']
        require(same_pose(a, b),
                f'Unexpected {name} transform, expected XYZ {a[3::4]}, observed {b[3::4]}')


def checked_tracking(summary, mismatches):
    """Keep the independent results visible on failure without accepting a missed pose."""
    matched = summary['trackedPairs'] - len(summary['delayedReleases']) - len(mismatches)
    summary = dict(summary, immediatePairs=matched)
    if mismatches:
        raise ValueError(json.dumps({'status': 'failed', 'trackingErrors': mismatches, 'observations': summary}))
    return summary


def check_neutral_release(neutral, grip, first, settled):
    """Check both button-up immediately and a settled pose before the next action."""
    hands = ('left', 'right')
    for role in hands:
        control = neutral[role]['controller']
        require(control['pressed'] == control['touched'] == 0 and
                all(x == y == 0 for x, y in control['axes']) and
                grip[role]['controller']['pressed'] == 4, 'Expected a two-grip release')
    check_tracked_pair(neutral, settled)
    # The OpenVR controller state may already be neutral while both poses
    # still show the immediately preceding grip. Reject mixtures and account
    # for this separately from immediate matches. No retries for tool input.
    delayed = any(not same_pose(first['frame'][role]['matrix'], neutral[role]['matrix'])
                  for role in hands)
    expected = dict(neutral)
    if delayed:
        for role in hands:
            expected[role] = dict(neutral[role], matrix=grip[role]['matrix'])
    check_tracked_pair(expected, first)
    return delayed


def release_sample(steps, answers, index):
    """Allow one pose transition only at the existing two-read grip boundary."""
    label = steps[index-1]['name'].removeprefix('Hold neutral ')
    group = steps[index-4:index+2]
    require([s['name'] for s in group] == [p + label for p in
            ('Grip ', 'Observe grip ', 'Lease expired ', 'Hold neutral ',
             'Observe released ', 'Wait for placement ')], 'Missing grip sequence')
    grip, before, status, neutral, first, settled = group
    require(grip['tool'] == neutral['tool'] == 'driver' and
            grip['args']['action'] == neutral['args']['action'] == 'publish' and
            before['tool'] == first['tool'] == settled['tool'] == 'input' and
            before['args'] == first['args'] == settled['args'] == {'device': 'vrTrackedSet', 'action': 'observe'} and
            status['tool'] == 'driver' and status['args']['action'] == 'status' and
            answers[index-2, 'driver']['controlsNeutral'] is True,
            'Expected adjacent grip and release observations')
    return check_neutral_release(neutral['args']['frame'], grip['args']['frame'],
                                 answers[index, 'input'], answers[index+1, 'input'])


def skyrim_game_hand(steps, answers):
    """Keep the native controller preference separate from TIC's physical tool hand."""
    readings = []
    for i, step in enumerate(steps):
        if step['tool'] != 'papyrus' or step['args'].get('function') != 'GetINIBool':
            continue
        require(step['args']['script'] == 'Utility' and step['args']['args'] == ['bLeftHandedMode:VRInput'],
                'Wrong Skyrim controller setting')
        response = answers[i, 'papyrus']
        require(response['called'] is True and type(response['returned']) is bool,
                'Missing Skyrim controller setting')
        readings.append((i, response['returned']))
    if not readings:
        return None
    require(readings == [(2, readings[0][1]), (len(steps)-1, readings[0][1])],
            'Skyrim controller mode missing or changed during play')
    return 'left' if readings[0][1] else 'right'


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


# Independent of the generated scenario. Group each formula by operation and
# tier so the same form determines its required ingredients, route and title.
RECIPES = (
    ('health', 0x77E1C, 0x4B0BA, {0}, ('3EADD', '3EADE', '3EAF2', '3EAF4')),
    ('magicka', 0x77E1D, 0x3AD61, {0x3133C, 0xC5348}, ('3EAE0', '3EAE1', '3EAF7', '3EAFA')),
    ('stamina', 0x4DA73, 0x6BC0A, {0x34C5D}, ('3EAE5', '39BE8', '3EAFD', '3EB00')),
)
BLADES = {'Iron dagger': ('1397E', 1), 'Iron sword': ('12EB7', 2)}
BOTTLES = {form: (index, 'Fortify' if slot >= 2 else 'Restore', 'II' if slot % 2 else 'I')
           for index, (_, _, _, _, forms) in enumerate(RECIPES) for slot, form in enumerate(forms)}


def check_materials(log, supplied, depleted, received):
    products = {name: form for name, (form, _) in BLADES.items()}
    for form, (index, method, grade) in BOTTLES.items():
        products[f'{method} {RECIPES[index][0]} {grade}'] = form
    charges = re.findall(r'TIC crafted (.+?) using ([0-9A-F]+) x(\d+) and ([0-9A-F]+)'
                         r'(?: liquid=([0-9A-F]{8}))?\s*$', log, re.MULTILINE)
    require(log.count('TIC crafted ') == len(charges)
            and [products.get(name) for name, *_ in charges] == received, 'Inventory and craft log disagree')
    if not charges:
        require(not depleted, 'Materials consumed without a craft')
        return
    charged = Counter()
    for name, first, count, second, liquid in charges:
        base = int(liquid or '0', 16)
        if name in BLADES:
            material, units, component, permitted = 0x5ACE4, BLADES[name][1], 0x800E4, {0}
        else:
            index, _, _ = BOTTLES[products[name]]
            _, material, component, permitted, _ = RECIPES[index]
            units = 1
        require((int(first, 16), int(count), int(second, 16)) == (material, units, component),
                'Wrong crafting materials')
        require(base in permitted, 'Wrong base liquid')
        if base:
            charged[base] += 1
        charged[material] += units
        charged[component] += 1
    require(dict(charged) == supplied and depleted == set(supplied),
            'Fixture quantities, logged costs and inventory observations disagree')


def check_brewing(log, case, received):
    """Match actions in order, including a fresh batch started after an exchange."""
    observed = re.findall(r'TIC (selected formula=\d+|alchemy \d+ -> \d+|crafted (?:Restore|Fortify)\b'
                          r'|loaded: hits=\d+, brewStep=\d+, formula=\d+)', log)
    expected = []
    for item in received:
        if item not in BOTTLES:
            continue
        index, method, _ = BOTTLES[item]
        expected.extend(f'selected formula={i}' for i in range(1, index + 1))
        path = [*range(8), 8 if method == 'Restore' else 9, 10]
        expected.extend(f'alchemy {a} -> {b}' for a, b in zip(path, path[1:]))
        expected.append('crafted ' + method)
    if case == 'vr':
        expected.append('alchemy 0 -> 1')
    if case in ('se-save', 'se-formula-save', 'se-workshop-save'):
        formula = 0 if case == 'se-save' else 2
        if formula:
            expected.extend(('selected formula=1', 'selected formula=2'))
        expected.extend(('alchemy 0 -> 1', f'loaded: hits=1, brewStep=1, formula={formula}'))
    require(observed == expected, 'Unexpected recipe, brewing route, exchange or restored batch')


def check_forging(log, case, received):
    """Keep the quenched blade separate from any later save-game exercise."""
    hits = []
    completed = []
    events = re.finditer(r'TIC (?:strike (\d+) y=-?[\d.]+ zone=(\d+)|quenched: fit=([\d.]+))', log)
    for event in events:
        if event[1] is not None:
            require(int(event[1]) == len(hits) + 1, 'Missed or duplicated strike in work history')
            hits.append(int(event[2]))
        else:
            require(set(hits) == set(range(6)), 'Missing zones before quenching')
            completed.append((len(hits), float(event[3])))
            hits = []
    practice = case in ('se-guard', 'se-workshop-save')
    blade = [form for form in received if form in ('1397E', '12EB7')]
    require(len(completed) == len(blade) + int(practice), 'Quench and crafted blades disagree')
    for (count, fit), form in zip(completed, blade or ['1397E']):
        require((55 if form == '12EB7' else 35) <= fit <= 100, 'Quenched below the fit threshold')
        if case in ('vr-gaps', 'vr-workshop-magicka', 'vr-left-magicka'):
            require(count == 16, 'Missing or duplicated VR repair contacts')
        elif case in ('vr-left', 'vr-left-stamina'):
            require(count == 12, 'Missing or duplicated left-handed contacts')
    pending = int(case in ('vr', 'se-save', 'se-formula-save', 'se-workshop-save'))
    total = sum(n for n, _ in completed) + len(hits)
    require(len(hits) == pending and log.count('TIC strike ') == total
            and log.count('TIC quenched:') == len(completed), 'Unexpected unfinished work or incomplete log')
    return total, [fit for _, fit in completed]


def sword_passes(log, steps):
    """Compare the two SE sword passes to the actual contacts before quenching."""
    names = [s['name'] for s in steps if s['tool'] == 'input' and s['args'].get('key') == 'mouseLeft'
             and s['args']['action'] == 'tap']
    faces = [m[1] for name in names if (m := re.fullmatch(r'(?:First pass|Blow) ([AB]) \d+', name))]
    strikes = re.findall(r'TIC strike \d+ y=(-?[\d.]+) zone=(\d+) force=([\d.]+) heat=([\d.]+) steady=(true|false)',
                         log.split('TIC quenched:')[0])
    require(len(strikes) == len(faces) and set(faces) == {'A', 'B'}, 'Missing desktop sword contacts')
    groups = {'A': [], 'B': []}
    for face, (position, zone, force, heat, _) in zip(faces, strikes):
        require(float(force) == .55 and .45 <= float(heat) <= .95, 'Unworked desktop sword contact')
        y, index = float(position), int(zone) - (3 if face == 'B' else 0)
        # The runtime prints Y to two decimals. A hit on a boundary can round either way.
        require(0 <= index <= 2 and -18.01 + index * 12 <= y <= -5.99 + index * 12,
                'Wrong desktop sword face or zone')
        groups[face].append(index)
    counts = {}
    for face, zones in groups.items():
        require(zones == sorted(zones, reverse=face == 'B'), 'Unexpected sword slide direction')
        counts[face] = [zones.count(zone) for zone in range(3)]
        require(min(counts[face]) >= 2, 'Insufficient contacts on a sword zone')
    return counts


def vr_contacts(log, steps):
    """Match actual strike coordinates and faces with the intended stroke order."""
    expected = []
    for action in steps:
        if action['tool'] != 'driver' or action['args']['action'] != 'publish':
            continue
        name = action['name']
        target = re.fullmatch(r'(?:Strike ([AB])|Repair Strike) (-?\d+)', name)
        if target:
            # The separate repair pass follows the second face.
            expected.append((target[1] or 'B', int(target[2])))
        elif name == 'Strike centre':
            expected.append(('B', 0))
    contacts = re.findall(r'TIC strike \d+ y=(-?[\d.]+) zone=(\d+) force=([\d.]+) heat=([\d.]+)', log)
    require(len(contacts) == len(expected) == log.count('TIC strike '), 'Incomplete strike trajectory')
    errors = []
    for i, ((face, y), (actual, zone, force, heat)) in enumerate(zip(expected, contacts), 1):
        expected_zone = (3 if face == 'B' else 0) + (0 if y < -6 else 1 if y < 6 else 2)
        error = abs(float(actual) - y)
        require(int(zone) == expected_zone and error < .5, f'Wrong face or location at VR strike {i}')
        require(0 < float(force) <= 1 and .45 <= float(heat) <= .95, f'Unworked VR strike {i}')
        errors.append(error)
    return round(max(errors), 2) if errors else None


def bottle_quality(log, received):
    quality = [float(x) for x in re.findall(r'TIC alchemy [89] -> 10 quality=([\d.]+)', log)]
    grades = [BOTTLES[item][2] for item in received if item in BOTTLES]
    require(len(quality) == len(grades), 'Incomplete bottle quality evidence')
    for score, grade in zip(quality, grades):
        # Logs round to one decimal. A displayed 80.0 can straddle the boundary.
        require(0 <= score <= 100 and (score >= 80 if grade == 'II' else score <= 80),
                'Observed brewing quality conflicts with the delivered tier')
    return quality


def check_placements(log, vr):
    """Pair a visible station with its own entry, after the grip release has settled."""
    rows, inside, placed = [], False, False
    for line in log.splitlines():
        if 'TIC entered ' in line:
            require(not inside, 'Overlapping station entries')
            inside, placed = True, False
        elif 'TIC placed ' in line:
            require(vr and inside and not placed, 'Unexpected VR placement')
            match = re.search(r'TIC placed sneak=(true|false) playerZ=(-?\d+\.\d+) '
                              r'headZ=(-?\d+\.\d+) stationZ=(-?\d+\.\d+)\s*$', line)
            require(match and match[1] == 'false', 'Missing standing VR placement')
            player, head, table = map(float, match.groups()[1:])
            require(abs(head - table - 53) < .05, 'Unexpected drop for the default VR fixture')
            rows.append((player, head - player, table))
            placed = True
        elif 'TIC exited:' in line:
            require(inside and placed == vr, 'Unpaired exit or missing VR placement. Enable Trace')
            inside = False
    require(not inside, 'A station remained open')
    # Different calibrations may give different standing heights. Keep the
    # spread within this run, without prescribing a world-space eye height.
    spread = {axis: round(max(values) - min(values), 2)
              for axis, values in zip(('playerZ', 'eyeHeight', 'stationZ'), zip(*rows))}
    return len(rows), spread


def check_gestures(log, expected):
    """Separate Vive grip side effects from the later, settled placement."""
    pattern = re.compile(r'TIC (grips=[012]|grip held) sneak=(true|false) playerZ=(-?\d+\.\d+) '
                         r'headZ=(-?\d+\.\d+) eyeHeight=(-?\d+\.\d+)\s*$')
    pending = False
    holds, releases, heights, eyes = [], [], [], []
    last = None
    for line in log.splitlines():
        if 'TIC entered ' in line or 'TIC exited:' in line:
            require(not pending, 'Station switched before releasing both grips')
        match = pattern.search(line)
        if not match:
            continue
        event, sneaking = match[1], match[2] == 'true'
        player, head, eye = map(float, match.groups()[2:])
        require(abs(head-player-eye) < .025, 'Inconsistent VR grip heights')
        heights.append(player)
        eyes.append(eye)
        if event == 'grip held':
            require(not pending and last == 'grips=2', 'Unpaired two-hand gesture')
            pending = True
            holds.append(sneaking)
        else:
            last = event
            if event == 'grips=0' and pending:
                pending = False
                releases.append(sneaking)
    require(not pending and len(holds) == expected == len(releases), 'Incomplete VR grip lifecycle')
    return {'gestures': expected, 'sneakingOnHold': sum(holds), 'sneakingOnRelease': sum(releases),
            'sampledPlayerZSpread': round(max(heights)-min(heights), 2) if heights else None,
            'sampledEyeHeightSpread': round(max(eyes)-min(eyes), 2) if eyes else None}


def check_fingers(log, vr, left_handed=False):
    """Check requested poses and releases. Only an actual frame can establish appearance."""
    build = re.search(r'TIC VRIK tool grip available build=(\d+)', log)
    if not build:
        require('TIC fingers hand=' not in log, 'Finger overrides without an adapter')
        return None
    require(vr and int(build[1]) >= 80700, 'Unexpected VRIK API')
    tool = 'L' if left_handed else 'R'
    hands = {'L': 0, 'R': 0}
    station = None
    stations = {'forge': set(), 'alchemy': set()}
    for line in log.splitlines():
        if 'TIC entered ' in line:
            require(station is None, 'Nested stations')
            station = 'forge' if 'TIC entered forge' in line else 'alchemy'
        if 'TIC exited:' in line:
            require(not any(hands.values()), 'Finger override persisted past exit')
            station = None
        change = re.search(r'TIC fingers hand=([LR]) pose=(\d+)', line)
        if change:
            hand, pose = change[1], int(change[2])
            require(station is not None and hands[hand] != pose, 'Invalid or repeated hand override')
            if station == 'alchemy':
                require(hand == tool and pose in (0, 1, 3), 'Wrong brewing hand')
            else:
                require(pose in (0, 1 if hand == tool else 2), 'Wrong forging hand')
            hands[hand] = pose
            stations[station].add((hand, pose))
    poses = stations['forge'] | stations['alchemy']
    require(station is None and not any(hands.values()) and poses, 'Missing hand restoration')
    return {'build': int(build[1]), 'poses': sorted(poses),
            'posesByStation': {kind: sorted(values) for kind, values in stations.items()}}


def first_turn(text):
    match = re.search(r'Circle inside liquid \| (\d+(?:\.\d+)?)/2 turns', text)
    require(match and .8 <= float(match[1]) <= 1.1, 'Unexpected winding after one VR revolution')
    return float(match[1])


def confirmation_progress(name, text):
    """The HUD must show a cancellable hold, never a completed exchange."""
    action = 'Discard' if name == 'Preview practice' else 'Take'
    match = re.fullmatch(action + r' ([1-9]0)% \| Release to cancel', text.splitlines()[-1])
    require(match, f'Invalid confirmation at {name}')
    return int(match[1])


def check_pose_coverage(fingers, left_handed, received):
    if fingers is None:
        return
    tool, tongs = ('L', 'R') if left_handed else ('R', 'L')
    poses = fingers['posesByStation']
    if any(item in BOTTLES for item in received):
        require({(tool, 1), (tool, 3), (tool, 0)} <= set(poses['alchemy']), 'Incomplete vessel and handle poses')
    if any(item in ('1397E', '12EB7') for item in received):
        require({(tool, 1), (tongs, 2), (tool, 0), (tongs, 0)} <= set(poses['forge']), 'Missing hammer or tongs')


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
    original = read(directory / 'original-saves-before.json')
    final = read(directory / 'original-saves-final.json')
    require(result['saveCustody']['status'] == 'unchanged' and original['runId'] == directory.name
            and original['snapshot'] == final['snapshot'] and final['runId'] == directory.name,
            'The original saves changed or their comparison is missing')
    answers = observations(directory / 'steps.jsonl')
    log = (directory / 'evidence/TIC.log').read_text(encoding='utf-8')
    edition = state['gameEdition']
    require(edition in ('se', 'vr') and script['name'].startswith('TIC workshop ' + edition), 'Wrong edition')
    vr = edition == 'vr'
    require(('TIC ready: VR=' + str(vr).lower()) in log and 'TIC entered' in log and 'TIC exited' in log,
            'Missing station lifecycle')
    require('[error]' not in log and '[critical]' not in log, 'Check TIC.log for errors')
    placements, spread = check_placements(log, vr)
    left_handed = script['name'].split()[-1] in ('vr-left', 'vr-left-magicka', 'vr-left-stamina')
    if vr:
        require(re.search(r'TIC ready: VR=true .*?leftHand=' + str(left_handed).lower() + r'\b', log),
                'The configured tool hand does not match this scenario')
    fingers = check_fingers(log, vr, left_handed)
    gesture_count = sum(step['name'].startswith('Grip ') for step in script['steps'])
    grips = check_gestures(log, gesture_count) if vr else None

    previews = {}
    checks = tracked_pairs = 0
    delayed_releases, tracking_errors = [], []
    held_left_frame = winding = None
    positions, received = [], []
    supplied, depleted, practice = {}, set(), {}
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
        if action['tool'] == 'gfx' and action['name'] == 'First full circle':
            winding = first_turn(response['value'])
        if action['tool'] == 'gfx' and action['name'].startswith('Preview '):
            previews[action['name']] = confirmation_progress(action['name'], response['value'])
        if action['tool'] == 'input':
            check_buttons(action['args'], response, directory.name, held)
            if vr and i and action['args'].get('device') == 'vrTrackedSet':
                prior = script['steps'][i-1]
                if prior['tool'] == 'driver' and prior['args']['action'] == 'publish':
                    if prior['name'].startswith('Hold neutral '):
                        if release_sample(script['steps'], answers, i):
                            delayed_releases.append(i)
                    else:
                        try:
                            check_tracked_pair(prior['args']['frame'], response)
                        except ValueError as error:
                            tracking_errors.append({'step': i, 'name': action['name'], 'error': str(error)})
                    tracked_pairs += 1
                    if prior['name'] == 'Keep only left trigger':
                        held_left_frame = prior['args']['frame']
                elif action['name'] == 'Recheck held left trigger':
                    require(held_left_frame is not None, 'No initial left trigger sample')
                    check_tracked_pair(held_left_frame, response)
                    held_left_frame = None
        if action['tool'] == 'driver' and action['args']['action'] == 'release':
            require(response['released'] and response['controlsNeutral'], 'Virtual controls still held')
        if action['tool'] == 'inspect' and 'position' in response:
            positions.append(response['position'])
        if action['tool'] == 'papyrus' and action['args'].get('function', '').startswith('GetAngle'):
            initial_angles[action['args']['function'][-1]] = math.radians(response['returned'])
        if action['tool'] == 'scenario':
            if len(action['args']['steps']) == 1:
                check_wait(action, response)
            else:
                require(not vr, 'Unexpected camera command in VR')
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
        if action['tool'] == 'platform' and action['name'].startswith(('Supply ', 'Initial ', 'Used ', 'Result ', 'Retained ', 'Refused ', 'Practice ')):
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
                elif label in ('Retained', 'Refused', 'Practice'):
                    require(quantity == supplied.get(int(form, 16), 0), 'Unexpected inventory change without a sale')
                    if label == 'Practice':
                        practice[int(form, 16)] = quantity
                elif label == 'Used' and quantity == 0:
                    depleted.add(int(form, 16))
                elif label == 'Result' and quantity == 1:
                    received.append(form)

    require(not held, 'Keys held at the end of the scenario')
    require(held_left_frame is None, 'Missing second left trigger sample')
    if script['name'].endswith(('se-cycle', 'se-brew', 'se-stamina', 'se-magicka')):
        require(view_origin and verified_aims and len(initial_angles) == 3, 'Missing first-person aiming evidence')
    case = script['name'].split()[-1]
    check_brewing(log, case, received)
    if case in ('se-save', 'se-formula-save', 'se-workshop-save'):
        require(len(positions) >= 2 and math.dist(positions[-2], positions[-1]) > 5,
                'No movement after leaving the workshop')
    practice_case = case in ('se-guard', 'se-workshop-save')
    if practice_case:
        require(practice == {0x5ACE4: 1, 0x800E4: 1, 0x1397E: 0, 0x12EB7: 0}
                and not {'1397E', '12EB7'}.intersection(received)
                and 'TIC exited: hits=0, brewStep=0' in log, 'Practice did not reset without charging')
        # These inputs have already been measured after practice and must
        # remain outside the subsequent independent potion receipt.
        supplied = {form: count for form, count in supplied.items() if form not in practice}
    check_materials(log, supplied, depleted, received)
    if vr:
        count = sum(step['name'].startswith('Read enter ') for step in script['steps'])
        require(placements == count and tracked_pairs > 0, 'Incomplete VR station or tracking evidence')
        check_pose_coverage(fingers, left_handed, received)
    strikes, fits = check_forging(log, case, received)
    deviation = vr_contacts(log, script['steps']) if vr else None
    quality = bottle_quality(log, received)
    require(checks > 0, 'No assertions')
    summary = {
        'run': directory.name, 'case': script['name'], 'steps': len(script['steps']), 'assertions': checks,
        'strikes': strikes, 'received': received, 'vrPlacements': placements, 'vrHeightSpread': spread,
        'grips': grips, 'maxStrokeErrorY': deviation, 'trackedPairs': tracked_pairs,
        'delayedReleases': delayed_releases, 'vrik': fingers,
        'skyrimGameHand': skyrim_game_hand(script['steps'], answers) if vr else None,
        'firstTurn': winding, 'previews': previews,
        'swordZones': sword_passes(log, script['steps']) if case == 'se-cycle' else None,
        'quenchFit': fits, 'bottleQuality': quality, 'verifiedAims': verified_aims,
        'maxActorDrift': max_drift if reference_position else None,
        'sampledAttackStates': sorted(attack_states),
    }
    return checked_tracking(summary, tracking_errors)


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('scenario', type=Path)
    parser.add_argument('report', type=Path, help='JSON stdout of the managed runner')
    args = parser.parse_args()
    try:
        print(json.dumps(verify(args.scenario, args.report)))
    except ValueError as error:
        raise SystemExit(str(error)) from None
