"""Verify a TIC ZIP and, optionally, runtime copies in dedicated test mods."""
from argparse import ArgumentParser
from hashlib import sha256
from pathlib import Path
import json
import struct
from zipfile import ZipFile


def verify(archive, assets_json, dll, staged=(), left_handed=False):
    if not __debug__:
        raise RuntimeError('Run without -O so package checks are enabled')
    root = Path(__file__).resolve().parents[3]
    assets = json.loads(assets_json.read_text(encoding="utf-8"))
    with ZipFile(archive) as z:
        assert z.testzip() is None
        names = z.namelist()
        manifest = json.loads(z.read('TIC-manifest.json'))
        assert len(set(n.lower() for n in names)) == len(names)
        assert set(names) == set(manifest['files']) | {'TIC-manifest.json'}
        assert manifest['runtimes'] == ['SkyrimSE 1.7.104', 'SkyrimVR 1.4.15']
        for name, expected in manifest['files'].items():
            assert not Path(name).is_absolute() and '..' not in Path(name).parts
            assert sha256(z.read(name)).hexdigest() == expected
        assert z.read('SKSE/Plugins/TIC.dll') == dll.read_bytes()
        ini = z.read('SKSE/Plugins/TIC.ini')
        assert ini == (root / 'development/src/main/config/TIC.ini').read_bytes() and b'Trace=1' not in ini
        assert {n for n in names if n.lower().endswith('.dll')} == {'SKSE/Plugins/TIC.dll'}
        assert z.read('LICENSE') == (root / 'LICENSE').read_bytes()
        assert z.read('LICENSE').startswith(b'MIT License')
        for guide in ('README.md', 'README.ru.md'):
            assert z.read(guide) == (root / 'development/src/main' / guide).read_bytes()
        notices = {n for n in names if n.startswith('third-party/')}
        assert len(notices) == 9 and 'third-party/README.md' in notices
        for n in notices:
            assert z.read(n) == (root / 'development/docs' / n).read_bytes()
        assert set(names) == set(assets['files']) | notices | {
            'LICENSE', 'README.md', 'README.ru.md', 'TIC-manifest.json',
            'SKSE/Plugins/TIC.ini', 'SKSE/Plugins/TIC.dll'}
        assert 'meshes/TIC/billet.nif' in names and 'textures/TIC/flat_n.dds' in names
        for name, digest in assets['files'].items():
            assert manifest['files'][name] == digest
        required = set('anvil billet billetvr forge tongs hammer trough spark guide gap apothecary water infusion '
                       'ripple bubble stream leaves grain draught vial petals wheat flour flower0 flower1 flower2 flower3 jug knife herb '
                       'pestle mash ladle full'.split())
        for prefix in ('magicka_', 'stamina_'):
            required.update(prefix + slot for slot in (
                'base infusion stream draught bubble flakes grain vial cut0 cut1 cut2 cut3 pieces '
                'whole ground jug dish meal full').split())
        models = {Path(m['file']).stem:m['shapes'] for m in assets['models']}
        assert required == models.keys()
        assert {'Filter', 'CopperStill', 'Condenser', 'Receivers', 'CupRims'} <= {
            shape['name'] for shape in models['apothecary']}
        fluids = ('water', 'wine', 'mead', 'elixir', 'magicka', 'stamina')
        assert len({manifest['files'][f'textures/TIC/{s}.dds'] for s in fluids}) == len(fluids)
        for stat, base, first, second in (('magicka', 'wine', 'red_petals', 'briar'),
                                          ('stamina', 'mead', 'thorax', 'antler')):
            for suffix, material in (('base', base), ('stream', base), ('jug', base),
                                     ('cut0', first), ('pieces', first), ('dish', first), ('flakes', first),
                                     ('whole', second), ('ground', second), ('meal', second), ('grain', second),
                                     ('infusion', stat), ('bubble', stat), ('full', stat),
                                     ('vial', stat), ('draught', stat)):
                assert any(Path(shape['diffuse'].replace('\\', '/')).stem == material
                           for shape in models[stat + '_' + suffix]), (stat, suffix)
        for model in assets['models']:
            assert model['root'] == 'BSFadeNode'
            assert b'BSFadeNode' in z.read(model['file'])[:512]
        billet, = models['billet']
        assert (billet['name'], billet['type'], billet['vertices'], billet['triangles']) == (
            'TICBillet', 'BSDynamicTriShape', 594, 1184)
        vr, = models['billetvr']
        assert (vr['name'], vr['type'], vr['vertices'], vr['triangles']) == (
            'TICBilletVR', 'BSTriShape', 594, 1184)
        for shapes in models.values():
            assert len(shapes) == len({s['name'] for s in shapes}) > 0
            for shape in shapes:
                assert shape['diffuse'].replace('\\', '/') in names
                normal = shape['normal'].replace('\\', '/')
                assert normal in names
                if Path(shape['diffuse'].replace('\\', '/')).stem in fluids:
                    assert normal == 'textures/TIC/water_n.dds', shape['name']
        for name in (n for n in names if n.endswith('.dds')):
            dds = z.read(name)
            assert dds[:4] == b'DDS '
            height, width, pitch, depth, mipmaps = struct.unpack_from('<5I', dds, 12)
            assert width == height and pitch == width*4 and mipmaps == width.bit_length()
            assert len(dds) == 128 + sum(4*(width >> i)**2 for i in range(mipmaps))
            if name == 'textures/TIC/water_n.dds':
                assert width == 128 and set(dds[131::4]) == {172}, 'Unexpected liquid gloss'
                for channel in (1, 2):
                    values = dds[128 + channel:128 + 4*width*height:4]
                    assert min(values) < 100 and max(values) > 155, 'Missing surface waves'
        runtime = {name for name in names if name.startswith(('SKSE/', 'meshes/', 'textures/'))}
        for folder in staged:
            settings = ini
            if left_handed:
                assert folder.name == 'test_TIC_Workshop_VR' and ini.count(b'LeftHanded=0') == 1
                settings = ini.replace(b'LeftHanded=0', b'LeftHanded=1')
            for name in runtime:
                data = (folder / name).read_bytes()
                if name == 'SKSE/Plugins/TIC.ini':
                    assert data.startswith(settings), 'Unexpected interface, key or hand overrides'
                    extra = data[len(settings):].replace(b'\r\n', b'\n').strip()
                    assert extra in (b'', b'[Debug]\nTrace=1'), 'Unexpected test overrides'
                else:
                    assert sha256(data).hexdigest() == manifest['files'][name], name
            print('Matched', len(runtime), 'runtime files in', folder.name)
        print('Verified', len(models), 'models,', len(names), 'entries. ZIP SHA-256:', sha256(archive.read_bytes()).hexdigest())


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('assets_json', type=Path)
    parser.add_argument('dll', type=Path)
    parser.add_argument('--staged', action='append', default=[], type=Path, help='Test mod root, repeat per edition')
    parser.add_argument('--left-handed', action='store_true', help='Expect the VR test profile hand override')
    args = parser.parse_args()
    verify(args.archive, args.assets_json, args.dll, args.staged, args.left_handed)
