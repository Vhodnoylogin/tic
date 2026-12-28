"""Build original TIC alpha meshes and DDS textures using an external PyNifly install.

The billet input is exported by tic-model-tests --export, so its vertex and triangle
ordering is exactly the ordering used by the native simulation. PyNifly is a build
dependency only and is not copied into the mod package.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import sys


def dds(path: Path, width: int, height: int, pixel):
    """Write an uncompressed BGRA8 DDS accepted by the Skyrim D3D11 renderer."""
    assert width == height and width > 0 and width & (width - 1) == 0
    # Mipmaps keep fine, high-frequency surfaces stable in motion in the HMD.
    header = [124, 0x2100F, height, width, width * 4, 0, width.bit_length()]
    header += [0] * 11
    header += [32, 0x41, 0, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000]
    header += [0x401008, 0, 0, 0, 0]
    assert len(header) == 31
    body = bytearray()
    level = [pixel(x, y) for y in range(height) for x in range(width)]
    while width:
        for r, g, b, a in level:
            body.extend((b, g, r, a))
        reduced = []
        for y in range(height // 2):
            for x in range(width // 2):
                offset = y * 2 * width + x * 2
                values = [level[offset+i] for i in (0, 1, width, width+1)]
                channels = [round(sum(c) / 4) for c in zip(*values)]
                if path.stem.endswith('_n'):
                    vector = [c / 127.5 - 1 for c in channels[:3]]
                    length = math.hypot(*vector)
                    if length > 0:
                        channels[:3] = [round((1 + c / length) * 127.5) for c in vector]
                reduced.append(channels)
        level = reduced
        width //= 2
        height //= 2
    path.write_bytes(b"DDS " + struct.pack("<31I", *header) + body)


def validate_mesh(data):
    vertices, normals, indices = data["vertices"], data["normals"], data["indices"]
    if not vertices or len(vertices) != len(normals) or len(vertices) > 65535:
        raise ValueError("Invalid mesh vertex/normal counts")
    if len(indices) % 3 or not indices:
        raise ValueError("Invalid triangle index count")
    for values in vertices + normals:
        if len(values) != 3 or not all(math.isfinite(v) for v in values):
            raise ValueError("Mesh contains non-finite or malformed vectors")
    if any(type(i) is not int or i < 0 or i >= len(vertices) for i in indices):
        raise ValueError("Mesh triangle index is out of bounds")
    return ([tuple(map(float, v)) for v in vertices],
            [tuple(map(float, n)) for n in normals],
            [tuple(indices[i:i + 3]) for i in range(0, len(indices), 3)])


def box(lo, hi):
    """Six separate faces preserve the crisp normals of a forged tool."""
    x0, y0, z0 = lo
    x1, y1, z1 = hi
    faces = [
        ([(x0,y0,z0),(x0,y0,z1),(x0,y1,z1),(x0,y1,z0)], (-1,0,0)),
        ([(x1,y0,z0),(x1,y1,z0),(x1,y1,z1),(x1,y0,z1)], (1,0,0)),
        ([(x0,y0,z0),(x1,y0,z0),(x1,y0,z1),(x0,y0,z1)], (0,-1,0)),
        ([(x0,y1,z0),(x0,y1,z1),(x1,y1,z1),(x1,y1,z0)], (0,1,0)),
        ([(x0,y0,z0),(x0,y1,z0),(x1,y1,z0),(x1,y0,z0)], (0,0,-1)),
        ([(x0,y0,z1),(x1,y0,z1),(x1,y1,z1),(x0,y1,z1)], (0,0,1)),
    ]
    vertices, normals, tris = [], [], []
    for points, normal in faces:
        offset = len(vertices)
        vertices.extend(points)
        normals.extend([normal] * 4)
        tris.extend([(offset,offset+1,offset+2),(offset,offset+2,offset+3)])
    return vertices, normals, tris


def horn():
    vertices, normals, tris = [], [], []
    sides, rings = 12, 5
    for j in range(rings):
        t = j / (rings - 1)
        radius = 7.2 * (1 - t) + 0.35 * t
        for i in range(sides):
            angle = i * math.tau / sides
            vertices.append((radius * math.cos(angle), 26 + 29 * t,
                             -7.3 + radius * math.sin(angle)))
            length = math.sqrt(1 + (6.85 / 29) ** 2)
            normals.append((math.cos(angle) / length, (6.85 / 29) / length,
                            math.sin(angle) / length))
    for j in range(rings - 1):
        for i in range(sides):
            a, b = j*sides+i, j*sides+(i+1)%sides
            c, d = a+sides, b+sides
            tris.extend([(a,c,b),(b,c,d)])
    # Close both end caps. An open base leaves a black gap under the horn.
    for j, sign in ((0,-1),(rings-1,1)):
        centre = len(vertices)
        vertices.append((0,26+29*j/(rings-1),-7.3))
        normals.append((0,sign,0))
        for i in range(sides):
            u, v = j*sides+i, j*sides+(i+1)%sides
            tris.append((centre,u,v) if sign<0 else (centre,v,u))
    return vertices, normals, tris


def bar(start, end, width, depth):
    dx, dy = end[0]-start[0], end[1]-start[1]
    length = math.hypot(dx,dy)
    if length <= 0:
        raise ValueError("A tool bar needs two different endpoints")
    bx, by = dy/length, -dx/length
    vertices, normals, tris = box((-width/2,0,-depth/2),(width/2,length,depth/2))
    vertices = [(start[0]+x*bx+y*dx/length,
                 start[1]+x*by+y*dy/length,start[2]+z) for x,y,z in vertices]
    normals = [(x*bx+y*dx/length,x*by+y*dy/length,z) for x,y,z in normals]
    return vertices, normals, tris


def rivet(x, y, z0, z1, radius, sides=16):
    vertices, normals, tris = [], [], []
    for z in (z0,z1):
        for i in range(sides):
            angle = i*math.tau/sides
            vertices.append((x+radius*math.cos(angle),y+radius*math.sin(angle),z))
            normals.append((math.cos(angle),math.sin(angle),0))
    for i in range(sides):
        a, b, c, d = i,(i+1)%sides,i+sides,(i+1)%sides+sides
        tris.extend([(a,b,c),(b,d,c)])
    for z, nz in ((z0,-1),(z1,1)):
        center = len(vertices)
        vertices.append((x,y,z))
        normals.append((0,0,nz))
        for i in range(sides):
            angle = i*math.tau/sides
            vertices.append((x+radius*math.cos(angle),y+radius*math.sin(angle),z))
            normals.append((0,0,nz))
        for i in range(sides):
            a, b = center+1+i,center+1+(i+1)%sides
            tris.append((center,a,b) if nz > 0 else (center,b,a))
    return vertices, normals, tris


def convert_dynamic(path: Path):
    """Convert our single unskinned SSE shape into a dynamic-position shape.

    PyNifly's dynamic creator assumes a skinned head part. Its writer consequently
    omits triangle data for our unskinned billet. Start with its complete static
    shape and repack only that authored block, retaining UV/normal/tangent data.
    This deliberately accepts only the exact SSE layout generated here.
    """
    raw = bytearray(path.read_bytes())
    pos = raw.index(b"\n") + 1
    version, endian, user, blocks, stream = struct.unpack_from("<IBIII", raw, pos)
    pos += 17
    if (version,endian,user,stream) != (0x14020007,1,12,100):
        raise ValueError("Dynamic conversion requires our SSE 20.2.0.7/12/100 NIF")
    for _ in range(3):
        pos += 1 + raw[pos]
    type_count = struct.unpack_from("<H",raw,pos)[0]
    pos += 2
    type_start = pos
    names = []
    for _ in range(type_count):
        length = struct.unpack_from("<I",raw,pos)[0]
        pos += 4
        names.append(raw[pos:pos+length].decode("ascii"))
        pos += length
    type_end = pos
    kinds = struct.unpack_from("<"+str(blocks)+"H",raw,pos)
    pos += blocks*2
    size_offset = pos
    sizes = list(struct.unpack_from("<"+str(blocks)+"I",raw,pos))
    pos += blocks*4
    strings, _ = struct.unpack_from("<II",raw,pos)
    pos += 8
    for _ in range(strings):
        length = struct.unpack_from("<I",raw,pos)[0]
        pos += 4+length
    groups = struct.unpack_from("<I",raw,pos)[0]
    pos += 4+groups*4
    block_start = pos
    candidates = [i for i,kind in enumerate(kinds) if names[kind] == "BSTriShape"]
    if len(candidates) != 1:
        raise ValueError("Dynamic conversion expects exactly one authored static shape")
    selected = candidates[0]
    start = block_start+sum(sizes[:selected])
    block = raw[start:start+sizes[selected]]
    extra = struct.unpack_from("<I",block,4)[0]
    desc_offset = 100+extra*4
    desc, triangles, vertices, data_size = struct.unpack_from("<QHHI",block,desc_offset)
    vertex_offset = desc_offset+16
    flags = desc >> 44
    stride = (desc & 15)*4
    if flags != 0x41B or stride != 28 or data_size != vertices*stride+triangles*6:
        raise ValueError("Unexpected static billet vertex layout")
    payload_end = vertex_offset+data_size
    if bytes(block[payload_end:]) != bytes(4):
        raise ValueError("Unexpected SSE particle data in authored billet")
    new_block = bytearray(block[:vertex_offset])
    new_desc = (0x41A << 44) | (4 << 14) | (8 << 18) | 0x43
    struct.pack_into("<QHHI",new_block,desc_offset,new_desc,triangles,vertices,
                     vertices*12+triangles*6)
    positions = bytearray()
    for i in range(vertices):
        vertex = block[vertex_offset+i*stride:vertex_offset+(i+1)*stride]
        positions.extend(vertex[:16])
        new_block.extend(vertex[16:])
    new_block.extend(block[vertex_offset+vertices*stride:payload_end])
    new_block.extend(bytes(4))  # SSE particleDataSize
    new_block.extend(struct.pack("<I",len(positions)))
    new_block.extend(positions)
    sizes[selected] = len(new_block)
    struct.pack_into("<"+str(blocks)+"I",raw,size_offset,*sizes)
    names[kinds[selected]] = "BSDynamicTriShape"
    type_bytes = b"".join(struct.pack("<I",len(name))+name.encode("ascii") for name in names)
    new_raw = (raw[:type_start]+type_bytes+raw[type_end:start]+new_block
               +raw[start+len(block):])
    path.write_bytes(new_raw)


def validate_surface(shape, filename):
    """Check the serialized surface, including packed normals and half-precision UVs."""
    points, normals, uvs = list(shape.verts), list(shape.normals), list(shape.uvs)
    label = f"{filename}, {shape.name}"
    if not len(points) == len(normals) == len(uvs) or not all(
            math.isfinite(c) for field in (points, normals, uvs) for vector in field for c in vector):
        raise RuntimeError(f"Invalid surface data in {label}")
    for i, j, k in shape.tris:
        a, b, c = uvs[i], uvs[j], uvs[k]
        area = (b[0]-a[0])*(c[1]-a[1]) - (b[1]-a[1])*(c[0]-a[0])
        if area == 0:
            raise RuntimeError(f"Flat UV triangle in {label}: {i}, {j}, {k}")
        # The workshop uses single-sided materials. Each face must have area
        # and point towards its vertex normals after packing.
        a, b, c = points[i], points[j], points[k]
        dx, dy, dz = (v - u for u, v in zip(a, b))
        ex, ey, ez = (v - u for u, v in zip(a, c))
        face = (dy*ez - dz*ey, dz*ex - dx*ez, dx*ey - dy*ex)
        if sum(face[axis] * normals[v][axis] for v in (i, j, k) for axis in range(3)) <= 0:
            raise RuntimeError(f"Collapsed or reversed face in {label}: {i}, {j}, {k}")


def make_shape(pynifly, nifdefs, constants, nif, name, geometry, texture,
               *, dynamic=False, emissive=(0.16, 0.125, 0.09), emit_mult=1.0, gloss=30.0):
    from workshop_materials import LIQUIDS
    vertices, normals, tris = geometry[:3]
    props = nifdefs.BSTriShapeBuf()
    props.flags = 14
    props.hasFullPrecision = 1
    # Project depth as well as width. Top-down UVs collapse the vertical
    # faces of tools, the block and the upright plank edges into a single line.
    def uv(v, n):
        x, y, z = v
        scale = 26 if texture in ("metal", "wood", "stone", "iron") else 20
        if name in ("TICBillet", "TICBilletVR"):
            # The deforming top, sides and bottom share vertices. A single
            # oblique projection keeps the working face planar, with enough
            # texture area on both edge directions and no new seam vertices.
            offset = (3 - z) / math.sqrt(2)
            return (x + offset)/scale, (y + offset)/scale
        if abs(n[2]) >= max(abs(n[0]), abs(n[1])):
            if texture in LIQUIDS:
                return .5 + x/22, .5 + y/22
            return x/scale, y/scale
        return (y/scale, z/scale) if abs(n[0]) > abs(n[1]) else (x/scale, z/scale)
    uvs = geometry[3] if len(geometry) == 4 else [uv(v, n) for v, n in zip(vertices, normals, strict=True)]
    shape = nif.createShapeFromData(name, vertices, tris, uvs, normals, props=props)
    shader = shape.shader.properties
    shader.Shader_Flags_1 = int(constants.ShaderFlags1.ZBUFFER_TEST
                               | constants.ShaderFlags1.SPECULAR
                               | constants.ShaderFlags1.RECEIVE_SHADOWS
                               | constants.ShaderFlags1.CAST_SHADOWS
                               | constants.ShaderFlags1.OWN_EMIT)
    shader.Shader_Flags_2 = int(constants.ShaderFlags2.ZBUFFER_WRITE)
    shader.Glossiness = gloss
    shader.Spec_Color = (0.7, 0.7, 0.7)
    shader.Spec_Str = 0.8 if texture in LIQUIDS or texture in ("metal", "brass") else 0.18
    # A weak warm fill around the coals keeps handles and ingredients
    # legible in dark cells without introducing a new game light.
    shader.Emissive_Color = (*emissive, 1.0)
    shader.Emissive_Mult = emit_mult
    shader.Alpha = 1.0
    shape.shader.properties = shader
    shape.set_texture("Diffuse", "textures\\TIC\\" + texture + ".dds")
    normal = "water" if texture in LIQUIDS else texture if texture in ("metal", "wood", "coal", "stone") else "flat"
    shape.set_texture("Normal", "textures\\TIC\\" + normal + "_n.dds")
    return shape


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pynifly", type=Path, required=True,
                        help="External io_scene_nifly directory containing pyn and NiflyDLL.dll")
    parser.add_argument("--mesh", type=Path, required=True,
                        help="JSON written by tic-model-tests --export PATH")
    parser.add_argument("--out", type=Path, required=True,
                        help="Generated Data directory (meshes/TIC and textures/TIC are created)")
    args = parser.parse_args()
    library = args.pynifly.resolve()
    if not (library / "pyn/pynifly.py").is_file() or not (library / "NiflyDLL.dll").is_file():
        parser.error("--pynifly must point to a complete PyNifly installation")
    sys.path.insert(0, str(library))
    from pyn import pynifly, nifdefs, nifconstants

    billet = validate_mesh(json.loads(args.mesh.read_text(encoding="utf-8")))
    output = args.out.resolve()
    meshes, textures = output / "meshes/TIC", output / "textures/TIC"
    meshes.mkdir(parents=True, exist_ok=True)
    textures.mkdir(parents=True, exist_ok=True)
    def noise(x, y):
        return ((x * 13 + y * 7 + x * y * 3) % 13) - 6
    from workshop_materials import generate_surfaces
    generate_surfaces(dds, textures)
    dds(textures / "marker.dds", 4, 4, lambda x,y: (255,210,70,255))
    dds(textures / "flat_n.dds", 4, 4, lambda x,y: (128,128,255,255))

    manifests = []
    def build(filename, specs):
        path = meshes / filename
        nif = pynifly.NifFile()
        # Loose meshes attached to a cell need their own fade root. Ordinary
        # NiNode roots load and update bounds but can remain invisible in game.
        nif.initialize("SKYRIMSE", str(path), root_type="BSFadeNode", root_name="TICScene")
        expected = []
        for name, geometry, texture, kwargs in specs:
            make_shape(pynifly, nifdefs, nifconstants, nif, name, geometry, texture, **kwargs)
            expected.append((name, len(geometry[0]), len(geometry[2]), kwargs.get("dynamic",False)))
        nif.save()
        del nif
        if any(spec[3].get("dynamic",False) for spec in specs):
            if len(specs) != 1:
                raise ValueError("Dynamic conversion requires a single-shape NIF")
            convert_dynamic(path)
        reread = pynifly.NifFile(str(path))
        if reread.root.blockname != "BSFadeNode" or reread.root.flags & 1:
            raise RuntimeError("Invisible or unsupported NIF root: " + filename)
        actual = []
        for shape, (name, vertices, triangles, dynamic) in zip(reread.shapes, expected, strict=True):
            if shape.name != name or len(shape.verts) != vertices or len(shape.tris) != triangles:
                raise RuntimeError("NIF read-back disagrees with authored geometry: " + filename)
            if shape.blockname != ("BSDynamicTriShape" if dynamic else "BSTriShape"):
                raise RuntimeError("NIF read-back has unexpected shape type: " + filename)
            flags = shape.shader.properties.Shader_Flags_1
            if flags & int(nifconstants.ShaderFlags1.SKINNED | nifconstants.ShaderFlags1.FACEGEN_DETAIL_MAP):
                raise RuntimeError("Unexpected character shader flag: " + filename)
            if shape.skin_instance_name:
                raise RuntimeError("Unexpected skin instance: " + filename)
            geometry = specs[len(actual)][1]
            validate_surface(shape, filename)
            if list(shape.tris) != list(geometry[2]):
                raise RuntimeError("NIF read-back changed triangle ordering: " + filename)
            if max(abs(a-b) for v,w in zip(shape.verts,geometry[0],strict=True)
                   for a,b in zip(v,w,strict=True)) > 0.00001:
                raise RuntimeError("NIF read-back changed vertex positions: " + filename)
            actual.append({"name":name,"type":shape.blockname,"vertices":vertices,"triangles":triangles,
                           "diffuse":shape.textures["Diffuse"],"normal":shape.textures["Normal"],"shaderFlags1":flags,
                           "emissiveColor":list(shape.shader.properties.Emissive_Color),
                           "emissiveMultiplier":shape.shader.properties.Emissive_Mult})
        manifests.append({"file":"meshes/TIC/"+filename,"root":reread.root.blockname,"shapes":actual})

    build("billet.nif", [("TICBillet", billet, "metal", {"dynamic":True})])
    build("billetvr.nif", [("TICBilletVR", billet, "metal", {})])
    # Reach past the narrow tang to the sword shoulder at Y=-9.375.
    # Both jaws just overlap the mid-plane and the three-unit stock edge.
    tongs = []
    for sign, label in ((-1,"Left"),(1,"Right")):
        z = sign*0.65
        segments = [
            ((sign*3.6,8,z),(sign*3.6,-4,z),1.3,1.4),
            ((sign*3.6,-4,z),(-sign*2.8,-14,z),1.5,1.2),
            # Draw the reins together under the palm at local Y=-23.
            ((-sign*2.8,-14,z),(-sign*1.12,-19,z),1.52,1.28),
            ((-sign*1.12,-19,z),(-sign*1.3,-35,z),1.55,1.36),
        ]
        for i, (start,end,width,depth) in enumerate(segments):
            tongs.append(("TICTongs"+label+str(i),bar(start,end,width,depth),"metal",{}))
    tongs.append(("TICTongsPivot",rivet(0,-9.625,-1.47,1.47,1.9),"metal",{}))
    build("tongs.nif",tongs)
    from workshop_assets import generate, build_smithy
    build_smithy(build, box, rivet, horn)
    generate(build, box, rivet, dds, textures, noise)
    manifest = {"schema":1,"source":"Original TIC procedural geometry and textures",
                "units":"Skyrim units; billet X across width, Y along length, bottom Z=0",
                "billetInputSha256":hashlib.sha256(args.mesh.read_bytes()).hexdigest(),
                "buildDependencies":{
                    "PyNifly":"https://github.com/BadDogSkyrim/PyNifly",
                    "wrapperSha256":hashlib.sha256((library/"pyn/pynifly.py").read_bytes()).hexdigest(),
                    "dllSha256":hashlib.sha256((library/"NiflyDLL.dll").read_bytes()).hexdigest()},
                "models":manifests,"files":{}}
    # Restrict the distribution to this invocation's models and textures.
    files = {m["file"] for m in manifests}
    files.update(shape["normal"].replace(chr(92), "/") for m in manifests for shape in m["shapes"])
    files.update(shape["diffuse"].replace(chr(92), "/") for m in manifests for shape in m["shapes"])
    for name in sorted(files):
        path = output / name
        manifest["files"][name] = hashlib.sha256(path.read_bytes()).hexdigest()
    manifest_path = output.parent / "assets-manifest.json"
    manifest_path.write_text(json.dumps(manifest,indent=2)+"\n",encoding="utf-8")
    print(json.dumps({"output":str(output),"models":len(manifests),
                      "files":len(manifest["files"]),"manifest":str(manifest_path)}))


if __name__ == "__main__":
    main()
