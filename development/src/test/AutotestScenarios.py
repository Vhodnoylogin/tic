"""Generate Skyrim Autotest inputs for TIC. No MO2, game or config is modified.

Use only the disposable profiles from the workshop test notes. The VR transforms
are calibrated for the default Core virtual HMD and TIC.ini, not real hardware.
"""
import argparse
import json
import math
from pathlib import Path

TRIGGER = 1 << 33
GRIP = 1 << 2
INFO = '_root.TICAlphaInfo.'


def equals(path, value):
    return {'path': path, 'equals': value}


def step(name, tool, args, *assertions, **options):
    result = {'name': name, 'tool': tool, 'args': args, **options}
    if assertions:
        result['assert'] = list(assertions)
    else:
        result['observe'] = True
    return result


def hud(name, text):
    return step(name, 'gfx', {'menu': 'HUD Menu', 'op': 'get', 'path': INFO + 'text'},
                {'path': 'value', 'contains': text})


def closed(name):
    return step(name, 'gfx', {'menu': 'HUD Menu', 'op': 'get', 'path': INFO + '_visible'},
                equals('value', False))


def key(name, code, duration=90):
    return step(name, 'input', {'action': 'tap', 'device': 'keyboard', 'key': code,
                                'durationMs': duration, 'owner': {'$state': 'id'}})


def pause(name, duration):
    # A held Block is an input. After a long frame TIC deliberately waits
    # for release before allowing further gestures. Leave both hands idle.
    return step(name, 'scenario', {'action': 'run', 'steps': [{'wait': duration}]},
                equals('ok', True), equals('stepsRun', 1), timeout=12)


def desktop():
    for code, title in ((66, 'Iron dagger'), (65, 'Apothecary')):
        yield key('Enter ' + title, code)
        yield step('Observe after ' + title, 'inspect', {'kind':'scene'}, equals('playerLoaded', True))
        yield hud('Read ' + title, title)
        yield key('Leave ' + title, code)
        yield step('Check release ' + title, 'input', {'device':'keyboard', 'action':'status'})
        yield closed('Hidden ' + title)


def game_hand(hand, when):
    return step('Skyrim VR controller mode ' + when, 'papyrus',
                {'action':'call', 'script':'Utility', 'function':'GetINIBool',
                 'args':['bLeftHandedMode:VRInput']}, equals('called', True), equals('returned', hand == 'left'))


def track(name):
    return step(name, 'input', {'action':'observe', 'device':'vrTrackedSet'})


def device(x, y, z, pitch=0, buttons=0):
    rad = math.radians(pitch)
    c, s = round(math.cos(rad), 8), round(math.sin(rad), 8)
    return {
        'matrix': [1,0,0,x, 0,c,-s,y, 0,s,c,z],
        'controller': {'pressed': buttons, 'touched': buttons,
                       'axes': [[0,0],[int(bool(buttons & TRIGGER)),0],[0,0],[0,0],[0,0]]},
    }


def hand(forge, x, y, z, pitch=0, buttons=0):
    # Inverse of the measured mapping for this synthetic headset. The game
    # supplies the wand transforms. A published frame is never an assertion.
    scale, shift = (.78, 7) if forge else (.88, 0)
    return device((shift+x*scale)/70, 1.7+(z*scale-53)/70, -(47+y*scale)/70, pitch, buttons)


def pose(name, left, right, seconds=5, gaze=0):
    frame = {'seq': 1, 'tMs': 0, 'originCode': 1, 'hmd': {'matrix': device(0,1.7,0,gaze)['matrix']},
             'left': left, 'right': right}
    return step(name, 'driver', {'action':'publish', 'holdSeconds': seconds, 'frame':frame})


def released(name):
    return step(name, 'driver', {'action':'status'}, equals('controlsNeutral', True), poll=True)


def gesture(forge, entering, resume=None):
    name = ('enter ' if entering else 'leave ') + ('forge' if forge else 'alchemy')
    delta = .16 if forge else -.16
    yield pose('Neutral ' + name, device(-.22,1.13,-.33), device(.22,1.13,-.33))
    yield track('Observe neutral ' + name)
    yield pose('Grip ' + name, device(-.22,1.13+delta,-.33,0,GRIP),
               device(.22,1.13-delta,-.33,0,GRIP), 2.4)
    yield track('Observe grip ' + name)
    yield released('Lease expired ' + name)
    yield pose('Hold neutral ' + name, device(-.22,1.13,-.33), device(.22,1.13,-.33))
    yield track('Observe released ' + name)
    yield track('Wait for placement ' + name)
    yield step('World after ' + name, 'inspect', {'kind':'scene'}, equals('playerLoaded',True))
    if entering:
        yield track('Inspect hands ' + name)
        yield hud('Read ' + name, resume or ('Iron dagger' if forge else 'Apothecary'))
    else:
        yield closed('Hidden ' + name)


