"""Stage a dedicated TIC-only MO2 profile. Existing profiles are never edited."""
from pathlib import Path
import argparse
import configparser
import shutil

ROOT = Path(__file__).resolve().parents[1]
MOD = 'TIC - Trully Immersive Craft Alpha'
PROFILE = 'TIC Alpha'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--mo2', type=Path, required=True)
    parser.add_argument('--base-profile', default='SE-Testing')
    args = parser.parse_args()
    mod = args.mo2 / 'mods' / MOD
    profile = args.mo2 / 'profiles' / PROFILE
    marker = profile / 'tic-owned-profile.txt'
    if profile.exists() and not marker.exists():
        raise SystemExit('Refusing to overwrite an existing unowned profile.')
    if mod.exists() and not (mod / 'TIC-manifest.json').exists():
        raise SystemExit('Refusing to overwrite an existing unowned mod.')
    package = ROOT / 'target/package'
    if not (package / 'TIC-manifest.json').is_file():
        raise SystemExit('Run package.py first.')
    shutil.copytree(package, mod, dirs_exist_ok=True)
    (mod / 'meta.ini').write_text('[General]\nversion=0.1.0-alpha\ncategory=0\n', encoding='utf-8')
    if not profile.exists():
        profile.mkdir()
        base = args.mo2 / 'profiles' / args.base_profile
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
