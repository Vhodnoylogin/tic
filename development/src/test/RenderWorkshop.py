"""Optional Blender diagnostic. Read TIC's actual NIF and DDS files under studio lights."""
import argparse
from hashlib import sha256
import json
import math
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, Vector


ROOT = Path(__file__).resolve().parents[3]
ASSETS = ROOT / 'target/assets'
DATA = ASSETS / 'Data'


def arguments():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pynifly', type=Path, required=True)
    parser.add_argument('--scene', choices=('forge', 'water', 'wine', 'mead', 'filter', 'still', 'vial'), required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--samples', type=int, default=32)
    args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:])
    args.out = args.out.resolve()
    if args.out.suffix.lower() != '.png' or args.out.exists() or not args.out.parent.is_dir():
        parser.error('Choose a new PNG under an existing local output directory.')
    if args.samples not in range(1, 257):
        parser.error('Use 1..256 samples.')
    return args


def load_assets(library):
    # No add-on installation and no intermediate copy of the geometry.
    sys.dont_write_bytecode = True
    manifest = json.loads((ASSETS / 'assets-manifest.json').read_bytes())
    for name, digest in manifest['files'].items():
        if sha256((DATA / name).read_bytes()).hexdigest() != digest:
            raise ValueError(f'Asset differs from its manifest: {name}')
    sys.path.insert(0, str(library.resolve(strict=True)))
    from pyn import pynifly

    def add(name, at=(0, 0, 0), scale=1, rotate=None):
        path = 'meshes/TIC/' + name + '.nif'
        model = next(entry for entry in manifest['models'] if entry['file'] == path)
        nif = pynifly.NifFile(str(DATA / path))
        for shape, info in zip(nif.shapes, model['shapes'], strict=True):
            if shape.name != info['name']:
                raise ValueError(f'Shape differs from the manifest: {path}')
            mesh = bpy.data.meshes.new(shape.name)
            mesh.from_pydata(shape.verts, [], shape.tris)
            mesh.update()
            uv = mesh.uv_layers.new()
            source = shape.uvs
            for loop in mesh.loops:
                uv.data[loop.index].uv = source[loop.vertex_index]
            for face in mesh.polygons:
                face.use_smooth = True
            mesh.normals_split_custom_set_from_vertices(shape.normals)
            item = bpy.data.objects.new(shape.name, mesh)
            bpy.context.scene.collection.objects.link(item)
            mesh.materials.append(material(info))
            item.location = at
            item.scale = (scale,) * 3
            if rotate is not None:
                item.rotation_euler = rotate.to_euler()

    return add


def material(shape):
    mat = bpy.data.materials.new(shape['name'])
    if mat.node_tree is None:
        mat.use_nodes = True
    nodes = mat.node_tree.nodes
    connect = mat.node_tree.links.new
    surface = nodes.get('Principled BSDF')
    metal = {'iron': (.52, .49), 'metal': (.69, .31), 'brass': (.69, .31)}
    tint = Path(shape['diffuse']).stem
    fluid = tint in ('water', 'wine', 'mead', 'elixir', 'magicka', 'stamina')
    metallic, rough = metal.get(tint, (0, .2 if fluid else .68))
    surface.inputs['Metallic'].default_value = metallic
    surface.inputs['Roughness'].default_value = rough

    def image(slot):
        texture = nodes.new('ShaderNodeTexImage')
        texture.image = bpy.data.images.load(str(DATA / shape[slot].replace('\\', '/')), check_existing=True)
        texture.image.alpha_mode = 'CHANNEL_PACKED'
        return texture

    connect(image('diffuse').outputs['Color'], surface.inputs['Base Color'])
    if Path(shape['normal']).stem != 'flat_n':
        normals = image('normal')
        normals.image.colorspace_settings.name = 'Non-Color'
        bump = nodes.new('ShaderNodeNormalMap')
        bump.inputs['Strength'].default_value = .65
        connect(normals.outputs['Color'], bump.inputs['Color'])
        connect(bump.outputs['Normal'], surface.inputs['Normal'])
    glow, power = shape['emissiveColor'][:3], shape['emissiveMultiplier']
    if shape['name'] == 'TICBilletVR':
        glow, power = (.67, .15, .011), 3
    surface.inputs['Emission Color'].default_value = (*glow, 1)
    surface.inputs['Emission Strength'].default_value = power
    return mat


def point_at(obj, target):
    obj.rotation_euler = (Vector(target) - obj.location).to_track_quat('-Z', 'Y').to_euler()


def light(name, at, watts, radius, color, kind='AREA'):
    data = bpy.data.lights.new(name, kind)
    data.energy, data.color = watts, color
    if kind == 'AREA':
        data.shape, data.size = 'DISK', radius
    else:
        data.shadow_soft_size = radius
    obj = bpy.data.objects.new(name, data)
    bpy.context.scene.collection.objects.link(obj)
    obj.location = at
    point_at(obj, (0, 0, -7))


