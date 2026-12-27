"""Build and verify the TIC MO2 archive without keeping a second install tree."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[2]
VERSION = '0.3.1-alpha'
# The baseline uses the same runtime layout. Keep it available for comparisons.
READABLE_VERSIONS = ('0.3.0-alpha', VERSION)
RUNTIMES = ['SkyrimSE 1.7.104', 'SkyrimVR 1.4.15']
MODELS = set('anvil billet billetvr forge tongs hammer trough spark guide gap apothecary water infusion '
             'ripple bubble stream leaves grain draught vial petals wheat flour flower0 flower1 '
             'flower2 flower3 jug knife herb pestle mash ladle full'.split())
for prefix in ('magicka_', 'stamina_'):
    MODELS.update(prefix + slot for slot in (
        'base infusion stream draught bubble flakes grain vial cut0 cut1 cut2 cut3 pieces '
        'whole ground jug dish meal full').split())
TEXTURES = set('antler brass briar clay coal coal_n elixir flat_n herb iron linen magicka marker mash mead '
               'metal metal_n red_petals stamina stone stone_n thorax water water_n wine wood wood_n'.split())
NOTICES = ('README.md', 'CommonLibSSE-NG-COPYING.txt', 'CommonLibSSE-NG-EXCEPTIONS.md',
           'OpenVR-LICENSE.txt', 'directxmath-LICENSE.txt', 'directxtk-LICENSE.txt',
           'fmt-LICENSE.txt', 'rapidcsv-LICENSE.txt', 'spdlog-LICENSE.txt')


def digest(data):
    return hashlib.sha256(data).hexdigest()


def collect(dll, assets):
    if not dll.is_file() or not (assets / 'meshes/TIC/billet.nif').is_file():
        raise SystemExit('Compile TIC and build its assets first.')
    source = json.loads((assets.parent / 'assets-manifest.json').read_text(encoding='utf-8'))
    missing = {f'meshes/TIC/{name}.nif' for name in MODELS} - source['files'].keys()
    if missing:
        raise SystemExit(f'Rebuild missing workshop models: {sorted(missing)}')
    models = {m['file']: m.get('root') for m in source['models']}
    if (models != {f'meshes/TIC/{name}.nif': 'BSFadeNode' for name in MODELS} or
            set(models) != {name for name in source['files'] if name.endswith('.nif')}):
        raise SystemExit('Rebuild workshop assets with the current BSFadeNode generator.')
    files = {}
    for name, expected in source['files'].items():
        if not re.fullmatch(r'(?:meshes/TIC/\w+\.nif|textures/TIC/\w+\.dds)', name, re.ASCII):
            raise SystemExit(f'Unexpected runtime asset path: {name}')
        path = (assets / name).resolve()
        if not path.is_relative_to(assets.resolve()):
            raise SystemExit(f'Asset outside the build output: {name}')
        data = path.read_bytes()
        if digest(data) != expected:
            raise SystemExit(f'Unexpected asset contents: {name}')
        files[name] = data
    main = ROOT / 'development/src/main'
    files['SKSE/Plugins/TIC.dll'] = dll.read_bytes()
    files['SKSE/Plugins/TIC.ini'] = (main / 'config/TIC.ini').read_bytes()
    files['LICENSE'] = (ROOT / 'LICENSE').read_bytes()
    for guide in ('README.md', 'README.ru.md'):
        files[guide] = (main / guide).read_bytes()
    for name in NOTICES:
        files['third-party/' + name] = (ROOT / 'development/docs/third-party' / name).read_bytes()
    if len(files) != len(set(path.casefold() for path in files)) or not all(files.values()):
        raise SystemExit('Empty file or conflicting names in the install tree.')
    manifest = {'version': VERSION, 'runtimes': RUNTIMES,
                'files': {name: digest(files[name]) for name in sorted(files)}}
    files['TIC-manifest.json'] = (json.dumps(manifest, indent=2) + '\n').encode()
    return files


def read_package(path):
    """Read only recognized TIC files. Validate the entire archive before staging."""
    if not path.is_file():
        raise SystemExit('Run package.py first or supply a TIC ZIP with --archive.')
    required = {'SKSE/Plugins/TIC.ini', 'SKSE/Plugins/TIC.dll', 'README.md', 'README.ru.md', 'LICENSE'}
    required.update(f'meshes/TIC/{name}.nif' for name in MODELS)
    required.update(f'textures/TIC/{name}.dds' for name in TEXTURES)
    required.update('third-party/' + name for name in NOTICES)
    with zipfile.ZipFile(path) as source:
        names = source.namelist()
        if len(set(name.casefold() for name in names)) != len(names) or 'TIC-manifest.json' not in names:
            raise SystemExit('Duplicate entries or missing manifest.')
        manifest = json.loads(source.read('TIC-manifest.json'))
        if manifest['version'] not in READABLE_VERSIONS or set(names) != set(manifest['files']) | {'TIC-manifest.json'}:
            raise SystemExit('Unexpected TIC version or unlisted files.')
        if manifest.get('runtimes') != RUNTIMES:
            raise SystemExit('Unexpected TIC runtime targets.')
        if manifest['files'].keys() != required:
            raise SystemExit('Unexpected TIC archive layout.')
        files = {}
        for name, expected in manifest['files'].items():
            data = source.read(name)
            if not data or digest(data) != expected:
                raise SystemExit(f'Unexpected file contents: {name}')
            files[name] = data
        return manifest, files


def package(files, destination):
    destination.mkdir(parents=True, exist_ok=True)
    archive = destination / f'TIC-{VERSION}-SE-VR.zip'
    with tempfile.TemporaryDirectory(dir=destination) as tmp:
        candidate = Path(tmp) / archive.name
        with zipfile.ZipFile(candidate, 'w') as out:
            for name in sorted(files):
                entry = zipfile.ZipInfo(name, (2026, 11, 2, 0, 0, 0))
                entry.compress_type = zipfile.ZIP_DEFLATED
                out.writestr(entry, files[name])
        manifest, checked = read_package(candidate)
        if manifest != json.loads(files['TIC-manifest.json']) or any(checked[n] != files[n] for n in checked):
            raise SystemExit('Archive readback failed.')
        candidate.replace(archive)
    return archive


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--dll', type=Path, default=ROOT / 'target/workshop/Release/TIC.dll')
    parser.add_argument('--assets', type=Path, default=ROOT / 'target/assets/Data')
    parser.add_argument('--out', type=Path, default=ROOT / 'target/release')
    args = parser.parse_args()
    files = collect(args.dll, args.assets)
    print(package(files, args.out))


if __name__ == '__main__':
    main()
