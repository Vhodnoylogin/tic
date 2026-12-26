"""Offline regression cases for TIC's scenario generator and evidence checks."""
import unittest

import AutotestScenarios as scenarios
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