def view(at, target, width):
    data = bpy.data.cameras.new('View')
    camera = bpy.data.objects.new('View', data)
    bpy.context.scene.collection.objects.link(camera)
    bpy.context.scene.camera = camera
    camera.location = at
    point_at(camera, target)
    data.type, data.ortho_scale, data.clip_end = 'ORTHO', width, 2000


def forge(add):
    add('anvil')
    add('trough', (46, 0, 0))
    add('forge', (-46, 0, 0))
    add('billetvr')
    add('tongs', (0, -17, 1.5))
    add('hammer', (1, 1, 15), 1, Matrix.Rotation(.86, 3, 'Z') @ Matrix(((0,-1,0), (0,0,1), (-1,0,0))))
    for i in range(8):
        a, age = i*2.4, .17
        radius = (20 + i*4) * age * 1.2
        add('spark', (math.cos(a)*radius, 3+math.sin(a)*radius, 3+(28+i*3)*age-135*age**2),
            1.2, Matrix.Rotation(a + age*17, 3, 'X'))
    add('gap', (0, -7, 3.6))
    light('Fire', (-46, 0, 8), 5800, 12, (1, .22, .025), 'POINT')
    light('Steel', (0, 0, 5), 1900, 6, (1, .4, .06), 'POINT')
    view((68, -253, 234), (0, 0, -13), 185)


def brew(add, kind):
    add('apothecary')
    light('Brazier', (2, -10, 3), 1700, 5, (1, .24, .04), 'POINT')
    if kind in ('water', 'wine', 'mead'):
        prefix = {'water': '', 'wine': 'magicka_', 'mead': 'stamina_'}[kind]
        for i in range(4):
            add((prefix + 'cut' if prefix else 'flower') + str(i), (-24, -9, 2))
        add(prefix + 'whole' if prefix else 'wheat', (24, -9, 3))
        add(prefix + 'base' if prefix else 'water', (0, 0, 9))
        add(prefix + 'jug', (2, -2, 22), 1,
            Matrix.Rotation(math.radians(-111), 3, 'X') @ Matrix.Rotation(math.radians(52), 3, 'Y'))
        add(prefix + 'stream', (2, -2, 22), 13)
        add('guide', (0, 0, 9.3), 5)
        view((43, -173, 196), (0, -2, -5), 119)
        return
    prefix = 'magicka_' if kind == 'still' else 'stamina_'
    liquid = prefix + 'infusion'
    add(liquid, (0, 0, 8))
    if kind == 'vial':
        add(prefix + 'vial', (9, -17, 0), 1.18)
        view((0, -160, 101), (0, 0, 4), 91)
        return
    # Static halfway sample of Scene::Brew. Geometry checks use the full fill range.
    right = kind == 'still'
    x = 24 if right else -24
    t = .5**(1/3)
    z, r = (12.1 + 3*t, 2 + 2.8*t) if right else (10.1 + 5*t, .6 + 4.95*t)
    add(liquid, (x, 13, z), r/10.9)
    add(liquid, (x, 13, 1.95), 2.81/10.9)
    if right:
        for phase in (.25, .75):
            add(prefix + 'bubble', (x, 13, 4.5 - 2.55*phase**2), .66)
    else:
        add(prefix + 'draught', (x, 13, 10), 8.05)
    view((x + (61 if right else -61), -75, 63), (x, 13, 9), 36)


def main():
    args = arguments()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.samples, scene.cycles.max_bounces = args.samples, 5
    scene.cycles.use_denoising = True
    scene.cycles.device = 'CPU'
    scene.render.threads_mode = 'FIXED'
    scene.render.threads = 2
    scene.render.resolution_x, scene.render.resolution_y = 1440, 940
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'RGB'
    scene.render.filepath = str(args.out)
    scene.view_settings.view_transform = 'AgX'
    scene.view_settings.look = 'AgX - Medium High Contrast'
    scene.view_settings.exposure = -.5
    scene.world = bpy.data.worlds.new('Studio')
    scene.world.color = (.066, .063, .089)
    bpy.ops.mesh.primitive_plane_add(size=1300, location=(0, 0, -79.5 if args.scene == 'forge' else -70.5))
    floor = bpy.data.materials.new('Floor')
    if floor.node_tree is None:
        floor.use_nodes = True
    floor.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (.024, .03, .044, 1)
    bpy.context.object.data.materials.append(floor)
    light('Key', (-58, -72, 108), 215000, 80, (1, .83, .63))
    light('Rim', (6, 110, 58), 208000, 78, (.69, .82, 1))
    light('Fill', (72, -28, 84), 89000, 86, (.63, .78, 1))
    add = load_assets(args.pynifly)
    if args.scene == 'forge':
        forge(add)
    else:
        brew(add, args.scene)
    bpy.ops.render.render(write_still=True)


if __name__ == '__main__':
    main()