# Each publish changes the tool position in one update. At 180 Hz the
# discontinuity cutoff is 6.72 units. Use six-unit descending segments.
STROKE = (('Raise', 22), ('Approach', 16), ('Strike', 10), ('Follow through', 4), ('Rebound', 22))


def vr_actions():
    yield from gesture(True, True)
    yield pose('Heat and switch target', hand(True,-46,-40,-5), hand(True,2,-20,22,0,TRIGGER), 4.2, gaze=-38)
    yield track('Observe hands near fire')
    yield released('Release selection trigger')
    yield hud('Sword selected', 'Iron sword')
    yield pose('Flip on anvil', hand(True,0,-40,-5,0,TRIGGER), hand(True,0,-20,22), .65, gaze=-38)
    yield track('Observe tongs trigger')
    yield released('Release tongs trigger')
    yield hud('Working other side', 'Face B')
    for name, height in STROKE:
        yield from motion(name + ' centre', hand(True, 0, -40, -5), hand(True, 0, -20, height), 0)
    yield hud('Hot hit registered', 'Rhythm 0/1')
    yield from gesture(True, False)
    yield from gesture(False, True)
    yield pose('Pour water', device(-.22,1.1,-.33,0,GRIP), hand(False,0,-8,18,-90), 3.4, gaze=-38)
    yield track('Observe jug motion')
    yield released('Finish pouring')
    yield hud('Knife ready', 'Blue flowers')
    yield from gesture(False, False)


def quantity(form, count, supply=False, label='Read'):
    request = {'owner': 'player', 'item': {'plugin': 'Skyrim.esm', 'localId': form}}
    if supply:
        operation = 'object.perform'
        request.update(action='set_fixture_inventory_quantity', quantityItems=count)
    else:
        operation = 'world.read'
        request.update(observation='inventory.quantity', units='items')
    return step(('Supply' if supply else label) + ' ' + form, 'platform',
                {'operation': operation, 'request': request},
                equals('inventory.quantity.items', count), timeout=16)


def supply(ingredients, products):
    for form, count in ingredients.items():
        yield quantity(form, count, supply=True)
    for form in products:
        yield quantity(form, 0, label='Initial')


def received(ingredients, products, expected):
    for form in ingredients:
        yield quantity(form, 0, label='Used')
    for form in products:
        yield quantity(form, int(form == expected), label='Result')


def motion(name, left, right, hold, before_release=(), *, observe=True):
    # Always sample held inputs, including short trigger presses.
    # Never poll a publish action.
    yield pose(name, left, right, hold or 6, gaze=-38)
    if hold or observe:
        yield track('Observe ' + name)
    if hold:
        yield from before_release
        yield released('Release ' + name)


def hold_preview(name, taking, supplies=None):
    # Read while the choice is still cancellable, not on the following frame.
    yield pause('Hold ' + name, 215)
    s = hud('Preview ' + name, 'Take ' if taking else 'Discard ')
    s['assert'].append({'path': 'value', 'contains': '% | Release to cancel'})
    if supplies:
        s['assert'].append({'path': 'value', 'contains': supplies})
    yield s


def inspect_result(blade, left_handed):
    # Leave the front edge clear for the bottle. Lift a finished blade by
    # the tongs and let the empty hammer hand fall away from the anvil.
    label = 'blade' if blade else 'bottle'
    left, right = device(-.38, 1.02, -.23), device(.38, 1.02, -.23)
    if blade:
        tongs = hand(True, -23, -28, 14)
        if left_handed:
            tongs['matrix'][3] *= -1
            right = tongs
        else:
            left = tongs
    yield pose('Display ' + label, left, right, gaze=-52)
    yield track('Read display ' + label)
    yield pause('View ' + label, 1700)
    yield hud('Inspect ' + label + ' result', 'Quenched' if blade else 'Bottled')


