"""Exercise file staging with disposable text fixtures, no MO2 executable or launch."""
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
import json
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
TOOL = ROOT / 'development/tools/stage_test_profile.py'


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
    contents.mkdir()
    before = {p:p.read_bytes() for p in template.rglob('*') if p.is_file()}
    output = home / ('TIC Workshop ' + edition)
    mod = contents / ('test_TIC_Workshop_' + edition)
    cmd = [sys.executable, '-B', str(TOOL), '--mo2', str(fixture), '--autotest', edition.lower()]

    def invoke(*options, ok=True):
        proc = subprocess.run([*cmd,*options], capture_output=True, text=True)
        assert (proc.returncode == 0) == ok, proc.stderr

    invoke('--trace')
    assert all(p.read_bytes()==data for p,data in before.items())
    assert not list(output.rglob('*.ess')) and not list(output.rglob('*.skse'))
    assert (output/'plugins.txt').read_bytes()==(template/'plugins.txt').read_bytes()
    assert (output/'modlist.txt').read_text(encoding='utf-8-sig').splitlines() == [
        '# order', '+'+mod.name, '+Test platform', '-Optional', '+Base']
    assert (mod/'SKSE/Plugins/TIC.ini').read_text().count('Trace=1')==1
    invoke()
    assert 'Trace=1' not in (mod/'SKSE/Plugins/TIC.ini').read_text()
    for key,digest in json.loads((mod/'TIC-manifest.json').read_text())['files'].items():
        assert key.startswith(('SKSE/', 'meshes/', 'textures/'))
        assert sha256((mod/key).read_bytes()).hexdigest()==digest

    settings = output / 'settings.ini'
    previous = settings.read_bytes()
    settings.write_text('[General]\nLocalSaves=false\nLocalSettings=true\n')
    invoke('--trace', ok=False)
    assert 'Trace=1' not in (mod/'SKSE/Plugins/TIC.ini').read_text()
    settings.write_bytes(previous)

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
    print(edition, 'profile, priority, isolation and duplicate checks passed')


if __name__=='__main__':
    for runtime in ('SE','VR'):
        with TemporaryDirectory(dir=ROOT / 'target') as temp:
            run(runtime,Path(temp))
