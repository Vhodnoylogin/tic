"""Sample the owned game's client during selected Autotest steps, never the desktop."""
from argparse import ArgumentParser
from hashlib import sha256
import json
from pathlib import Path
import re
import subprocess
import time

OUTPUT = Path(__file__).resolve().parents[3] / 'target/test-frames'


def active(runtime, edition, image, digest):
    # No reliance on whichever game window happens to be in front.
    candidates = []
    for path in (runtime / 'runs').glob('*/state.json'):
        try:
            state = json.loads(path.read_bytes())
        except (ValueError, OSError):
            continue
        if state.get('done') or state.get('restored') or not state.get('phase', '').startswith('scenario:'):
            continue
        config = state['configuration']
        if (state['gameEdition'] != edition or state['id'] != path.parent.name
                or state['scenarioHash'] != digest or Path(config['runtime']) != runtime
                or 'test_TIC_Workshop_' + edition.upper() not in config['required_mods']):
            continue
        game = state['game']
        if (Path(game['path']) != image or type(game['pid']) is not int or not 0 < game['pid'] < 2**32
                or type(game['birth']) is not int or game['birth'] <= 0):
            raise ValueError('Different game image')
        step = state.get('activeScenarioStep') or {}
        index = step.get('index')
        if type(index) is not int or index < 0:
            continue
        candidates.append((state['id'], game['pid'], game['birth'], index))
    if len(candidates) > 1:
        raise ValueError('Ambiguous active run')
    return candidates[0] if candidates else None


def birth_time(pid, image):
    """Match the executable and the probe's FILETIME on one read-only handle."""
    import ctypes as c
    from ctypes import wintypes as w

    api = c.WinDLL('kernel32', use_last_error=True)
    api.OpenProcess.argtypes = [w.DWORD, w.BOOL, w.DWORD]
    api.OpenProcess.restype = w.HANDLE
    api.CloseHandle.argtypes = [w.HANDLE]
    api.GetProcessTimes.argtypes = [w.HANDLE] + [c.POINTER(w.FILETIME)]*4
    api.QueryFullProcessImageNameW.argtypes = [w.HANDLE, w.DWORD, w.LPWSTR, c.POINTER(w.DWORD)]
    handle = api.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not handle:
        raise c.WinError(c.get_last_error())
    try:
        created, exit_time, kernel, user = (w.FILETIME() for _ in range(4))
        if not api.GetProcessTimes(handle, c.byref(created), c.byref(exit_time), c.byref(kernel), c.byref(user)):
            raise c.WinError(c.get_last_error())
        path = c.create_unicode_buffer(32768)
        capacity = w.DWORD(len(path))
        if not api.QueryFullProcessImageNameW(handle, 0, path, c.byref(capacity)):
            raise c.WinError(c.get_last_error())
        if Path(path.value).resolve(strict=True) != image:
            raise ValueError('Different running executable')
        return (created.dwHighDateTime << 32) | created.dwLowDateTime
    finally:
        api.CloseHandle(handle)


def probe(pid, created, index, serial):
    folder = OUTPUT / f'{int(pid)}-{created}'
    if folder.resolve() != folder:
        raise ValueError('Unexpected frame output')
    folder.mkdir(parents=True, exist_ok=serial > 0)
    base = folder / f'shot-{serial:02}'
    with base.with_suffix('.request').open('x', encoding='ascii') as request:
        request.write(str(index))
    result = base.with_suffix('.result')
    for _ in range(35):
        time.sleep(.08)
        if result.is_file() and result.stat().st_size:
            break
    else:
        raise TimeoutError('No response from the optional QASmoke frame probe')
    status, owner, width, height, stride, pixel_format, _tick = result.read_text(encoding='ascii').split()
    if int(owner) != pid or status != 'ok':
        raise ValueError(f'Unusable sample {status}')
    width, height, stride, pixel_format = map(int, (width, height, stride, pixel_format))
    if (width <= 0 or height <= 0 or width * 4 != stride or base.with_suffix('.raw').stat().st_size != stride * height
            or pixel_format not in (28, 29, 87, 91)):
        raise ValueError('Unexpected back buffer')
    return base.with_suffix('.raw'), f'{width}x{height}', 'rgba' if pixel_format in (28, 29) else 'bgra'


def window(tool, job, image, pid, created, index, size):
    for attempt in range(2):
        folder = job / f'window-{index}-{attempt}'
        if folder.exists() or folder.resolve() != folder:
            raise ValueError('Unowned window output')
        process = subprocess.run([str(tool), '--pid', str(pid), '--image', str(image), '--out', str(folder),
                                  '--size', size, '--duration-ms', '1800', '--max-frames', '1'],
                                 capture_output=True, timeout=12, creationflags=subprocess.CREATE_NO_WINDOW)
        if not process.returncode:
            break
        actual = re.search(rb'Window content size differs from --size: ([0-9]+x[0-9]+)', process.stderr)
        if not actual or attempt:
            raise ValueError('No usable game window')
        size = actual[1].decode('ascii')
    data = json.loads((folder / 'capture.json').read_bytes())
    raw = folder / 'frames.bgra'
    if (data['status'] != 'completed' or data['pid'] != pid or Path(data['processImage']) != image
            or abs(data['processCreationTimeFiletime'] - created) > 64 or len(data['frames']) != 1
            or data['rowStrideBytes'] != data['crop']['width'] * 4
            or raw.stat().st_size != data['crop']['height'] * data['rowStrideBytes']):
        raise ValueError('Different process or incomplete frame')
    return raw, size, 'bgra'


