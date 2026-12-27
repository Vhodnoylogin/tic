"""Verify a TIC ZIP and, optionally, runtime copies in dedicated test mods."""
from argparse import ArgumentParser
from hashlib import sha256
from pathlib import Path
import json
import struct
import sys
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
from package import VERSION, read_package


def check_billet_pair(desktop, vr):
    """Reassemble the SE split streams and compare every record with the VR stock."""
    vertices, triangles = 594, 1184

    def start(data, descriptor, stride):
        header = struct.pack('<QHHI', descriptor, triangles, vertices, vertices*stride + triangles*6)
        assert data.count(header) == 1, 'Missing or ambiguous billet descriptor'
        return data.index(header) + len(header)

    attributes = start(desktop, 0x0041A00000210043, 12)
    combined = start(vr, 0x0041B00000650407, 28)
    se_indices = attributes + vertices*12
    vr_indices = combined + vertices*28
    end = se_indices + triangles*6
    assert desktop[se_indices:end] == vr[vr_indices:vr_indices + triangles*6], 'Billet topology differs'
    # SSE has an empty particle stream followed by a separate float4 per position.
    assert struct.unpack_from('<II', desktop, end) == (0, vertices*16)
    assert len(desktop) >= end + 8 + vertices*16 and len(vr) >= vr_indices + triangles*6
    for i in range(vertices):
        p, a, v = end + 8 + i*16, attributes + i*12, combined + i*28
        assert desktop[p:p+16] + desktop[a:a+12] == vr[v:v+28], f'Billet vertex {i} differs'


def check_staged(manifest, ini, staged, left_handed):
    if left_handed and not staged:
        raise ValueError('The hand override applies only to a staged VR mod')
    runtime = {name for name in manifest['files'] if name.startswith(('SKSE/', 'meshes/', 'textures/'))}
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


def verify_retained(archive, expected, staged=(), left_handed=False):
    """Verify an exact previously checked archive after removing build intermediates."""
    if not __debug__:
        raise RuntimeError('Run without -O so package checks are enabled')
    digest = sha256(archive.read_bytes()).hexdigest()
    if digest != expected.lower():
        raise ValueError('Different ZIP SHA-256. Check the original package receipt.')
    manifest, files = read_package(archive)
    check_billet_pair(files['meshes/TIC/billet.nif'], files['meshes/TIC/billetvr.nif'])
    check_staged(manifest, files['SKSE/Plugins/TIC.ini'], staged, left_handed)
    print('Matched retained ZIP,', len(files) + 1, 'entries. SHA-256:', digest)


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
        assert manifest['version'] == VERSION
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
        check_billet_pair(z.read('meshes/TIC/billet.nif'), z.read('meshes/TIC/billetvr.nif'))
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
        check_staged(manifest, ini, staged, left_handed)
        print('Verified', len(models), 'models,', len(names), 'entries. ZIP SHA-256:', sha256(archive.read_bytes()).hexdigest())


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('assets_json', type=Path, nargs='?')
    parser.add_argument('dll', type=Path, nargs='?')
    parser.add_argument('--sha256', help='Expected digest from a previous full verification of this ZIP')
    parser.add_argument('--staged', action='append', default=[], type=Path, help='Test mod root, repeat per edition')
    parser.add_argument('--left-handed', action='store_true', help='Expect the VR test profile hand override')
    args = parser.parse_args()
    if args.sha256:
        if args.assets_json or args.dll:
            parser.error('Use --sha256 only when checking a retained ZIP without build inputs')
        verify_retained(args.archive, args.sha256, args.staged, args.left_handed)
    else:
        if not args.assets_json or not args.dll:
            parser.error('Provide assets_json and dll for a full check, or --sha256 for a previously verified ZIP')
        verify(args.archive, args.assets_json, args.dll, args.staged, args.left_handed)
