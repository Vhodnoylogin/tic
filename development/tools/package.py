"""Package the compiled alpha and original assets. No game installation occurs."""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import zipfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--dll', type=Path, default=ROOT / 'target/alpha/Release/TIC.dll')
    parser.add_argument('--assets', type=Path, default=ROOT / 'target/assets/Data')
    args = parser.parse_args()
    if not args.dll.is_file() or not (args.assets / 'meshes/TIC/billet.nif').is_file():
        raise SystemExit('Compile TIC and build its assets first.')
    package = ROOT / 'target/package'
    package.mkdir(parents=True, exist_ok=True)
    shutil.copytree(args.assets, package, dirs_exist_ok=True)
    plugins = package / 'SKSE/Plugins'
    plugins.mkdir(parents=True, exist_ok=True)
    shutil.copy2(args.dll, plugins / 'TIC.dll')
    shutil.copy2(ROOT / 'development/src/main/config/TIC.ini', plugins / 'TIC.ini')
    for name in ('README.md', 'LICENSE', 'THIRD-PARTY.md'):
        if (ROOT / name).is_file():
            shutil.copy2(ROOT / name, package / name)
    files = sorted(p for p in package.rglob('*') if p.is_file())
    manifest = {'version': '0.1.0-alpha', 'runtime': 'SkyrimSE 1.7.104', 'files': {
        p.relative_to(package).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in files}}
    (package / 'TIC-manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    dist = ROOT / 'dist'
    dist.mkdir(exist_ok=True)
    archive = dist / 'TIC-0.1.0-alpha-SE-1.7.104.zip'
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as out:
        for file in sorted(p for p in package.rglob('*') if p.is_file()):
            entry = zipfile.ZipInfo(file.relative_to(package).as_posix(), (2026, 11, 2, 0, 0, 0))
            entry.compress_type = zipfile.ZIP_DEFLATED
            out.writestr(entry, file.read_bytes())
    print(archive)


if __name__ == '__main__':
    main()
