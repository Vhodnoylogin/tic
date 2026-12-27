"""Offline regression cases for TIC's scenario generator and evidence checks."""
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import AutotestScenarios as scenarios
import ObserveFrames as frames
import CheckRun as replay


class PlaybackTests(unittest.TestCase):
    def test_idle_at_the_coals(self):
        for sword, practice in ((False, False), (True, False), (False, True)):
            steps = list(scenarios.forge_desktop(practice=practice, sword=sword))
            waits = [s for s in steps if s['tool'] == 'scenario']
            self.assertEqual([s['name'] for s in waits],
                             ['Wait at the fire', 'Reheat before turning', 'Final heat'])
            for step in waits:
                pause, = step['args']['steps']
                self.assertEqual(set(pause), {'wait'})
                self.assertGreater(pause['wait'], 0)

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
        names = [row['name'] for row in steps]
        order = ['Cost before refusal', 'Try without strip', 'Short tap', 'Choose practice',
                 'Practice 800E4', 'Missing before pouring', 'Missing wine', 'Try taking without wine',
                 'Retained 77E1D', 'Supply C5348', 'Take potion', 'Result 3EAE1',
                 'Forge before save', 'Try changing a filled jug', 'Target restored', 'Base restored']
        indices = [names.index(label) for label in order]
        self.assertEqual(indices, sorted(indices))
        for row in steps:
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
            for game_change in (dict(path=str(runtime / 'SkyrimSE.exe')), dict(pid=0), dict(birth=0)):
                write(game={**game, **game_change})
                with self.assertRaises(ValueError):
                    read()
            write()
            write(id='second')
            with self.assertRaises(ValueError):
                read()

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
