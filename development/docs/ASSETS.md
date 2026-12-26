TIC alpha assets are original procedural geometry and textures. The generated runtime
files live under `target/assets/Data`; the external PyNifly installation is needed only
to build them and is not shipped with the mod.

Build after exporting the canonical simulation mesh:

```powershell
target\workshop\Release\tic-model-tests.exe --export target\billet-mesh.json
python -B development/tools/build_assets.py --pynifly '..\..\Tools\morphbench-0.7.1\vendor\io_scene_nifly' --mesh target\billet-mesh.json --out target\assets\Data
```

`--pynifly` accepts any complete compatible PyNifly installation. The manifest records
the wrapper and DLL hashes used for each build. Build dependency source:
https://github.com/BadDogSkyrim/PyNifly and its Nifly library dependency.

PyNifly's dynamic-shape creator assumes a skinned head part and would omit our unskinned
triangles on save. The generator therefore writes a complete unskinned `BSTriShape`,
then converts that one authored block into a `BSDynamicTriShape`: positions move into
the separate float4 stream, static UV/normal/tangent data remains, and the header type,
block size and vertex descriptor are updated. The converter only accepts the precise
SSE 20.2.0.7/user12/stream100 layout it generates. PyNifly independently reads every
result back and checks shape type, vertex positions, triangle ordering and shader flags.

The generator writes a visible `BSFadeNode` at the root of every NIF.
Ordinary `NiNode` model roots produced valid bounds, shaders and hit tests
in the earlier build, but no visible workshop in captured game frames.
The package check rejects obsolete assets. Runtime visibility still needs
an in-game check on both editions after any scene or material change.

Skyrim VR 1.4.15 cannot load that unskinned dynamic stream. The VR adapter
loads a separate unskinned BSTriShape template, `meshes/TIC/billetvr.nif`.
Both variants use the same geometry and ordering. The VR template has a 28-byte
vertex stride. The fitter validates the descriptor, counts and every index and
updates only float3 positions and the bounding sphere in memory. VR NiStream
reads this private buffer on entry and after each accepted hit. It never
round-trips a live scene through the model cache or writes to the game folder.
Keep this file loose in the mod so the virtual filesystem can serve it.

The billet has 594 vertices and 1184 triangles and uses exactly the simulation mesh's
ordering. Its bottom is Z=0, X crosses the width and Y runs along its length. The anvil's
working face is Z=0. The hammer head is centred at the origin and the grip
extends to Z=-27. Tongs are attached to the billet pivot at (0,-17,1.5).
Their jaws are rigid. Coals occupy the hearth at Z=0. Brine reaches Z=3.45.
The stand, brick foundation, barrel and bench legs extend below the usual
floor height to accommodate VR and desktop placement. Use level ground.
No ground raycast, Havok collision or light source is attached to the fixtures.

The apothecary includes two receivers, a funnel, a copper coil and a cauldron.
The tools use the working point as their model origin. Scene switches their
visibility, moves the liquid surface and shows bubbles, streams and particles.
Impact sparks and quench ripples are short-lived meshes. Procedural definitions
are in `development/tools/build_assets.py`, `workshop_assets.py` and
`workshop_materials.py`. The materials are BGRA8 DDS with mipmaps. Hammered
steel, stone, coals and wood have generated normal maps. Surface normals and
tangents are static after billet deformation. No Bethesda or third-party models
or textures are redistributed.
