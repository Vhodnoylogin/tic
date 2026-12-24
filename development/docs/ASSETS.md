TIC alpha assets are original procedural geometry and textures. The generated runtime
files live under `target/assets/Data`; the external PyNifly installation is needed only
to build them and is not shipped with the mod.

Build after exporting the canonical simulation mesh:

```powershell
target\alpha\Release\tic-model-tests.exe --export target\billet-mesh.json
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

The billet has 594 vertices and 1184 triangles and uses exactly the simulation mesh's
ordering. Its bottom is Z=0, X crosses the width and Y runs along its length. The anvil's
working face is Z=0, its stand extends to Z=-55. The hammer's head is centered at the
origin and its handle runs toward Z=-27. Tongs have their clamp centered at the origin,
with jaws around X=+-3.6 and handles extending to Y=-35. Attach the tongs scene to the
billet root at (0,-17,1.5); it is a single rigid tool with no hinge animation. Forge
coals have their surface at Z=0 and use their own orange-red emission, multiplied by 3.

These alpha assets are deliberately simple geometry. Fixtures have no Havok collision;
precise forging contacts are calculated by the native mod. The ember material is
self-lit and does not create a world light or flame particles. The tongs do not
automatically change jaw spacing when the billet changes width. Diffuse and normal DDS
files are uncompressed BGRA8. The source of all geometry and textures is this repository's
`development/tools/build_assets.py`; no Bethesda or third-party model or texture is redistributed.
