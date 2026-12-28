"""Exercise file staging with disposable text fixtures, no MO2 executable or launch."""
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile
import json
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
TOOL = ROOT / 'development/tools/stage_test_profile.py'
sys.path.insert(0, str(TOOL.parent))
from package import VERSION

ARCHIVE = ROOT / 'target/release' / f'TIC-{VERSION}-SE-VR.zip'


def run(edition, fixture):
    home = fixture / 'profiles'
    template = home / ('Skyrim Autotest ' + edition)
    contents = fixture / 'mods'
    (template / 'saves').mkdir(parents=True)
    (template / 'settings.ini').write_text('[General]\nLocalSaves=true\nLocalSettings=true\n')
    (template / 'saves/template.ess').write_bytes(b'fixture')
    (template / 'template.skse').write_bytes(b'fixture')
    (template / 'modlist.txt').write_text('# order\n+Test platform\n-Optional\n+Base\n')
    (template / 'plugins.txt').write_text('*Fixture.esm\n')
    game_prefs = (b'\xef\xbb\xbf[VRInput]\r\n  bLeftHandedMode = 0 ; keep this\r\n'
                  b'[Display]\r\nbOther=0\r\n; bLeftHandedMode=1\r\n')
    (template / 'SkyrimPrefs.ini').write_bytes(game_prefs)
    contents.mkdir()
    before = {p:p.read_bytes() for p in template.rglob('*') if p.is_file()}
    output = home / ('TIC Workshop ' + edition)
    mod = contents / ('test_TIC_Workshop_' + edition)
    cmd = [sys.executable, '-B', str(TOOL), '--mo2', str(fixture), '--autotest', edition.lower()]

    def invoke(*options, ok=True):
        proc = subprocess.run([*cmd,*options], capture_output=True, text=True)
        assert (proc.returncode == 0) == ok, proc.stderr
        return proc

    if edition == 'VR':
        # Invalid hand settings must not leave a half-created profile with no mod.
        prefs = template / 'SkyrimPrefs.ini'
        prefs.write_bytes(b'[VRInput]\r\nbLeftHandedMode=0\r\nbLeftHandedMode=1\r\n')
        invoke('--game-hand', 'left', ok=False)
        assert not output.exists() and not mod.exists()
        prefs.write_bytes(game_prefs)

    # A damaged archive or undeclared payload must fail before profile creation.
    broken = fixture / 'invalid.zip'
    with ZipFile(ARCHIVE) as source:
        files = {name: source.read(name) for name in source.namelist()}
    def metadata(**overrides):
        manifest = json.loads(files['TIC-manifest.json'])
        return {'TIC-manifest.json': json.dumps({**manifest, **overrides}).encode()}

    for changes, error in ((metadata(runtimes=['SkyrimSE 1.7.104']), 'runtime targets'),
                           (metadata(version='9.9.9-alpha'), 'Unexpected TIC version'),
                           ({'SKSE/Plugins/TIC.ini': b'changed'}, 'Unexpected file contents'),
                           ({'extra.txt': b'unlisted'}, 'unlisted files'),
                           ({'SKSE/Plugins/tic.ini': b'other case'}, 'Duplicate entries')):
        with ZipFile(broken, 'w') as archive:
            for name, data in {**files, **changes}.items():
                archive.writestr(name, data)
        proc = invoke('--archive', str(broken), ok=False)
        assert error in proc.stderr and not output.exists() and not mod.exists()
    # The manifest alone cannot establish completeness. A missing recipe
    # texture must be caught even if it is also omitted from the manifest.
    claimed = dict(files)
    manifest = json.loads(claimed['TIC-manifest.json'])
    del claimed['textures/TIC/wine.dds'], manifest['files']['textures/TIC/wine.dds']
    claimed['TIC-manifest.json'] = json.dumps(manifest).encode()
    with ZipFile(broken, 'w') as archive:
        for name, data in claimed.items():
            archive.writestr(name, data)
    proc = invoke('--archive', str(broken), ok=False)
    assert 'archive layout' in proc.stderr and not output.exists() and not mod.exists()
    broken.unlink()

    # This is a version-field fixture. Real retained archives use their own pinned SHA.
    retained = fixture / 'previous-format.zip'
    with ZipFile(retained, 'w') as archive:
        for name, data in {**files, **metadata(version='0.3.0-alpha')}.items():
            archive.writestr(name, data)
    invoke('--trace', '--archive', str(retained))
    assert 'version=0.3.0-alpha' in (mod / 'meta.ini').read_text().splitlines()
    assert json.loads((mod / 'TIC-manifest.json').read_bytes())['version'] == '0.3.0-alpha'
    invoke('--trace', '--archive', str(ARCHIVE))
    assert f'version={VERSION}' in (mod / 'meta.ini').read_text().splitlines()
    assert json.loads((mod / 'TIC-manifest.json').read_bytes())['version'] == VERSION

    def check_copy(digest, *options, ok=True):
        # This path must work without access to the build directory.
        command = [sys.executable, '-B', str(Path(__file__).with_name('CheckPackage.py')),
                   str(ARCHIVE), '--sha256', digest, '--staged', str(mod), *options]
        proc = subprocess.run(command, capture_output=True, text=True)
        assert (proc.returncode == 0) == ok, proc.stderr
        if ok:
            assert 'Matched 101 runtime files' in proc.stdout

    good = sha256(ARCHIVE.read_bytes()).hexdigest()
    check_copy(good.upper())
    check_copy('0'*64, ok=False)
    texture = mod / 'textures/TIC/wine.dds'
    texture.write_bytes(b'changed after staging')
    check_copy(good, ok=False)
    texture.write_bytes(files['textures/TIC/wine.dds'])
    assert all(p.read_bytes()==data for p,data in before.items())
    assert not list(output.rglob('*.ess')) and not list(output.rglob('*.skse'))
    assert (output/'plugins.txt').read_bytes()==(template/'plugins.txt').read_bytes()
    assert (output/'modlist.txt').read_text(encoding='utf-8-sig').splitlines() == [
        '# order', '+'+mod.name, '+Test platform', '-Optional', '+Base']
    assert (mod/'SKSE/Plugins/TIC.ini').read_text().count('Trace=1')==1
    if edition == 'VR':
        invoke('--trace', '--left-handed')
        check_copy(good, ok=False)
        check_copy(good, '--left-handed')
        assert 'LeftHanded=1' in (mod/'SKSE/Plugins/TIC.ini').read_text()
        # Skyrim's controller setting is independent from TIC's tool hand.
        prefs = output / 'SkyrimPrefs.ini'
        invoke('--left-handed', '--game-hand', 'left', '--trace')
        assert prefs.read_bytes() == game_prefs.replace(b'= 0', b'= 1')
        check_copy(good, '--left-handed')
        invoke('--game-hand', 'right', '--left-handed', '--trace')
        assert prefs.read_bytes() == game_prefs
        check_copy(good, '--left-handed')
        invoke('--game-hand', 'left', '--trace')
        assert prefs.read_bytes() == game_prefs.replace(b'= 0', b'= 1')
        check_copy(good)
        for bad in (b'[Other]\nbLeftHandedMode=1\n', b'[VRInput]\n', game_prefs * 2,
                    game_prefs + b'bLeftHandedMode=1\n', game_prefs.replace(b'= 0', b'= 2')):
            prefs.write_bytes(bad)
            invoke('--game-hand', 'left', ok=False)
            assert prefs.read_bytes() == bad
        prefs.write_bytes(game_prefs)
        try:
            shared_prefs = fixture / 'shared-prefs.ini'
            shared_prefs.hardlink_to(prefs)
        except PermissionError:
            print('VR prefs hardlink fixture unavailable')
        else:
            invoke('--game-hand', 'left', ok=False)
            assert shared_prefs.read_bytes() == game_prefs
            shared_prefs.unlink()
        invoke('--base-profile', output.name, '--game-hand', 'left', ok=False)
        assert prefs.read_bytes() == game_prefs
        assert all(p.read_bytes() == data for p, data in before.items())
    else:
        invoke('--game-hand', 'left', ok=False)
        invoke('--left-handed', ok=False)
        assert 'LeftHanded=0' in (mod/'SKSE/Plugins/TIC.ini').read_text()
    invoke()
    assert 'LeftHanded=0' in (mod/'SKSE/Plugins/TIC.ini').read_text()
    assert 'Trace=1' not in (mod/'SKSE/Plugins/TIC.ini').read_text()
    for key,digest in json.loads((mod/'TIC-manifest.json').read_text())['files'].items():
        assert key.startswith(('SKSE/', 'meshes/', 'textures/'))
        assert sha256((mod/key).read_bytes()).hexdigest()==digest
        assert (mod / key).read_bytes() == files[key]

    settings = output / 'settings.ini'
    previous = settings.read_bytes()
    for lines in ('[General]\nLocalSaves=false\nLocalSettings=true\n',
                  '[Other]\nLocalSaves=true\nLocalSettings=true\n',
                  '[General]\nLocalSaves=true\nLocalSettings=true\nLocalSaves=false\n',
                  '[DEFAULT]\nLocalSaves=true\n[General]\nLocalSettings=true\n'):
        settings.write_text(lines)
        invoke('--trace', ok=False)
        assert 'Trace=1' not in (mod/'SKSE/Plugins/TIC.ini').read_text()
    settings.write_bytes(previous)

    marker = output / 'tic-owned-profile.txt'
    previous = marker.read_bytes()
    marker.write_text('Other fixture')
    invoke('--trace', ok=False)
    assert marker.read_text() == 'Other fixture'
    assert 'Trace=1' not in (mod/'SKSE/Plugins/TIC.ini').read_text()
    marker.write_bytes(previous)

    shared = fixture / 'shared.ini'
    try:
        shared.hardlink_to(mod / 'SKSE/Plugins/TIC.ini')
    except PermissionError:
        print(edition, 'hardlink case skipped, fixture links are disabled in this environment')
    else:
        invoke('--trace', ok=False)
        assert 'Trace=1' not in shared.read_text()
        shared.unlink()
        print(edition, 'shared file left unchanged')

    conflict = contents / 'Base/SKSE/Plugins/TIC.dll'
    conflict.parent.mkdir(parents=True)
    conflict.write_bytes(b'duplicate')
    invoke('--trace', ok=False)
    assert conflict.read_bytes()==b'duplicate'
    assert 'Trace=1' not in (mod/'SKSE/Plugins/TIC.ini').read_text()
    print(edition, 'ZIP validation, profile, priority, isolation and duplicate checks passed')


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('Run without -O so staging checks are enabled')
    for runtime in ('SE','VR'):
        with TemporaryDirectory(dir=ROOT / 'target') as temp:
            run(runtime,Path(temp))
