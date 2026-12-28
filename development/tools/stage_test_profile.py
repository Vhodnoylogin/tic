"""Prepare a dedicated profile in an existing test instance with MO2 closed.

The caller owns the setup slot. This script does not run MO2 or the game.
"""
from pathlib import Path
import argparse
import configparser
import hashlib
import json
import shutil

from package import VERSION, read_package

ROOT = Path(__file__).resolve().parents[2]
MOD = 'TIC - Trully Immersive Craft Alpha'
PROFILE = 'TIC Alpha'
AUTOTEST_MARKER = 'Dedicated TIC workshop test profile.'


def check_local_profile(profile):
    # MO2 reads these flags from [General]. Reject duplicate keys and
    # inherited defaults in a modified test profile.
    settings = configparser.ConfigParser(interpolation=None)
    try:
        settings.read_string((profile / 'settings.ini').read_text(encoding='utf-8-sig'))
    except configparser.Error as error:
        raise SystemExit('Invalid or ambiguous test profile settings.') from error
    if any(key.lower() in settings.defaults() or settings.get('General', key, fallback='') != 'true'
           for key in ('LocalSaves', 'LocalSettings')):
        raise SystemExit('Use a test profile with local saves and settings.')


def create_autotest_profile(base, profile, marker, mod_name):
    # Only the top-level profile files are needed. Leave the original profile
    # and its saves untouched and keep all its input providers.
    lines = (base / 'modlist.txt').read_text(encoding='utf-8-sig').splitlines()
    if any(line.startswith(('+TIC ', '+test_TIC_')) for line in lines):
        raise SystemExit('Template already contains an enabled TIC build.')
    profile.mkdir()
    for source in base.iterdir():
        if source.is_file() and source.name != 'modlist.txt' and source.suffix.lower() not in ('.ess', '.skse'):
            shutil.copy2(source, profile / source.name)
    (profile / 'saves').mkdir()
    at = int(bool(lines and lines[0].startswith('#')))
    lines.insert(at, '+' + mod_name)
    (profile / 'modlist.txt').write_text('\n'.join(lines) + '\n', encoding='utf-8-sig')
    marker.write_text(AUTOTEST_MARKER + '\n', encoding='utf-8')


def game_hand_bytes(data, hand):
    """Prepare only the one changed byte before creating a profile."""
    if hand not in ('left', 'right'):
        raise ValueError('Unknown Skyrim hand')
    # Keep encoding, key spelling, whitespace, comments and all unrelated bytes.
    rows = data.splitlines(keepends=True)
    section, count, index = b'', 0, None
    for i, row in enumerate(rows):
        body = row.removeprefix(b'\xef\xbb\xbf').split(b';', 1)[0].strip().lower()
        if body.startswith(b'['):
            section = body
            count += int(section == b'[vrinput]')
        elif body.partition(b'=')[0].strip() == b'blefthandedmode':
            if (section != b'[vrinput]' or index is not None
                    or body.partition(b'=')[2].strip() not in (b'0', b'1')):
                raise SystemExit('Expected one boolean bLeftHandedMode in [VRInput].')
            index = i
    if count != 1 or index is None:
        raise SystemExit('Require one bLeftHandedMode in [VRInput].')
    line = rows[index]
    digit = len(line) - len(line.partition(b'=')[2].lstrip())
    rows[index] = line[:digit] + (b'1' if hand == 'left' else b'0') + line[digit+1:]
    return b''.join(rows)