def finish_weapon(sword, *, gaps=False, left_handed=False):
    ingredients = {'5ACE4': 2 if sword else 1, '800E4': 1}
    products = ['1397E', '12EB7']
    yield from supply(ingredients, products)
    yield from gesture(True, True)

    def move(name, x, y, z, hold=0, flip=False, select=False, before_release=(), *, hammer_x=0):
        # Grip is 40 behind the billet. Overshoot the contact planes to
        # tolerate small changes in virtual headset height on new game.
        left = hand(True, x, -40, -5, 0, TRIGGER if flip else 0)
        button = TRIGGER if select else GRIP if hold and not flip else 0
        right = hand(True, hammer_x, y-20, z, 0, button)
        if left_handed:
            # The forge mirrors its anchor, fire and bath. The entry gesture
            # still selects the station by physical left vs right hand height.
            left, right = right, left
            for controller in (left, right):
                controller['matrix'][3] *= -1
        yield from motion(name, left, right, hold, before_release)

    yield from move('Heat stock', -46, 0, 23, 5.0, select=sword)
    yield hud('Check target', 'Iron sword' if sword else 'Iron dagger')
    if left_handed and sword:
        yield hud('Check left trigger hint', 'Left trigger to select | Right to flip')
        yield hud('Selection did not flip', 'Face A')
    for face in ('A', 'B'):
        if face == 'B':
            yield from move('Reheat', -46, 0, 22, 2.7)
            yield from move('Turn over', 0, 0, 22, .5, flip=True)
            yield hud('Check face', 'Face B')
        # Concentrating blows in only three spots leaves the blade too uneven
        # to quench, despite completed zone counters on both faces.
        rows = (-14, -14, 0, 0, 14, 14) if gaps else (-14, -9, -3, 3, 9, 14)
        for y in rows:
            for name, height in STROKE:
                yield from move(f'{name} {face} {y}', 0, y, height)
        yield hud('Coverage ' + face, 'Near 100% / Mid 100% / Tip 100%')
    if gaps:
        # Park the raised hammer beside the face while looking at the two
        # guide marks. A centred tool covers one of them in the VR mirror.
        # Read while raising the tool. By the end of the hold, the blank
        # may cool below 45% and the HUD must prioritise reheating.
        yield from move('Inspect gaps', 0, 0, 22, 1.6, hammer_x=18,
                        before_release=(hud('Gap advice', 'Strike between blue marks'),))
        yield from move('Heat for repair', -46, 0, 22, 2.2)
        for y in (-9, -4, 4, 9):
            for name, height in STROKE:
                yield from move(f'Repair {name} {y}', 0, y, height)
        yield from move('Check shape', 0, 0, 22, 1.1, hammer_x=18)
        yield hud('Ready after repair', 'Quench on left' if left_handed else 'Quench on right')
    yield from move('Heat for quench', -46, 0, 22, 2.2)
    yield hud('Before quench', 'Face B')
    yield from move('Immerse', 46, 0, 22, 1.5)
    yield hud('Check bath', 'Quenched')
    yield from move('Inspect blade', 0, 0, 22, 1.7)
    yield hud('Blade on tongs', 'Quenched')
    yield from inspect_result(True, left_handed)
    yield from gesture(True, False)
    yield from gesture(True, True, 'Quenched')
    if gaps:
        action = 'Left trigger to take' if left_handed else 'Right trigger to take'
        yield hud('Check weapon hand', action)
        yield from move('Cancel practice', 0, 0, 22, .75, flip=True,
                        before_release=hold_preview('practice', False))
        yield hud('Preserved blade', action)
        for form, count in ingredients.items():
            yield quantity(form, count, label='Retained')
        for form in products:
            yield quantity(form, 0, label='Refused')
    yield from move('Take weapon', 0, 0, 22, 1.35, select=True,
                    before_release=hold_preview('weapon', True) if gaps else ())
    yield from received(ingredients, products, products[int(sword)])
    yield closed('Forge closed')


class BrewCase:
    """Independent inventory expectations for the three supported formulas."""

    def __init__(self, formula, distil, *, alternate=False):
        self.selections = ('health', 'magicka', 'stamina').index(formula)
        self.liquid = None
        if formula == 'health':
            self.ingredients = {'77E1C': 1, '4B0BA': 1}
            self.products = ('3EADD', '3EADE', '3EAF2', '3EAF4')
            self.cut, self.pieces, self.crush, self.meal = 'Blue flowers', 'Cut petals', 'Wheat', 'Ground wheat'
        elif formula == 'magicka':
            self.ingredients = {'77E1D': 1, '3AD61': 1}
            self.liquid = 'C5348' if alternate else '3133C'
            self.products = ('3EAE0', '3EAE1', '3EAF7', '3EAFA')
            self.cut, self.pieces, self.crush, self.meal = 'Red flowers', 'Red petals', 'Briar heart', 'Crushed heart'
        else:
            self.ingredients = {'4DA73': 1, '6BC0A': 1}
            self.liquid = '34C5D'
            self.products = ('3EAE5', '39BE8', '3EAFD', '3EB00')
            self.cut, self.pieces, self.crush, self.meal = ('Torchbug thorax', 'Thorax pieces',
                                                          'Large antlers', 'Antler powder')
        self.cost = dict(self.ingredients)
        if self.liquid:
            self.cost[self.liquid] = 1
        self.expected = self.products[3 if distil else 1]
        self.title = ('Fortify ' if distil else 'Restore ') + formula + ' II'

    def select_desktop(self):
        for liquid in ('Wine', 'Nord mead')[:self.selections]:
            yield key('Select ' + liquid, 18, 360)
            yield hud('Check base ' + liquid, liquid)


