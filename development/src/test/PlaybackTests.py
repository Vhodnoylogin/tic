"""Offline regression cases for TIC's scenario generator and evidence checks."""
import json
import os
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import AutotestScenarios as scenarios
import ObserveFrames as frames
import CheckRun as replay


def observed(frame):
    copy = json.loads(json.dumps(frame))
    for i, role in enumerate(('hmd', 'left', 'right')):
        copy[role].update(index=i, available=True, connected=True, valid=True, trackingResult=200)
    return dict(frame=copy, device='vrTrackedSet', action='observe')


class PlaybackTests(unittest.TestCase):
    def test_observed_controller_pair(self):
        # A successful publish alone is insufficient. A stale, swapped or
        # untracked device must invalidate the measurement.
        pose = scenarios.pose('Select', scenarios.hand(True, 0, -20, 23, 0, scenarios.TRIGGER),
                              scenarios.hand(True, 46, -40, -5))
        expected = pose['args']['frame']
        response = observed(expected)
        actual = response['frame']
        actual['left']['matrix'][3] += 1e-7
        replay.check_tracked_pair(expected, response)
        for role, field, value in (('left', 'valid', False), ('right', 'index', 0),
                                   ('right', 'trackingResult', 201), ('hmd', 'trackingResult', 100),
                                   ('left', 'index', 64), ('hmd', 'index', 3),
                                   ('hmd', 'matrix', actual['left']['matrix']),
                                   ('left', 'controller', actual['right']['controller']),
                                   ('left', 'matrix', [float('nan')] * 12),
                                   ('right', 'matrix', actual['right']['matrix'][:-1])):
            changed = dict(actual, **{role: {**actual[role], field: value}})
            with self.subTest(role=role, field=field), self.assertRaises(ValueError):
                replay.check_tracked_pair(expected, dict(response, frame=changed))
        with self.assertRaises(ValueError):
            replay.check_tracked_pair(expected, dict(response, frame=dict(actual, originCode=0)))

    def test_left_knife_and_pestle_reject_previous_pose(self):
        # Recreate the two first-read misses from the 0.3.1 wine runs
        # without depending on run directories or fixed step indices.
        frames_by_name = {step['name']: step['args']['frame']
                          for step in scenarios.finish_potion(True, 'magicka', left_handed=True)
                          if step['tool'] == 'driver' and step['args']['action'] == 'publish'}
        for current, previous, axis in (('Knife 2-1', 'Knife 1-8', 3), ('Pestle 3-6', 'Pestle 3-5', 7)):
            with self.subTest(action=current):
                expected = frames_by_name[current]
                stale = frames_by_name[previous]
                self.assertGreater(abs(expected['left']['matrix'][axis] - stale['left']['matrix'][axis]), 0.03)
                with self.assertRaises(ValueError) as failure:
                    replay.check_tracked_pair(expected, observed(stale))
                detail = str(failure.exception)
                self.assertIn('Unexpected left transform', detail)
                self.assertIn(str(expected['left']['matrix'][3::4]), detail)
                self.assertIn(str(stale['left']['matrix'][3::4]), detail)
                replay.check_tracked_pair(expected, observed(expected))

    def test_tracking_error_keeps_evidence_and_fails_replay(self):
        summary = {'trackedPairs': 8, 'delayedReleases': [11], 'strikes': 3}
        self.assertEqual(replay.checked_tracking(summary, [])['immediatePairs'], 7)
        errors = [{'step': 16, 'name':'Observe Pestle 3-6', 'error':'Unexpected left transform'}]
        with self.assertRaises(ValueError) as failure:
            replay.checked_tracking(summary, errors)
        report = json.loads(str(failure.exception))
        self.assertEqual(report['status'], 'failed')
        self.assertEqual(report['trackingErrors'], errors)
        self.assertEqual(report['observations']['strikes'], 3)
        self.assertEqual(report['observations']['immediatePairs'], 6)

    def test_native_controller_setting_is_independent_and_stable(self):
        idle = scenarios.track('Read hands')
        for hand, mode in (('left', True), ('right', False)):
            sequence = [idle, idle, scenarios.game_hand(hand, 'before'), idle,
                        scenarios.game_hand(hand, 'after')]
            reply = {'called': True, 'returned': mode}
            reads = {(2, 'papyrus'):reply, (4, 'papyrus'):reply}
            self.assertEqual(replay.skyrim_game_hand(sequence, reads), hand)
            self.assertIs(sequence[2]['assert'][1]['equals'], mode)
            self.assertIsNone(replay.skyrim_game_hand(sequence[:2], {}))
            with self.assertRaises(ValueError):
                replay.skyrim_game_hand(sequence[:-1], reads)
            for change in ({'returned': not mode}, {'returned': int(mode)}, {'called': False}):
                reads[4, 'papyrus'] = dict(reply, **change)
                with self.assertRaises(ValueError):
                    replay.skyrim_game_hand(sequence, reads)

    def test_grip_release_requires_two_clean_button_reads_and_a_settled_pose(self):
        for forge in (False, True):
            steps = list(scenarios.gesture(forge, False))
            held, neutral = (steps[i]['args']['frame'] for i in (2, 5))
            first, settled = observed(neutral), observed(neutral)
            validate = replay.check_neutral_release
            self.assertFalse(validate(neutral, held, first, settled))
            for role in ('left', 'right'):
                first['frame'][role]['matrix'] = held[role]['matrix']
            self.assertTrue(validate(neutral, held, first, settled))
            reads = {(4, 'driver'): {'controlsNeutral': True}, (6, 'input'): first, (7, 'input'): settled}
            self.assertTrue(replay.release_sample(steps, reads, 6))
            with self.assertRaises(ValueError):
                replay.release_sample(steps[:7] + [steps[0]] + steps[7:], reads, 6)
            reads[4, 'driver']['controlsNeutral'] = False
            with self.assertRaises(ValueError):
                replay.release_sample(steps, reads, 6)
            for a, b in ((observed(held), settled), (first, first), (settled, first)):
                with self.assertRaises(ValueError):
                    validate(neutral, held, a, b)
            for field, value in (('matrix', neutral['left']['matrix']),
                                 ('matrix', [2] * 12), ('controller', held['left']['controller']),
                                 ('valid', False)):
                broken = json.loads(json.dumps(first))
                broken['frame']['left'][field] = value
                with self.subTest(field=field), self.assertRaises(ValueError):
                    validate(neutral, held, broken, settled)
            with self.assertRaises(ValueError):
                validate(held, neutral, first, settled)

    def test_read_receiver_before_waiting_for_driver(self):
        for still in (False, True):
            steps = list(scenarios.finish_potion(still, left_handed=True))
            names = [s['name'] for s in steps]
            start = names.index('Drain')
            self.assertEqual(names[start:start + 5], ['Drain', 'Observe Drain',
                             'Wait for funnel transfer', 'Check route', 'Release Drain'])
            wait = steps[start + 2]['args']['steps'][0]['wait']
            self.assertTrue(1000 < wait < 2000)
            self.assertEqual(steps[start + 3]['assert'][0]['contains'],
                             'Distilling' if still else 'Straining')
            self.assertEqual(steps[start + 4]['args']['action'], 'status')

    def test_hold_feedback_and_pose_coverage(self):
        display = 'Quenched\rIron sword\rTake 30% | Release to cancel'
        self.assertEqual(replay.confirmation_progress('Preview weapon', display), 30)
        discard = display.replace('Take', 'Discard')
        self.assertEqual(replay.confirmation_progress('Preview practice', discard), 30)
        for malformed in (discard, display.replace('30%', '100%'), display.replace('30%', '15%'),
                          display.replace('30%', '0%'), 'Take | Release to cancel'):
            with self.assertRaises(ValueError):
                replay.confirmation_progress('Preview bottle', malformed)
        complete = {'forge': [('L', 0), ('L', 1), ('R', 2), ('R', 0)],
                    'alchemy': [('L', 0), ('L', 1), ('L', 3)]}
        products = ['12EB7', '3EAFA']
        replay.check_pose_coverage(None, True, products)
        replay.check_pose_coverage(dict(posesByStation=complete), True, products)
        # An observed hammer grip must never substitute for a missing
        # knife, pestle or spoon grip in the second station.
        for station, poses in complete.items():
            for omit in poses:
                partial = dict(complete, **{station: [p for p in poses if p != omit]})
                with self.assertRaises(ValueError):
                    replay.check_pose_coverage(dict(posesByStation=partial), True, products)
        with self.assertRaises(ValueError):
            replay.check_pose_coverage(dict(posesByStation=complete), False, products)

    def test_clear_result_view(self):
        for left in (True, False):
            empty = list(scenarios.inspect_result(False, left))
            holding = list(scenarios.inspect_result(True, left))
            for steps in (empty, holding):
                frame = steps[0]['args']['frame']
                self.assertLess(frame['left']['matrix'][3], 0)
                self.assertGreater(frame['right']['matrix'][3], 0)
                for side in ('left', 'right'):
                    self.assertFalse(frame[side]['controller']['pressed'])
                self.assertEqual(steps[1]['args']['device'], 'vrTrackedSet')
                self.assertEqual(steps[2]['args']['steps'], [{'wait': 1700}])
            for side in ('left', 'right'):
                same = holding[0]['args']['frame'][side] == empty[0]['args']['frame'][side]
                self.assertEqual(same, side == ('left' if left else 'right'))

    def test_idle_at_the_coals(self):
        for sword, practice in ((False, False), (True, False), (False, True)):
            steps = list(scenarios.forge_desktop(practice=practice, sword=sword))
            waits = [s for s in steps if s['tool'] == 'scenario']
            self.assertEqual([s['name'] for s in waits],
                             ['Wait at the fire', 'Reheat before turning', 'Final heat'] +
                             (['Hold cancelled take'] if practice else []))
            for step in waits:
                pause, = step['args']['steps']
                self.assertEqual(set(pause), {'wait'})
                self.assertGreater(pause['wait'], 0)

    def test_cancel_result_before_payment(self):
        for left in (False, True):
            steps = list(scenarios.finish_weapon(True, gaps=True, left_handed=left))
            names = [s['name'] for s in steps]
            order = ['Check weapon hand', 'Cancel practice', 'Preview practice',
                     'Release Cancel practice', 'Preserved blade', 'Retained 5ACE4',
                     'Refused 12EB7', 'Take weapon', 'Preview weapon', 'Result 12EB7']
            indices = [names.index(name) for name in order]
            self.assertEqual(indices, sorted(indices))
            undo = steps[names.index('Cancel practice')]['args']
            self.assertLess(undo['holdSeconds'], 1)
            self.assertEqual(undo['frame']['right' if left else 'left']['controller']['pressed'],
                             scenarios.TRIGGER)
            for name, expected in [('Preview practice', 'Discard '), ('Preview weapon', 'Take ')]:
                self.assertEqual(steps[names.index(name)]['assert'][0]['contains'], expected)
            self.assertEqual(steps[names.index('Check weapon hand')]['assert'][0]['contains'],
                             'Left trigger to take' if left else 'Right trigger to take')

    def test_wait_receipt(self):
        step = scenarios.pause('Let the still run', 5600)
        part = dict(kind='wait', ok=True, ms=5600, elapsedMs=5612)
        response = dict(ok=True, aborted=False, stepsRun=1, results=[part])
        replay.check_wait(step, response)
        for change in (dict(ok=False), dict(aborted=True), dict(stepsRun=2), dict(results=[])):
            with self.assertRaises(ValueError):
                replay.check_wait(step, {**response, **change})
        for change in (dict(kind='input'), dict(ok=False), dict(ms=100), dict(elapsedMs=5200)):
            with self.assertRaises(ValueError):
                replay.check_wait(step, dict(response, results=[{**part, **change}]))

    def test_sword_passes_reach_both_ends(self):
        steps = list(scenarios.forge_desktop(sword=True))
        contacts = [(-11,0), (-8,0), (-4,1), (0,1), (4,1), (8,2), (11,2)]
        rows = []
        for s in steps:
            if s['name'].startswith(('First pass ', 'Blow ')):
                face, index = s['name'].split()[-2:]
                pos, zone = contacts[int(index)]
                if face == 'B':
                    pos, zone = -pos, 5-zone
                rows.append(f'TIC strike {len(rows)+1} y={pos:.2f} zone={zone} force=0.55 heat=0.75 steady=true')
        log = '\n'.join(rows)
        self.assertEqual(replay.sword_passes(log, steps), {'A':[4,4,4], 'B':[4,4,4]})
        for broken in (log.replace('zone=0', 'zone=3', 1), log.replace('heat=0.75','heat=0.30',1),
                       log.replace('y=11.00', 'y=4.00', 1), '\n'.join(rows[1:]),
                       '\n'.join(rows[:12] + rows[-2:] + rows[12:-2])):
            with self.assertRaises(ValueError):
                replay.sword_passes(broken, steps)

    def test_craft_receipt(self):
        log = 'TIC crafted Iron sword using 0005ACE4 x2 and 000800E4'
        fees = {0x5ACE4: 2, 0x800E4: 1}
        replay.check_materials(log, fees, set(fees), ['12EB7'])
        for invalid, used, outputs in (
                (log.replace('x2', 'x1'), set(fees), ['12EB7']),
                (log.replace('800E4', '77E1C'), set(fees), ['12EB7']),
                (log, {0x800E4}, ['12EB7']),
                (log, set(fees), ['1397E']),
                ('', set(fees), ['12EB7']),
                ('', set(fees), []),
                (log + '\n' + log, set(fees), ['12EB7'])):
            with self.assertRaises(ValueError):
                replay.check_materials(invalid, fees, used, outputs)

    def test_potion_routes(self):
        for formula, cuts, liquid, filtered, distilled in (
                ('health', 'Blue flowers', None, '3EADE', '3EAF4'),
                ('magicka', 'Red flowers', '3133C', '3EAE1', '3EAFA'),
                ('stamina', 'Torchbug thorax', '34C5D', '39BE8', '3EB00')):
            for vr in (False, True):
                distil = vr if formula == 'magicka' else not vr
                brew = scenarios.finish_potion if vr else scenarios.brew_desktop
                steps = list(brew(distil, formula))
                items = {s['name']:s['assert'][0]['equals'] for s in steps if s['tool'] == 'platform'}
                self.assertEqual(items['Result ' + filtered], int(not distil))
                self.assertEqual(items['Result ' + distilled], int(distil))
                self.assertIn(cuts, [s['assert'][0].get('contains') for s in steps if s['tool'] == 'gfx'])
                if not vr and formula == 'magicka':
                    self.assertEqual(items['Retained 77E1D'], 1)
                    self.assertEqual(items['Retained 3AD61'], 1)
                    self.assertEqual(items['Refused 3EAE1'], 0)
                    liquid = 'C5348'
                if liquid:
                    self.assertEqual(items['Supply ' + liquid], 1)
                    self.assertEqual(items['Used ' + liquid], 0)
                    if formula == 'magicka':
                        liquid = '3133C'

    def test_wine_and_mead(self):
        for drink, first, second, liquid, result in (
                ('Restore magicka II', 0x77E1D, 0x3AD61, 0x3133C, '3EAE1'),
                ('Fortify magicka II', 0x77E1D, 0x3AD61, 0xC5348, '3EAFA'),
                ('Restore stamina II', 0x4DA73, 0x6BC0A, 0x34C5D, '39BE8')):
            line = f'TIC crafted {drink} using {first:08X} x1 and {second:08X}'
            cost = {first:1, second:1, liquid:1}
            log = line + f' liquid={liquid:08X}'
            replay.check_materials(log, cost, set(cost), [result])
            for wrong in (line, line + ' liquid=0003133B', line + ' liquid=broken'):
                with self.assertRaises(ValueError):
                    replay.check_materials(wrong, cost, set(cost), [result])
            with self.assertRaises(ValueError):
                replay.check_materials(log, cost, {first, second}, [result])

    def test_quench_before_checkpoint(self):
        def strike(n, zone):
            return f'TIC strike {n} y=-3.00 zone={zone} force=0.92 heat=0.72 steady=false\n'

        first = ''.join(strike(i+1, i % 6) for i in range(10))
        later = strike(1, 5)
        quenched = 'TIC quenched: fit=48.5\n'
        valid = first + quenched + later
        self.assertEqual(replay.check_forging(valid, 'se-workshop-save', ['3EAE1']), (11, [48.5]))
        self.assertEqual(replay.check_forging(later, 'se-save', []), (1, []))
        for invalid in (valid.replace('zone=5', 'zone=3', 1), valid.replace('strike 4', 'strike 3'),
                        valid.replace('48.5', '34.9'), first + later + quenched, valid + later):
            with self.assertRaises(ValueError):
                replay.check_forging(invalid, 'se-workshop-save', ['3EAE1'])
        series = ''.join(strike(i+1, i % 6) for i in range(16))
        hot = 'TIC quenched: fit=88.1\n'
        self.assertEqual(replay.check_forging(series + hot, 'vr-gaps', ['12EB7']), (16, [88.1]))
        for invalid in (series + quenched, first + hot, series + hot + hot):
            with self.assertRaises(ValueError):
                replay.check_forging(invalid, 'vr-gaps', ['12EB7'])

    def test_vr_stroke_order_and_heat(self):
        steps = list(scenarios.finish_weapon(True, gaps=True, left_handed=True))
        rows = [(-14, 0), (-14, 0), (0, 1), (0, 1), (14, 2), (14, 2)]
        rows += [(y, zone+3) for y, zone in rows]
        rows += [(-9, 3), (-4, 4), (4, 4), (9, 5)]
        log = ''.join(f'TIC strike {i+1} y={y:.2f} zone={z} force=1.00 heat=0.73 steady=false\n'
                      for i, (y, z) in enumerate(rows))
        self.assertEqual(replay.vr_contacts(log, steps), 0)
        self.assertEqual(replay.vr_contacts(log.replace('y=-9.00', 'y=-8.86'), steps), .14)
        # Each mutation keeps the number of hits. Even the fourth has
        # both faces and all six zones accounted for.
        for broken in (log.replace('y=-9.00', 'y=-14.00'), log.replace('heat=0.73', 'heat=0.30', 1),
                       log.replace('force=1.00', 'force=0.00', 1), log.replace('zone=0', 'zone=3', 1)):
            with self.assertRaises(ValueError):
                replay.vr_contacts(broken, steps)
        strike = 'TIC strike 1 y=0.00 zone=4 force=0.99 heat=0.88'
        self.assertEqual(replay.vr_contacts(strike, scenarios.vr_actions()), 0)
        self.assertIsNone(replay.vr_contacts('', scenarios.finish_potion(False)))

    def test_quality_tier_matches_output(self):
        for route, low, high in ((8, '3EADD', '3EADE'), (9, '3EAF7', '3EAFA')):
            def grade(value, form):
                log = f'TIC alchemy {route} -> 10 quality={value:.1f}'
                return replay.bottle_quality(log, ['1397E', form])
            for score, form in ((0, low), (79.9, low), (80, low), (80, high), (100, high)):
                self.assertEqual(grade(score, form), [score])
            for score, form in ((79.9, high), (80.1, low), (100.1, high)):
                with self.assertRaises(ValueError):
                    grade(score, form)

    def test_finished_and_saved_batches(self):
        wine, mead = 'TIC selected formula=1\n', 'TIC selected formula=2\n'
        base = 'TIC alchemy 0 -> 1 quality=100.0\n'
        work = ''.join(f'TIC alchemy {i} -> {i + 1} quality=100.0\n' for i in range(1, 7))
        sieve = 'TIC alchemy 7 -> 8\nTIC alchemy 8 -> 10\n'
        still = 'TIC alchemy 7 -> 9\nTIC alchemy 9 -> 10\n'
        sold = 'TIC crafted Restore magicka II using 00077E1D x1 and 0003AD61 liquid=000C5348\n'
        restored = 'TIC loaded: hits=1, brewStep=1, formula=2\n'
        first = wine + base + work + sieve + sold
        second = wine + mead + base + restored
        replay.check_brewing(first, 'se-magicka', ['3EAE1'])
        replay.check_brewing(second, 'se-formula-save', [])
        replay.check_brewing(first + second, 'se-workshop-save', ['3EAE1'])
        replay.check_brewing(base, 'vr', [])
        replay.check_brewing(base + restored.replace('formula=2', 'formula=0'), 'se-save', [])
        replay.check_brewing(wine + mead + base + work + still + 'TIC crafted Fortify stamina II\n',
                             'se-stamina', ['3EB00'])
        for invalid in (first, second, first + second + base, first + second.replace(mead, ''),
                        first.replace(sieve, still) + second, first + second.replace(base, ''),
                        first.replace(sold, '') + wine + sold + mead + base + restored,
                        first + second.replace('brewStep=1', 'brewStep=0'), second + first):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                replay.check_brewing(invalid, 'se-workshop-save', ['3EAE1'])

    def test_desktop_recovery_order(self):
        steps = list(scenarios.desktop_maintenance())
        wine = list(scenarios.brew_desktop(False, 'magicka'))
        self.assertFalse(any(s['tool'] == 'scenario' and len(s['args']['steps']) > 1 for s in steps))
        self.assertFalse(any(s['name'] in ('save_game', 'load_game') for s in wine))
        for route, order in (
            (steps, ['Cost before refusal', 'Try without strip', 'Short tap',
                     'Preview cancelled take', 'Choose practice', 'Practice 800E4',
                     'Forge before save', 'Try changing a filled jug', 'save_game',
                     'Discard closed station', 'load_game', 'Target restored', 'Base restored']),
            (wine, ['Missing before pouring', 'Missing wine', 'Try taking without wine',
                    'Retained 77E1D', 'Supply C5348', 'Preview wine retry', 'Retained C5348',
                    'Take potion', 'Result 3EAE1'])):
            names = [row['name'] for row in route]
            indices = [names.index(label) for label in order]
            self.assertEqual(indices, sorted(indices))
        for row in steps + wine:
            if row['tool'] in ('input', 'driver') and row['args'].get('action') in ('tap', 'publish'):
                self.assertNotIn('poll', row)

    def test_left_hand_uses_real_station_layout(self):
        def poses(seq):
            return {row['name']: row['args']['frame'] for row in seq
                    if row['tool'] == 'driver' and row['args']['action'] == 'publish'}

        standard = poses(scenarios.finish_weapon(False))
        lefty = poses(scenarios.finish_weapon(False, left_handed=True))
        self.assertEqual(lefty['Grip enter forge'], standard['Grip enter forge'])
        for action in ('Heat stock', 'Turn over', 'Immerse', 'Take weapon'):
            for hand, mirror in (('left', 'right'), ('right', 'left')):
                original = standard[action][hand]
                mirrored = lefty[action][mirror]
                self.assertEqual(original['controller'], mirrored['controller'])
                xyz = original['matrix'][3::4]
                self.assertEqual(mirrored['matrix'][3::4], [-xyz[0], *xyz[1:]])
        self.assertGreater(lefty['Heat stock']['right']['matrix'][3], 0)
        self.assertLess(lefty['Immerse']['right']['matrix'][3], 0)
        ordinary = poses(scenarios.finish_potion(False))
        swapped = poses(scenarios.finish_potion(False, left_handed=True))
        for action in ('Knife 1-1', 'Pestle 1-1', 'Stir 20', 'Drain', 'Take potion'):
            self.assertEqual(swapped[action]['left'], ordinary[action]['right'])
            self.assertGreater(swapped[action]['right']['matrix'][3], 0)

    def test_hammer_clear_of_the_gap_markers(self):
        for left in (True, False):
            steps = list(scenarios.finish_weapon(True, gaps=True, left_handed=left))
            names = [s['name'] for s in steps]
            start = names.index('Inspect gaps')
            self.assertEqual(names[start:start+5], ['Inspect gaps', 'Observe Inspect gaps', 'Gap advice',
                                                   'Release Inspect gaps', 'Heat for repair'])
            self.assertEqual(steps[start+2]['assert'][0]['contains'], 'Strike between blue marks')
            poses = {s['name']: s['args']['frame'] for s in steps
                     if s['tool'] == 'driver' and s['args']['action'] == 'publish'}
            tool, support = ('left', 'right') if left else ('right', 'left')
            centre = poses['Raise A 0']
            for sample in ('Inspect gaps', 'Check shape'):
                self.assertEqual(poses[sample][support], centre[support])
                shift = poses[sample][tool]['matrix'][3] - centre[tool]['matrix'][3]
                self.assertAlmostEqual(shift * 70 / .78, -18 if left else 18)

    def test_left_hand_sword_and_wine(self):
        sword = list(scenarios.finish_weapon(True, gaps=True, left_handed=True))
        wine = list(scenarios.finish_potion(True, 'magicka', left_handed=True))
        steps = sword + wine
        poses = {s['name']: s['args']['frame'] for s in steps
                 if s['tool'] == 'driver' and s['args']['action'] == 'publish'}
        texts = {s['name']: s['assert'][0]['contains'] for s in steps
                 if s['tool'] == 'gfx' and s['args']['path'].endswith('.text')}
        self.assertIn('Left trigger', texts['Check left trigger hint'])
        self.assertEqual(texts['Ready after repair'], 'Quench on left')
        for action in ('Heat stock', 'Take weapon', 'Select Wine', 'Take potion',
                       'Turn over', 'Try right trigger'):
            lead = 'right' if action in ('Turn over', 'Try right trigger') else 'left'
            for side in ('left', 'right'):
                buttons = poses[action][side]['controller']['pressed']
                self.assertEqual(bool(buttons & scenarios.TRIGGER), side == lead)
        wrong, correct = poses['Try right pour'], poses['Pour base']
        self.assertEqual(wrong['right']['matrix'], correct['left']['matrix'])
        self.assertEqual(wrong['left']['matrix'], poses['Try right trigger']['left']['matrix'])
        self.assertNotEqual(wrong['left']['matrix'], correct['left']['matrix'])
        self.assertEqual(texts['Support cannot pour'], texts['Support cannot select'])
        self.assertIn('0%', texts['Support cannot pour'])
        self.assertGreater(poses['Drain']['left']['matrix'][3], 0)
        self.assertEqual(texts['Check bottle'], 'Fortify magicka II')
        self.assertEqual([s['name'] for s in steps if s['name'].startswith('Result ')
                          and s['assert'][0]['equals']], ['Result 12EB7', 'Result 3EAFA'])

    def test_sample_stirring_without_losing_positions(self):
        for left in (False, True):
            route = list(scenarios.finish_potion(True, 'magicka', left_handed=left))
            names = [s['name'] for s in route]
            points = [name for name in names if name.startswith('Stir ')]
            self.assertEqual(points, [f'Stir {i:02}' for i in range(116)])
            observed = [name for name in names if name.startswith('Observe Stir ')]
            self.assertEqual(observed, ['Observe ' + label for label in points[::5]])
            for i, row in enumerate(route):
                if row['tool'] != 'driver' or row['args']['action'] != 'publish':
                    continue
                if not row['name'].startswith('Stir '):
                    self.assertEqual(route[i+1]['args']['device'], 'vrTrackedSet')
            self.assertEqual(names[names.index('First full circle')-1], 'Observe Stir 50')
        for turns in ('0.9', '1.0'):
            self.assertEqual(replay.first_turn('Circle inside liquid | ' + turns + '/2 turns'), float(turns))
        for bad in ('0.0', '0.7', '2.0', 'NaN'):
            with self.assertRaises(ValueError):
                replay.first_turn('Circle inside liquid | ' + bad + '/2 turns')

    def test_release_right_during_bottle_reset(self):
        steps = list(scenarios.finish_potion(False, 'stamina', left_handed=True))
        names = [s['name'] for s in steps]
        order = ['Select Wine', 'Select Nord mead', 'Check bottle hand', 'Begin bottle reset',
                 'Confirm reset warning', 'Keep only left trigger', 'Exceed normal take time',
                 'Recheck held left trigger', 'Reset still blocked', 'Release Keep only left trigger',
                 'Preserved bottle', 'Retained 34C5D', 'Refused 39BE8', 'Take potion', 'Result 39BE8']
        indices = [names.index(label) for label in order]
        self.assertEqual(indices, sorted(indices))
        chord = steps[names.index('Begin bottle reset')]['args']
        single = steps[names.index('Keep only left trigger')]['args']
        self.assertEqual(chord['frame']['left'], single['frame']['left'])
        for side in ('left', 'right'):
            self.assertEqual(chord['frame'][side]['controller']['pressed'], scenarios.TRIGGER)
        self.assertEqual(single['frame']['right']['controller']['pressed'], 0)
        duration = steps[names.index('Exceed normal take time')]['args']['steps'][0]['wait']
        self.assertLess(1000, duration)
        self.assertLess(duration, 1000 * single['holdSeconds'])
        self.assertNotIn('Release Begin bottle reset', names)
        self.assertEqual(steps[names.index('Result 39BE8')]['assert'][0]['equals'], 1)

    def test_station_placement(self):
        enter = 'TIC entered forge cell=00000001\n'
        leave = 'TIC exited: hits=0, brewStep=0\n'
        held = 'TIC grip held sneak=true playerZ=4506.52 headZ=4611.60 eyeHeight=105.08\n'
        settled = 'TIC placed sneak=false playerZ=4506.52 headZ=4629.60 stationZ=4576.60\n'
        higher = 'TIC placed sneak=false playerZ=4506.52 headZ=4632.77 stationZ=4579.77\n'
        first = held + enter + settled + leave
        second = enter + higher + leave
        self.assertEqual(replay.check_placements(first + second, True),
                         (2, {'playerZ': 0, 'eyeHeight': 3.17, 'stationZ': 3.17}))
        self.assertEqual(replay.check_placements(enter + leave, False), (0, {}))
        for bad in (enter + leave, first + settled, first + enter, leave + first, enter + first,
                    first.replace(settled, higher + settled) + enter + leave,
                    first.replace('sneak=false', 'sneak=true'), first.replace('4576.60', '4576.50'),
                    first.replace('playerZ=4506.52', 'playerZ=unknown')):
            with self.assertRaises(ValueError):
                replay.check_placements(bad, True)
        with self.assertRaises(ValueError):
            replay.check_placements(first, False)

    def test_grip_hold_and_release_before_placement(self):
        begin = 'TIC grips=2 sneak=false playerZ=4506.52 headZ=4629.60 eyeHeight=123.08\n'
        held = 'TIC grip held sneak=true playerZ=4506.52 headZ=4611.60 eyeHeight=105.08\n'
        release = begin.replace('grips=2', 'grips=0')
        enter = 'TIC entered forge\n'
        valid = begin + held + release + enter
        self.assertEqual(replay.check_gestures(valid, 1),
                         dict(gestures=1, sneakingOnHold=1, sneakingOnRelease=0,
                              sampledPlayerZSpread=0, sampledEyeHeightSpread=18))
        for bad in (held + release, begin + held + enter + release, begin + held,
                    valid.replace('105.08', '123.08'), valid + valid, begin + held + held + release):
            with self.assertRaises(ValueError):
                replay.check_gestures(bad, 1)

    def test_finger_ownership(self):
        log = ('TIC VRIK tool grip available build=80700\nTIC entered forge\n'
               'TIC fingers hand=R pose=1\nTIC fingers hand=L pose=2\n'
               'TIC fingers hand=L pose=0\nTIC fingers hand=R pose=0\nTIC exited:\n'
               'TIC entered alchemy\nTIC fingers hand=R pose=3\n'
               'TIC fingers hand=R pose=1\nTIC fingers hand=R pose=0\nTIC exited:\n')
        self.assertEqual(replay.check_fingers(log, True)['build'], 80700)
        mirrored = log.replace('hand=R', 'hand=X').replace('hand=L', 'hand=R').replace('hand=X', 'hand=L')
        replay.check_fingers(mirrored, True, left_handed=True)
        self.assertIsNone(replay.check_fingers('TIC entered forge\nTIC exited:', True))
        for bad in (mirrored, log.replace('hand=L pose=0', 'missing'), log.replace('pose=3', 'pose=2'),
                    log.replace('hand=R pose=3', 'hand=L pose=3'), log.replace('80700', '80699'),
                    log.replace('pose=3', 'pose=1'), log.replace('TIC VRIK', 'absent')):
            with self.assertRaises(ValueError):
                replay.check_fingers(bad, True)
        with self.assertRaises(ValueError):
            replay.check_fingers(log, False)

    def test_frame_capture_identity(self):
        with TemporaryDirectory(dir=Path.cwd()) as temp:
            runtime = Path(temp).resolve()
            image = runtime / 'SkyrimVR.exe'
            config = dict(runtime=str(runtime), required_mods=['test_TIC_Workshop_VR'])
            game = dict(path=str(image), pid=62, birth=1700)
            state = dict(id='one', configuration=config, game=game, gameEdition='vr',
                         scenarioHash='abc', activeScenarioStep={'index': 12},
                         phase='scenario: Stir', done=False, restored=False)

            def write(**change):
                candidate = {**state, **change}
                path = runtime / 'runs' / candidate['id'] / 'state.json'
                path.parent.mkdir(exist_ok=True, parents=True)
                path.write_text(json.dumps(candidate), encoding='utf-8')

            def read():
                return frames.active(runtime, 'vr', image, 'abc')

            write()
            self.assertEqual(read(), ('one', 62, 1700, 12))
            for change in (dict(restored=True), dict(done=True), dict(phase='stop-and-restore'),
                           dict(scenarioHash='def'), dict(gameEdition='se'), dict(activeScenarioStep=None),
                           dict(configuration={**config, 'required_mods': ['test_TIC_Workshop_SE']}),
                           dict(configuration={**config, 'runtime': str(runtime/'other')})):
                write(**change)
                self.assertIsNone(read())
            for game_change in (dict(path=str(runtime / 'SkyrimSE.exe')), dict(pid=0), dict(birth=0),
                                dict(pid=True), dict(pid=2**32), dict(birth=-1)):
                write(game={**game, **game_change})
                with self.assertRaises(ValueError):
                    read()
            write()
            write(id='second')
            with self.assertRaises(ValueError):
                read()

    @unittest.skipUnless(os.name == 'nt', 'Windows process identity')
    def test_observer_process_identity(self):
        image = Path(sys.executable).resolve(strict=True)
        created = frames.birth_time(os.getpid(), image)
        self.assertGreater(created, 0)
        self.assertEqual(frames.birth_time(os.getpid(), image), created)
        with self.assertRaises(ValueError):
            frames.birth_time(os.getpid(), image.with_name('other.exe'))

    def test_blank_capture(self):
        width, height = 32, 24
        pixels = bytearray(width * height * 4)
        size = f'{width}x{height}'
        for y in range(height):
            for x in range(width):
                i = 4 * (y*width + x)
                pixels[i + 3] = (x*y) % 256
                if x < 2 or y < 2 or x >= width - 2 or y >= height - 2:
                    pixels[i:i+3] = b'win'
        self.assertFalse(frames.has_picture(pixels, size))
        self.assertFalse(frames.has_picture(bytes([75, 34, 0, 255]) * (width * height), size))
        for channel in range(3):
            sample = pixels.copy()
            sample[4 * (12*width + 16) + channel] = 1
            self.assertTrue(frames.has_picture(sample, size))
        with self.assertRaises(ValueError):
            frames.has_picture(pixels[:-1], size)

    def test_observe_in_middle_of_animation(self):
        ranges = [(7, 9), (11, 14)]
        self.assertEqual(frames.validate_intervals(ranges, 15, False, [(7, 725)]), {7: 725})
        for delays in ([(7, -1)], [(11, 800), (11, 0)], [(8, 20)], [(10, 400)]):
            with self.assertRaises(ValueError):
                frames.validate_intervals(ranges, 15, False, delays)

    def test_delay_rechecks_owner_and_step_before_capture(self):
        with TemporaryDirectory(dir=Path.cwd()) as temp:
            job = Path(temp)
            image = job / 'SkyrimSE.exe'
            image.touch()
            (job / 'scenario.json').write_text(json.dumps({'name': 'TIC workshop se', 'steps': [{}, {}]}))
            args = SimpleNamespace(job=job, runtime=job, game=image, interval=[(0, 0)],
                                   delay_ms=[(0, 850)], window_frames=None, timeout=3)
            before = ('attempt', 62, 1700, 0)
            for after in (None, ('attempt', 62, 1700, 1), ('other', 62, 1800, 0)):
                with (patch.object(frames, 'active', side_effect=[before, after]),
                      patch.object(frames.time, 'sleep') as delay, patch('builtins.print'),
                      patch.object(frames, 'birth_time') as birth, patch.object(frames, 'probe') as probe):
                    frames.watch(args)
                    delay.assert_called_once_with(.85)
                    birth.assert_not_called()
                    probe.assert_not_called()
            with (patch.object(frames, 'active', return_value=before),
                  patch.object(frames.time, 'sleep'), patch.object(frames, 'birth_time', return_value=2700),
                  patch.object(frames, 'probe') as probe, self.assertRaisesRegex(RuntimeError, 'process start')):
                frames.watch(args)
            probe.assert_not_called()
            self.assertFalse(list(job.glob('frame-*.json')))

    def test_frame_capture_intervals(self):
        frames.validate_intervals([(0, 1), (3, 3)], 4, True)
        frames.validate_intervals([(i, i) for i in range(19)], 19, False)
        for bad in ([], [(-1, 0)], [(3, 2)], [(0, 2), (2, 3)], [(3, 4)]):
            with self.assertRaises(ValueError):
                frames.validate_intervals(bad, 4, True)
        with self.assertRaises(ValueError):
            frames.validate_intervals([(i, i) for i in range(19)], 19, True)

    def test_release_from_same_run(self):
        args = scenarios.key('Use still', 'mouseLeft', 1350)['args']
        press = dict(accepted=True, pending=False, released=False, owner='one',
                     generation=4, scancode=256, frame=80)
        up = dict(press, released=True, frame=110)
        tap = dict(action='tap', scancode=256, durationMs=1350, down=press, up=up)
        held = {}
        replay.check_buttons(args, tap, 'one', held)
        self.assertEqual(held, {})
        for change in (dict(pending=True), dict(released=False), dict(generation=3),
                       dict(owner='other'), dict(scancode=257), dict(frame=80)):
            with self.assertRaises(ValueError):
                replay.check_buttons(args, dict(tap, up={**up, **change}), 'one', {})

    def test_aim_is_only_two_rotations(self):
        action = scenarios.aim('Begin swirl', 7, 0, 10)
        results = [dict(tool='console', ok=True, result=dict(queued=True, command=s['args']['command']))
                   for s in action['args']['steps']]
        response = dict(results=results, aborted=False)
        pitch, roll, yaw = replay.intended_angles(action, response)
        self.assertAlmostEqual(pitch, 0.467, places=2)
        self.assertEqual(roll, 0)
        self.assertAlmostEqual(yaw, 4.629, places=2)
        results[0]['result']['queued'] = False
        with self.assertRaises(ValueError):
            replay.intended_angles(action, response)
        for part in (action['args']['steps'][0]['args'], results[0]['result']):
            part['command'] = 'player.setpos z 0'
        results[0]['result']['queued'] = True
        with self.assertRaises(ValueError):
            replay.intended_angles(action, response)


if __name__ == '__main__':
    unittest.main()