def set_game_hand(profile, expected, updated):
    path = profile / 'SkyrimPrefs.ini'
    if (not path.is_file() or path.is_symlink() or path.stat().st_nlink != 1 or
            path.resolve() != profile.resolve() / path.name or path.read_bytes() != expected):
        raise SystemExit('Missing, linked or changed local SkyrimPrefs.ini.')
    if expected != updated:
        path.write_bytes(updated)
    if path.read_bytes() != updated:
        raise SystemExit('Could not verify the local game hand.')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--mo2', type=Path, required=True)
    parser.add_argument('--archive', type=Path, default=ROOT / f'target/release/TIC-{VERSION}-SE-VR.zip',
                        help='Install the verified local ZIP directly')
    parser.add_argument('--base-profile')
    parser.add_argument('--autotest', choices=('se', 'vr'), help='Preserve the Skyrim Autotest base mod list')
    parser.add_argument('--trace', action='store_true', help='Enable pose and progress logs in the test copy')
    parser.add_argument('--left-handed', action='store_true', help='Mirror tool use in the VR Autotest profile')
    parser.add_argument('--game-hand', choices=('left', 'right'),
                        help='Set Skyrim VR handedness independently of the TIC tool hand in the local test profile')
    args = parser.parse_args()
    if (args.left_handed or args.game_hand) and args.autotest != 'vr':
        parser.error('--left-handed and --game-hand require --autotest vr')
    if not (args.mo2 / 'profiles').is_dir() or not (args.mo2 / 'mods').is_dir():
        raise SystemExit('Select an existing MO2 test instance.')
    edition = args.autotest.upper() if args.autotest else ''
    template = args.base_profile or ('Skyrim Autotest ' + edition if edition else 'SE-Testing')
    if Path(template).name != template or template in ('.', '..'):
        raise SystemExit('Choose a template by profile name.')
    base = args.mo2 / 'profiles' / template
    mod_name = 'test_TIC_Workshop_' + edition if edition else MOD
    profile_name = 'TIC Workshop ' + edition if edition else PROFILE
    mod = args.mo2 / 'mods' / mod_name
    profile = args.mo2 / 'profiles' / profile_name
    if profile.resolve() == base.resolve():
        raise SystemExit('Select a separate template profile.')
    if any(p.is_symlink() or p.resolve() != p.parent.resolve() / p.name for p in (profile, mod)):
        raise SystemExit('A test output is linked outside the selected instance.')
    marker = profile / 'tic-owned-profile.txt'
    if profile.exists() and (not marker.is_file() or marker.is_symlink()
                             or (edition and marker.read_text(encoding='utf-8').strip() != AUTOTEST_MARKER)):
        raise SystemExit('Refusing to overwrite an existing unowned profile.')
    if mod.exists() and not (mod / 'TIC-manifest.json').is_file():
        raise SystemExit('Refusing to overwrite an existing unowned mod.')
    manifest, files = read_package(args.archive)
    if edition:
        files = {name: data for name, data in files.items()
                 if name.startswith(('SKSE/', 'meshes/', 'textures/'))}
    for name in [*files, 'meta.ini', 'TIC-manifest.json']:
        target = mod / name
        if (target.resolve() != mod.resolve() / name or target.is_symlink()
                or (target.exists() and (not target.is_file() or target.stat().st_nlink != 1))):
            raise SystemExit(f'Linked or unexpected test output: {name}')
    settings = 'SKSE/Plugins/TIC.ini'
    if args.left_handed:
        if files[settings].count(b'LeftHanded=0') != 1:
            raise SystemExit('No unique tool hand setting in TIC.ini')
        files[settings] = files[settings].replace(b'LeftHanded=0', b'LeftHanded=1')
    if args.trace:
        files[settings] += b'\r\n[Debug]\r\nTrace=1\r\n'
    if edition:
        if (args.mo2 / 'overwrite/SKSE/Plugins/TIC.dll').exists():
            raise SystemExit('A TIC.dll in overwrite would conflict with the test build.')
        candidate = profile if profile.exists() else base
        check_local_profile(candidate)
        lines = (candidate / 'modlist.txt').read_text(encoding='utf-8-sig').splitlines()
        enabled = [line[1:] for line in lines if line.startswith('+')]
        if any((args.mo2 / 'mods' / m / 'SKSE/Plugins/TIC.dll').is_file()
               for m in enabled if m != mod_name):
            raise SystemExit('Another enabled mod provides TIC.dll.')
        if profile.exists() and enabled.count(mod_name) != 1:
            raise SystemExit('Existing TIC profile does not enable the test mod exactly once.')
        if args.game_hand:
            prefs = candidate / 'SkyrimPrefs.ini'
            if not prefs.is_file() or prefs.is_symlink() or prefs.resolve() != candidate.resolve() / prefs.name:
                raise SystemExit('Expected a local SkyrimPrefs.ini in the test profile.')
            original = prefs.read_bytes()
            updated = game_hand_bytes(original, args.game_hand)
        if not profile.exists():
            create_autotest_profile(base, profile, marker, mod_name)
        if args.game_hand:
            set_game_hand(profile, original, updated)
    staged = {}
    for name, data in files.items():
        target = mod / name
        target.parent.mkdir(parents=True, exist_ok=True)
        if not target.exists() or target.read_bytes() != data:
            target.write_bytes(data)
        staged[name] = hashlib.sha256(target.read_bytes()).hexdigest()
        if staged[name] != hashlib.sha256(data).hexdigest():
            raise SystemExit(f'Test copy differs from intended bytes: {name}')
    (mod / 'meta.ini').write_text(f"[General]\nversion={manifest['version']}\ncategory=0\n", encoding='utf-8')
    (mod / 'TIC-manifest.json').write_text(json.dumps({**manifest, 'files':staged}, indent=2), encoding='utf-8')
    if not profile.exists():
        profile.mkdir()
        for name in ('Skyrim.ini', 'SkyrimPrefs.ini', 'SkyrimCustom.ini', 'archives.txt', 'settings.ini'):
            source = base / name
            if source.is_file():
                shutil.copy2(source, profile / name)
        prefs = configparser.ConfigParser(interpolation=None, strict=False)
        prefs.optionxform = str
        prefs.read(profile / 'SkyrimPrefs.ini', encoding='utf-8-sig')
        if not prefs.has_section('Display'):
            prefs.add_section('Display')
        for key, value in {'bFull Screen': '0', 'bBorderless': '0', 'iSize W': '1280', 'iSize H': '720'}.items():
            prefs.set('Display', key, value)
        if not prefs.has_section('Main'):
            prefs.add_section('Main')
        prefs.set('Main', 'bGamepadEnable', '0')
        with (profile / 'SkyrimPrefs.ini').open('w', encoding='utf-8') as out:
            prefs.write(out, space_around_delimiters=False)
        (profile / 'modlist.txt').write_text(
            '# TIC isolated alpha test\n+Skyrim Script Extender (SKSE64)\n+Address Library for SKSE Plugins\n+' + MOD + '\n', encoding='utf-8')
        (profile / 'plugins.txt').write_text('# TIC has no ESP\n', encoding='utf-8')
        (profile / 'loadorder.txt').write_text('', encoding='utf-8')
        (profile / 'saves').mkdir()
        marker.write_text('Dedicated TIC alpha development profile. No personal saves copied.\n', encoding='utf-8')
    print(mod)
    print(profile)


if __name__ == '__main__':
    main()