def cancel_bottle_reset(case):
    # On a finished batch a single trigger is also an exchange. Drop just
    # the right trigger during a reset and keep the left down long enough
    # to expose an unintended purchase before releasing both.
    left = hand(False, 5, -12, 25, 0, TRIGGER)
    right = device(.28, 1.15, -.30, 0, TRIGGER)
    yield from motion('Begin bottle reset', left, right, 0)
    yield pause('Wait for reset warning', 480)
    yield hud('Confirm reset warning', 'Discard current work?')
    neutral = device(.28, 1.15, -.30)
    yield from motion('Keep only left trigger', left, neutral, 2.6, before_release=(
        pause('Exceed normal take time', 1170),
        track('Recheck held left trigger'),
        hud('Reset still blocked', 'Release now to keep it')))
    yield pause('Let go of both triggers', 250)
    yield hud('Preserved bottle', 'Left trigger to take')
    for form, count in case.cost.items():
        yield quantity(form, count, label='Retained')
    for form in case.products:
        yield quantity(form, 0, label='Refused')


def finish_potion(distil, formula='health', *, left_handed=False):
    case = BrewCase(formula, distil)
    yield from supply(case.cost, case.products)
    yield from gesture(False, True)

    def move(name, x, y, z, tilt=0, hold=0, take=False, before_release=(), *, observe=True):
        # The cutting board and mortar stay in their physical locations.
        support = device(.28 if left_handed else -.28, 1.15, -.30, 0, GRIP if hold and not take else 0)
        tool = hand(False, x, y, z, tilt, TRIGGER if take else 0)
        left, right = (tool, support) if left_handed else (support, tool)
        yield from motion(name, left, right, hold, before_release, observe=observe)

    if left_handed and case.selections:
        # Keep the left jug upright. Give only the empty right hand the
        # trigger, then the same pour trajectory as the real jug below.
        upright = hand(False, -12, -12, 25)
        empty = 'Water | Tilt over pot | 0%'
        yield from motion('Try right trigger', upright, hand(False, 5, -12, 25, 0, TRIGGER), .65)
        yield hud('Support cannot select', empty)
        yield from motion('Try right pour', upright, hand(False, 0, -8, 18, -90, GRIP), 2.6)
        yield hud('Support cannot pour', empty)
    for liquid in ('Wine', 'Nord mead')[:case.selections]:
        yield from move('Select ' + liquid, 5, -12, 25, 0, .55, take=True)
        yield hud('Check base ' + liquid, liquid)
    yield from move('Pour base', 0, -8, 18, -90, 2.6)
    yield hud('Check base poured', case.cut)
    for i in range(5):
        for arc, z in enumerate((14, 11, 8, 5, 2, -1, 6, 14)):
            yield from move(f'Knife {i+1}-{arc+1}', -28.5+3*min(i,3), -19, z)
    yield hud('Check knife', case.pieces)
    yield from move('Add petals', 0, -4, 18, -90, 1.4)
    yield hud('Check petals', case.crush)
    for i in range(5):
        for arc, z in enumerate((24, 19, 15, 11, 8, 24)):
            yield from move(f'Pestle {i+1}-{arc+1}', 24, -9, z)
    yield hud('Check mortar', case.meal)
    yield from move('Add flour', 0, -4, 18, -90, 1.4)
    yield hud('Check mixture', 'Circle inside liquid')
    # 7.2 degrees is inside the model's maximum single update at 180 Hz.
    # Keep 15 samples of margin past the second complete revolution.
    for i in range(116):
        angle = i * math.tau / 50
        # Place the ladle bowl at Z=6, halfway through the 2..10 scoop range.
        # Serial OpenVR queries after every point can turn two circles
        # into a 28-second boil. Keep the trajectory, sample every 36
        # degrees, and inspect the accumulated winding after one turn.
        yield from move(f'Stir {i:02}', 6*math.cos(angle), 6*math.sin(angle)-5, 19,
                        observe=i % 5 == 0)
        if i == 50:
            yield hud('First full circle', '/2 turns')
    yield from move('Dip', 0, -5, 19, 0, .6)
    yield hud('Check ladle', 'Tip ladle into a funnel')
    # The filter is active from about 1 to 3 seconds after tipping.
    # Polling for lease expiry first can leave the HUD already at Bottled.
    route = (pause('Wait for funnel transfer', 1350),
             hud('Check route', 'Distilling' if distil else 'Straining'))
    yield from move('Drain', 24 if distil else -24, 26, 28, -90, 1.6, before_release=route)
    yield from move('Settle', 5, -12, 25, 0, 5.8 if distil else 2.2)
    yield hud('Check bottle', case.title)
    yield from inspect_result(False, left_handed)
    yield from gesture(False, False)
    yield from gesture(False, True, 'Bottled')
    if case.selections:
        yield hud('Check bottle hand', 'Left trigger to take' if left_handed else 'Right trigger to take')
    if left_handed and formula == 'stamina':
        yield from cancel_bottle_reset(case)
    yield from move('Take potion', 5, -12, 25, 0, 1.35, take=True,
                    before_release=hold_preview('bottle', True) if case.selections else ())
    yield from received(case.cost, case.products, case.expected)
    yield closed('Apothecary closed')


