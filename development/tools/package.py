"""Build the TIC install tree and atomically replace the verified MO2 archive."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[2]
VERSION = '0.2.0-alpha'
MODELS = set('anvil billet billetvr forge tongs hammer trough spark guide apothecary water infusion '
             'ripple bubble stream leaves grain draught vial petals wheat flour flower0 flower1 '
             'flower2 flower3 jug knife herb pestle mash ladle full'.split())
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
    manifest = {'version': VERSION, 'runtimes': ['SkyrimSE 1.7.104', 'SkyrimVR 1.4.15'],
                'files': {name: digest(files[name]) for name in sorted(files)}}
    files['TIC-manifest.json'] = (json.dumps(manifest, indent=2) + '\n').encode()
    return files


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
        with zipfile.ZipFile(candidate) as check:
            if check.namelist() != sorted(files) or any(check.read(n) != data for n, data in files.items()):
                raise SystemExit('Archive readback failed.')
        candidate.replace(archive)
    return archive


def stage(files):
    # Live test helpers consume only paths listed in this manifest.
    root = ROOT / 'target/package'
    for name, data in files.items():
        path = root / name
        if not path.resolve().is_relative_to(root.resolve()):
            raise SystemExit(f'Invalid local stage path: {name}')
        if path.is_file() and path.read_bytes() == data:
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
            candidate = Path(tmp) / path.name
            candidate.write_bytes(data)
            candidate.replace(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--dll', type=Path, default=ROOT / 'target/workshop/Release/TIC.dll')
    parser.add_argument('--assets', type=Path, default=ROOT / 'target/assets/Data')
    parser.add_argument('--out', type=Path, default=ROOT / 'target/release')
    args = parser.parse_args()
    files = collect(args.dll, args.assets)
    stage(files)
    print(package(files, args.out))


if __name__ == '__main__':
    main()
