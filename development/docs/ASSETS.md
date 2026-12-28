TIC alpha assets are original procedural geometry and textures. The generated runtime
files live under `target/assets/Data`; the external PyNifly installation is needed only
to build them and is not shipped with the mod.

Build after exporting the canonical simulation mesh:

```powershell
target\workshop\Release\tic-model-tests.exe --export target\billet-mesh.json
python -B development/tools/build_assets.py --pynifly '..\..\Tools\morphbench-0.7.1\vendor\io_scene_nifly' --mesh target\billet-mesh.json --out target\assets\Data
python -B development/src/test/CheckBench.py --pynifly '..\..\Tools\morphbench-0.7.1\vendor\io_scene_nifly' --model target\workshop\Release\tic-workshop-tests.exe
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
CheckPackage.py interleaves the SE float4 positions and packed attributes
in memory. All 594 records and 1,184 triangles must then match the VR
template byte for byte. This checks texture coordinates, normals and
tangents as well as the geometry in the shipping ZIP.

The billet has 594 vertices and 1184 triangles and uses exactly the simulation mesh's
ordering. Its bottom is Z=0, X crosses the width and Y runs along its length. The anvil's
working face is Z=0. The hammer head is centred at the origin and the grip
extends to Z=-30.6. The leather continues past the tracked centre at Z=-20
to support the smaller fingers. Tongs are attached to the billet pivot at
(0,-17,1.5). The handles converge around the palm at local Y=-23 and stay
within 2.1 units of the centreline throughout the grip.
The rigid jaws extend to stock Y=-9 and grip the shoulders past the narrow
tang. The pivot stays between the two resting planes when the blade flips.
Coals occupy the hearth at Z=0. Brine reaches Z=3.45. The elliptical bath
is longer along Y and shifted 5.2 units toward the far end. The grip side
stays close while a centred sword fits inside after quenching at Y=28.
The bath, anvil and hearth retain their original interaction coordinates.

CheckBench.py reads both inspection poses from AutotestScenarios.py.
For each hand it places the hammer as in Scene::Hammer and traces the
two ends and inward tip of each blue chevron in gap.nif. The eye offsets
are -2.3, 0 and 2.3 game units. At nominal surface height it tests all
31 interior sections of a centred blank. The centred hammer must obscure
at least one sample. The hammer held aside must clear all of them.
This check excludes the avatar's hand, stock deformation and head motion.

The stand, brick foundation, barrel and bench legs extend below the usual
floor height to accommodate VR and desktop placement. Use level ground.
No ground raycast, Havok collision or light source is attached to the fixtures.

The apothecary includes two receivers, a funnel, a copper coil and a cauldron.
The water recipe retains its unprefixed model names. Each of the other recipes
adds 19 meshes under `magicka_` or `stamina_`. Only the selected set is loaded
at the station. The corresponding jug bands, surface, stream, cut portions,
fragments, mortar, cup, bubbles, ladle and bottle change together. The shared
knife, pestle, empty ladle and table keep the same working coordinates.
The surface colour is recipe-specific. All six liquids share the same
`water_n.dds` wave normals and gloss. During finishing, two small copies of
the infusion surface represent the liquid in the funnel and in the receiving
cup. Their levels come from the saved transfer fraction and collection time.
After a one-second priming delay the coil drips into the cup. The filter uses
a continuous stream. The sealed bottle sits on the front edge at X ±9 and
Y −17, clear of the mortar.

CheckBench reads the generated meshes. It compares the anvil top with the
strike area and checks the widths of opposing fixtures at overlapping
heights in either layout. The brine must reach the staves with the ripples
contained. With `--model`, the test reads contact positions from the compiled
workshop model and all 33 cross-sections of the initial stock and two
simulated finished blades. It checks that both jaws reach each profile
and that each centred blade clears the bath. These samples cover the
default straight grip at the target, without constraining free hand motion.

At the apothecary the test measures the inner and outer
radius of each vessel on a vertical cross-section at 100 fill levels. A
40-sided surface must reach the inner wall at its top and stay inside the
outer wall across its full thickness. The test includes a conservative
allowance for the relative rotation of polygonal walls and liquid.
It also checks the two cup bores and casts rays from the QASmoke eye and
nominal virtual headset positions to the two sides of each bottle body,
brass seal and cork on both sides of the bench. The previous right-hand location must be obscured by the mortar in
the desktop fixture. These geometric checks exclude lighting, culling,
hands and camera field of view. Use an in-game frame to check rendering.

The two billets share a fixed vertex order. An oblique UV projection puts
the top face on the XY axes and offsets both coordinates by the depth
divided by √2. This leaves texture area on all four edges without adding a
vertex to the simulation. The barrel and hammer handle use cylindrical
coordinates for the wood, with a split at the end of each rotation so the
grain follows the length of the staves and shaft. The generator reloads
each NIF after quantization. It rejects missing or non-finite surface
attributes, triangles with zero texture area and faces that collapse or
point away from their vertex normals.

The forge gap marker consists of two emissive blue chevrons in `gap.nif`.
Its centre is left open for the aiming reticle and hammer head.
The tools use the working point as their model origin. Scene switches their
visibility, moves the liquid surface and shows bubbles, streams and particles.
Impact sparks and quench ripples are short-lived meshes. Procedural definitions
are in `development/tools/build_assets.py`, `workshop_assets.py` and
`workshop_materials.py`. The materials are BGRA8 DDS with mipmaps. Hammered
steel, stone, coals and wood have generated normal maps. Surface normals and
tangents are static after billet deformation. No Bethesda or third-party models
or textures are redistributed.

### Optional studio inspection

[RenderWorkshop.py](../src/test/RenderWorkshop.py) opens the generated meshes
and textures directly. It checks their manifest before preparing a fixed
camera and lighting in a fresh background Blender session. For example, with
Blender 5.3 and the same PyNifly installation used above, run from the root

```powershell
blender --background --factory-startup --offline-mode -noaudio --threads 2 --python-exit-code 3 --python development/src/test/RenderWorkshop.py -- --pynifly '..\..\Tools\morphbench-0.7.1\vendor\io_scene_nifly' --scene still --out target/still.png
```

Choose `forge` to inspect the hammer, tongs and gap marker. The `water`,
`wine` and `mead` fixtures show a pour and both raw ingredients. The
`filter` and `still` close-ups compare the upper and lower surfaces at
half transfer. The `vial` fixture checks the front display position.
Use a new output filename and remove the local image after inspection.
These are studio renders, with different lighting and shading from Skyrim.
They cannot establish in-game visibility or input behavior.