def enter_desktop(forge, label):
    yield key(label, 66 if forge else 65)
    yield step('World ' + label, 'inspect', {'kind': 'scene'}, equals('playerLoaded', True))


def leave_desktop(forge, label):
    yield key(label, 66 if forge else 65)
    yield step('Release ' + label, 'input', {'device': 'keyboard', 'action': 'status'})
    yield closed('Hidden ' + label)


def checkpoint(save):
    action = 'save_game' if save else 'load_game'
    request = {'action': action, 'scope': 'owned-disposable-profile', 'saveTag': 'tic-progress'}
    if save:
        checks = [equals('save.completed', True), equals('save.ownedByAttempt', True),
                  equals('save.cell.formId', '0x00032AE7')]
    else:
        checks = [equals('lifecycle.worldReady', True), equals('lifecycle.pidChanged', False),
                  equals('lifecycle.generationChanged', True),
                  equals('lifecycle.destinationCell.formId', '0x00032AE7')]
    return step(action, 'platform', {'operation': 'input.perform', 'request': request},
                *checks, timeout=60 if save else 120)


def desktop_save(formula='health'):
    case = BrewCase(formula, False)
    yield from enter_desktop(True, 'Forge before save')
    yield key('Select sword', 18, 380)
    yield hud('Initial target', 'Iron sword')
    yield key('Move to fire', 30, 1420)
    yield key('Rotate on coals', 57, 2270)
    yield key('Back to anvil', 32, 1420)
    yield key('Strike', 'mouseLeft', 590)
    yield hud('Hit landed', 'Rhythm 0/1')
    yield from leave_desktop(True, 'Leave forge')
    yield from enter_desktop(False, 'Potion before save')
    yield from case.select_desktop()
    yield key('Tilt jug', 'mouseLeft', 2450)
    if case.selections:
        yield key('Try changing a filled jug', 18, 360)
    yield hud('Ready to slice', case.cut)
    yield from leave_desktop(False, 'Leave potion')
    yield checkpoint(True)
    yield from enter_desktop(True, 'Forge after save')
    yield key('Switch back to dagger', 18, 380)
    yield hud('Target changed', 'Iron dagger')
    yield from leave_desktop(True, 'Leave before load')
    yield from enter_desktop(False, 'Discard after save')
    yield button('Hold Block', 'mouseRight', True)
    yield key('Hold both attacks', 'mouseLeft', 2420)
    yield button('Release Block', 'mouseRight', False)
    yield closed('Discard closed station')
    yield from enter_desktop(False, 'Check discard')
    yield hud('Back to empty pot', 'Water')
    yield from leave_desktop(False, 'Leave empty pot')
    yield checkpoint(False)
    yield from enter_desktop(True, 'Resume forge')
    yield hud('Target restored', 'Iron sword')
    yield hud('Hit restored', 'Rhythm 0/1')
    yield from leave_desktop(True, 'Leave resumed forge')
    yield from enter_desktop(False, 'Resume potion')
    yield hud('Base restored', case.cut)
    yield from leave_desktop(False, 'Leave resumed potion')
    yield key('Move outside station', 17, 430)
    yield step('Observe movement', 'inspect', {'kind': 'scene'}, equals('playerLoaded', True))


def button(label, code, down):
    return step(label, 'input', {'action': 'down' if down else 'up', 'device': 'keyboard',
                                 'key': code, 'owner': {'$state':'id'}})