def has_picture(pixels, size):
    """Reject flat client areas even if the frame border or alpha channel changes."""
    width, height = map(int, size.split('x'))
    if width < 4 or height < 4 or len(pixels) != width * height * 4:
        raise ValueError('Incorrect packed frame dimensions')
    # The monochrome interior of a blank WGC capture can be surrounded by
    # a real window frame. Ignore that border and the fourth byte in each pixel.
    left, right = width // 8, width - width // 8
    top, bottom = height // 8, height - height // 8
    first = 4 * (top*width + left)
    for y in range(top, bottom):
        begin, end = 4 * (y*width + left), 4 * (y*width + right)
        for channel in range(3):
            row = pixels[begin + channel:end:4]
            if row.count(pixels[first + channel]) != right - left:
                return True
    return False


def validate_intervals(intervals, steps, probe_mode, delays=()):
    if not intervals or (probe_mode and len(intervals) > 18):
        raise ValueError('Use at most 18 QASmoke requests per process')
    previous = -1
    for low, high in intervals:
        if not previous < low <= high < steps:
            raise ValueError('Expected ordered, disjoint intervals within the selected scenario')
        previous = high
    starts = {low for low, _ in intervals}
    offsets = {}
    for first, milliseconds in delays:
        if first not in starts or first in offsets or milliseconds < 0:
            raise ValueError('Expected one non-negative delay per selected interval start')
        offsets[first] = milliseconds
    return offsets


def watch(args):
    job, runtime, image = args.job.resolve(), args.runtime.resolve(), args.game.resolve(strict=True)
    scenario = (job / 'scenario.json').read_bytes()
    script = json.loads(scenario)
    name = script['name']
    delays = validate_intervals(args.interval, len(script['steps']), not args.window_frames, args.delay_ms)
    edition = {'skyrimse.exe': 'se', 'skyrimvr.exe': 'vr'}[image.name.lower()]
    if not name.startswith('TIC workshop ' + edition) or (edition == 'vr' and not args.window_frames):
        raise ValueError('Mismatched scenario or capture method')
    if args.window_frames and not args.window_frames.is_file():
        raise ValueError('Missing Skyrim Autotest window_frames tool')
    digest = sha256(scenario).hexdigest()
    receipt = job / 'managed.json'
    owner, serial, size = None, 0, '1920x1080'
    deadline = time.monotonic() + args.timeout
    for low, high in args.interval:
        while time.monotonic() < deadline:
            if receipt.exists() and receipt.stat().st_size:
                raise RuntimeError('Run ended before capture')
            live = active(runtime, edition, image, digest)
            if live and live[-1] >= low:
                break
            time.sleep(.14 if owner else .45)
        else:
            raise TimeoutError('No matching active run')
        if owner and live[:3] != owner:
            raise RuntimeError('Game changed during capture')
        owner = live[:3]
        run, pid, birth = owner
        delay = delays.get(low, 0)
        if delay and live[3] <= high:
            # Let the animation reach the selected phase. Never extend the
            # action or delay the game. Recheck ownership before sampling.
            if time.monotonic() + delay/1000 >= deadline:
                raise TimeoutError('Frame delay exceeds the remaining observation time')
            time.sleep(delay/1000)
        current = active(runtime, edition, image, digest)
        if not current or current[:3] != owner or not low <= current[3] <= high:
            print('Missed interval', low, high, flush=True)
            continue
        created = birth_time(pid, image)
        if abs(created - birth) > 64:
            raise RuntimeError('Different process start')
        if args.window_frames:
            raw, size, layout = window(args.window_frames, job, image, pid, created, low, size)
        else:
            raw, size, layout = probe(pid, created, current[3], serial)
        serial += 1
        after = active(runtime, edition, image, digest)
        if not after or after[:3] != owner or not current[3] <= after[3] <= high:
            print('Unconfirmed interval', low, high, flush=True)
            continue
        pixels = raw.read_bytes()
        if not has_picture(pixels, size):
            print('Blank client area', low, high, flush=True)
            continue
        with (job / f'frame-{low}.json').open('x', encoding='utf-8') as file:
            json.dump(dict(run=run, start=current[3], end=after[3], delayMs=delay, path=str(raw), size=size,
                           layout=layout, sha256=sha256(pixels).hexdigest()), file)
        print(run, current[3], after[3], layout, size, flush=True)


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--job', required=True, type=Path, help='Current scenario.json and managed.json directory')
    parser.add_argument('--runtime', required=True, type=Path)
    parser.add_argument('--game', required=True, type=Path, help='Exact SkyrimSE.exe or SkyrimVR.exe path')
    parser.add_argument('--window-frames', type=Path, help='Use Autotest window_frames.exe instead of TICFrameProbe')
    parser.add_argument('--interval', nargs=2, type=int, action='append', required=True, metavar=('FIRST', 'LAST'))
    parser.add_argument('--delay-ms', nargs=2, type=int, action='append', default=[], metavar=('FIRST', 'MS'),
                        help='Delay only this interval’s observation after reaching its first eligible step')
    # The installed 0.5.1 runner can itself wait 30 minutes for a queue slot.
    parser.add_argument('--timeout', type=float, default=2400,
                        help='Seconds for the queue, game startup and requested intervals combined (default 2400)')
    watch(parser.parse_args())