def forge_desktop(practice=False, sword=False):
    ingredients = {'5ACE4': 2 if sword else 1, '800E4': 1}
    products = ['1397E', '12EB7']
    if practice:
        yield from supply({'5ACE4': 1}, products)
        yield quantity('800E4', 0, label='Missing strip')
    else:
        yield from supply(ingredients, products)
    yield from enter_desktop(True, 'Open forge')
    yield hud('Check dagger', 'Iron dagger')
    if sword:
        yield key('Choose sword', 18, 300)
        yield hud('Check sword', 'Iron sword')
    # Cross well into the far zone before the last two blows on each face.
    # Six 80 ms taps under Core could stop at Y=6.3, leaving just one
    # off-beat and one timed strike on tip B (97% of the required work).
    pattern = (2, 2, 1, 2, 1, 2, 2) if sword else (1, 1, 1, 1, 1)
    present, slide, hit = (435, 105, 355) if sword else (380, 170, 435)
    yield key('Go left', 30, 1420)
    yield pause('Wait at the fire', 5500 if sword else 3800)
    yield key('Bring to centre', 32, 1420)
    yield key('Present heel', 17, present)
    yield hud('Hot', 'Face A')
    for face in ('A','B'):
        if face == 'B':
            yield key('Centre length', 17, present)
            yield key('Move back to coals', 30, 1420)
            yield pause('Reheat before turning', 4900 if sword else 2400)
            yield key('Return to anvil', 32, 1420)
            yield key('Present tip', 31, present)
            yield button('Hold block', 'mouseRight', True)
            yield key('Turn stock', 57, 350)
            yield button('Release block', 'mouseRight', False)
            yield hud('Flip observed', 'Face B')
        for i, count in enumerate(pattern):
            if i:
                yield key(f'Slide {face} {i}', 31 if face == 'A' else 17, slide)
            if count == 2:
                yield key(f'First pass {face} {i}', 'mouseLeft', hit)
            yield key(f'Blow {face} {i}', 'mouseLeft', hit)
            coverage = 'Near 100% / Mid 100% / Tip 100%' if i == len(pattern) - 1 else 'Face ' + face
            yield hud(f'After blow {face} {i}', coverage)
    yield key('Recenter stock', 31, present)
    yield key('Return to fire', 30, 1420)
    yield pause('Final heat', 3100 if sword else 2900)
    yield hud('Heat before bath', 'Face B')
    yield key('Go to bath', 32, 2880)
    for i in range(22):
        yield step(f'Observe bath {i}', 'inspect', {'kind': 'scene'}, equals('playerLoaded', True))
    yield hud('Quenched', 'Quenched')
    yield from leave_desktop(True, 'Close finished forge')
    yield from enter_desktop(True, 'Reopen finished forge')
    yield hud('Blade restored', 'Quenched')
    if practice:
        yield hud('Cost before refusal', 'Need 1 x Leather strips')
        yield key('Try without strip', 'mouseLeft', 1400)
        yield hud('Still ready', 'Quenched')
        for form, count in [('5ACE4', 1), ('800E4', 0), ('1397E', 0), ('12EB7', 0)]:
            yield quantity(form, count, label='Refused')
        yield quantity('800E4', 1, supply=True)
        yield button('Short tap', 'mouseLeft', True)
        yield from hold_preview('cancelled take', True, 'Iron ingot + Leather strips')
        yield button('Release before payment', 'mouseLeft', False)
        yield hud('After short tap', 'Attack to take')
        yield key('Choose practice', 'mouseRight', 1360)
        for form, count in [('5ACE4', 1), ('800E4', 1), ('1397E', 0), ('12EB7', 0)]:
            yield quantity(form, count, label='Practice')
        yield closed('Practice closed')
        yield from enter_desktop(True, 'Fresh forge')
        yield hud('New metal', 'Rhythm 0/0')
        yield from leave_desktop(True, 'Leave practice')
    else:
        yield key('Confirm weapon', 'mouseLeft', 1380)
        yield from received(ingredients, products, products[int(sword)])
        yield closed('Check station closed')


def aim(name, x, y, z):
    # Face a point in station space. The core QASmoke fixture starts at a
    # known heading and eye height. Keep the ordinary first-person camera.
    pitch = math.atan2(50.5 - z, math.hypot(80 + y, x))
    yaw = 4.5416150093 + math.atan2(x, 80 + y)
    # Apply both angles in the same DevBench request. A Papyrus SetAngle
    # changed heading but lost pitch in this fixture. Read the resulting
    # actor rotation separately. No command writes the player's position.
    directions = [('z', yaw), ('x', pitch)]
    turns = [{'tool': 'console', 'args': {'action': 'exec',
              'command': f'player.setangle {axis} {math.degrees(angle):.6f}'}}
             for axis, angle in directions]
    return step(name, 'scenario', {'action': 'run', 'steps': turns},
                equals('ok', True), equals('stepsRun', 2))


def player_pose(name):
    return step(name, 'inspect', {'kind': 'refs', 'formId': '0x00000014'}, equals('count', 1))


def read_view(name):
    return step(name, 'camera', {'action': 'get'}, equals('freeCam', False),
                equals('pov', 'first'))


def brew_desktop(distil=False, formula='health'):
    missing_wine = formula == 'magicka'
    case = BrewCase(formula, distil, alternate=missing_wine)
    yield from supply(case.ingredients if missing_wine else case.cost, case.products)
    if missing_wine:
        yield quantity('3133C', 0, label='Initial')
        yield quantity('C5348', 0, label='Initial')
    yield from enter_desktop(False, 'Open apothecary')
    yield from case.select_desktop()
    if missing_wine:
        yield hud('Missing before pouring', 'Need Wine')
    yield key('Pour base','mouseLeft',2375)
    yield hud('Verify full pot',case.cut)
    yield read_view('Get initial camera')
    for axis in 'XYZ':
        yield step('Initial angle '+axis, 'papyrus', {'action':'call', 'script':'ObjectReference',
                   'function':'GetAngle'+axis, 'self':{'form':'0x00000014'}, 'args':[]},
                   equals('called', True))
    yield player_pose('Initial pose')
    for i in range(4):
        yield aim('Aim at flower '+str(i), -28.5+i*3, -9, 2)
        yield player_pose('Verify flower view '+str(i))
        yield read_view('Camera for cut '+str(i))
        yield key('Cut flower '+str(i),'mouseLeft',282)
        yield player_pose('Check actor after cut '+str(i))
        yield step('Check workshop after cut '+str(i),'gfx',
                   {'menu':'HUD Menu','op':'get','path':INFO+'_visible'},equals('value',True))
        yield hud('Check cutting '+str(i),f'{i+1}/4' if i != 3 else case.pieces)
    yield aim('Move bowl to pot',0,0,12)
    yield player_pose('Verify petal bowl')
    yield key('Pour petals','mouseLeft',1160)
    yield hud('Check petals',case.crush)
    yield aim('Move to mortar',24,-9,3)
    yield player_pose('Verify mortar view')
    for i in range(4):
        yield key('Pound wheat '+str(i),'mouseLeft',436)
        yield player_pose('Check actor after pound '+str(i))
        yield hud('Check pounding '+str(i),f'{i+1}/4' if i != 3 else case.meal)
    yield aim('Tip mortar into pot',0,0,12)
    yield player_pose('Verify flour bowl')
    yield key('Pour flour','mouseLeft',1200)
    yield hud('Check infusion','circle in pot')
    yield aim('Begin swirl',7,0,10)
    hold = button('Lower ladle', 'mouseLeft', True)
    # DevBench releases a held button after five seconds by default.
    hold['args']['maxHoldMs'] = 30000
    yield hold
    # A view change can reach the model in one tick. Stay below the angular
    # discontinuity guard even at 180 Hz, with eight extra samples for the seam.
    for i in range(1, 117):
        a = math.tau*i/54
        yield aim('Swirl '+str(i),7*math.cos(a),7*math.sin(a),10)
        if i % 29 == 0 and i < 116:
            yield player_pose('Verify swirl '+str(i))
            yield read_view('Camera during swirl '+str(i))
            yield hud('Check swirl '+str(i), 'turns')
    yield button('Lift ladle', 'mouseLeft', False)
    yield aim('Over the pot',0,0,10)
    yield key('Scoop','mouseLeft',465)
    yield hud('Check ladle','Aim at funnel')
    if distil:
        yield aim('To still', 24, 13, 16)
        yield player_pose('Verify still view')
        yield key('Use still', 'mouseLeft', 1350)
        yield hud('Check active receiver', 'Distilling')
        yield pause('Let the still run', 5600)
        yield hud('Check distilled vial', 'Bottled')
    else:
        yield aim('To sieve', -24, 13, 16)
        yield player_pose('Verify sieve view')
        yield key('Use filter', 'mouseLeft', 3450)
        yield hud('Check filtered vial', 'Bottled')
    yield read_view('Check regular camera')
    yield from leave_desktop(False, 'Close finished pot')
    yield from enter_desktop(False, 'Reopen finished pot')
    yield hud('Potion restored', case.title)
    if missing_wine:
        yield hud('Missing wine', 'Need Wine')
        yield key('Try taking without wine', 'mouseLeft', 1380)
        yield hud('Retained without wine', case.title)
        for form in case.ingredients:
            yield quantity(form, 1, label='Retained')
        for form in case.products:
            yield quantity(form, 0, label='Refused')
        yield quantity(case.liquid, 1, supply=True)
        yield button('Hold after wine delivery', 'mouseLeft', True)
        yield from hold_preview('wine retry', True, 'Wine + Red mountain flower + Briar heart')
        yield button('Release after wine delivery', 'mouseLeft', False)
        yield hud('Ready after wine delivery', 'Attack to take')
        yield quantity(case.liquid, 1, label='Retained')
    yield key('Take potion','mouseLeft',1380)
    yield from received(case.cost, case.products, case.expected)
    yield closed('Check apothecary closed')


def desktop_cycle():
    yield from forge_desktop(sword=True)
    yield from brew_desktop(distil=True)


def desktop_maintenance():
    """Keep the owned save ahead of any high-volume console traffic.

    se-magicka exercises the wine retry independently. Its stirring sequence
    can overflow DevBench's 256-event history before the save operation.
    """
    yield from forge_desktop(practice=True)
    yield from desktop_save('stamina')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('case', choices=('se', 'se-save', 'se-forge', 'se-brew', 'se-cycle', 'se-guard',
                                         'se-formula-save', 'se-magicka', 'se-stamina', 'se-workshop-save',
                                         'vr', 'vr-filter', 'vr-distil', 'vr-magicka', 'vr-stamina',
                                         'vr-gaps', 'vr-left', 'vr-workshop-magicka', 'vr-left-magicka',
                                         'vr-left-stamina'))
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--game-hand', choices=('left', 'right'),
                        help='Assert Skyrim VR controller mode before and after tool use')
    args = parser.parse_args()
    vr = args.case.startswith('vr')
    if args.game_hand and not vr:
        parser.error('--game-hand requires a VR scenario')
    cell = 'RealmLorkhan' if vr else 'QASmoke'
    steps = [step('Check test world', 'inspect', {'kind':'scene'}, equals('playerLoaded',True),
                  equals('cell.editorId',cell))]
    scenario = {'schemaVersion':1, 'name':'TIC workshop ' + args.case, 'cell':cell,
                'requireSaveCustody':True, 'steps':steps}
    if vr:
        scenario['startMode'] = 'new-game'
        steps.append(step('Verify tracking', 'input', {'device': 'vrTrackedSet', 'action': 'observe'},
                          *(equals('frame.' + device + '.valid', True) for device in ('hmd','left','right'))))
        if args.game_hand:
            steps.append(game_hand(args.game_hand, 'before'))
        if args.case == 'vr':
            steps.extend(vr_actions())
        elif args.case in ('vr-gaps', 'vr-workshop-magicka', 'vr-left-magicka'):
            left = args.case == 'vr-left-magicka'
            steps.extend(finish_weapon(sword=True, gaps=True, left_handed=left))
            if args.case != 'vr-gaps':
                steps.extend(finish_potion(distil=True, formula='magicka', left_handed=left))
        elif args.case == 'vr-left-stamina':
            steps.extend(finish_weapon(sword=True, left_handed=True))
            steps.extend(finish_potion(distil=False, formula='stamina', left_handed=True))
        elif args.case in ('vr-magicka', 'vr-stamina'):
            steps.extend(finish_potion(distil=args.case == 'vr-magicka', formula=args.case[3:]))
        else:
            alternate = args.case == 'vr-distil'
            left = args.case == 'vr-left'
            steps.extend(finish_weapon(sword=alternate, left_handed=left))
            steps.extend(finish_potion(distil=alternate, left_handed=left))
        steps.append(step('Release driver', 'driver', {'action':'release'}))
        if args.game_hand:
            steps.append(game_hand(args.game_hand, 'after'))
    else:
        steps.append(step('Confirm keyboard', 'input', {'action': 'capabilities'},
                          equals('capabilities.keyboard.ready', True),
                          {'path': 'capabilities.keyboard.actions', 'contains': 'tap'}))
        choices = {'se': desktop, 'se-save': desktop_save, 'se-forge': forge_desktop,
                   'se-brew': brew_desktop, 'se-cycle': desktop_cycle,
                   'se-guard': lambda: forge_desktop(practice=True),
                   'se-workshop-save': desktop_maintenance,
                   'se-formula-save': lambda: desktop_save('stamina'),
                   'se-magicka': lambda: brew_desktop(False, 'magicka'),
                   'se-stamina': lambda: brew_desktop(True, 'stamina')}
        steps.extend(choices[args.case]())
    if args.out.name.lower() == 'config.json':
        parser.error('Choose a new scenario file, separate from the runner config')
    with args.out.open('x', encoding='utf-8') as out:
        json.dump(scenario, out, indent=2)
        out.write('\n')


if __name__ == '__main__':
    main()
