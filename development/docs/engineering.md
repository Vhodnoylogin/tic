# TIC | Build and implementation

[Source layout](../../README.md) · [Tests](testing/README.md) · [Player guide](../src/main/README.md)

## Build from the repository root

Use CMake 3.25+, C++23 and an x64 Visual Studio generator. For model tests only:

```powershell
cmake -S . -B target/model -A x64 -DTIC_BUILD_PLUGIN=OFF
cmake --build target/model --config Release
ctest --test-dir target/model -C Release --output-on-failure
```

For the full plugin, use a complete CommonLibSSE NG 9.1.0 source checkout with
the OpenVR submodule populated. The dependency prefix must supply spdlog, fmt,
rapidcsv, DirectXTK and DirectXMath. In a Visual Studio developer shell, set
`$sdk` and `$prefix` to these two directories and run

```powershell
cmake -S . -B target/workshop -A x64 -DTIC_BUILD_PLUGIN=ON "-DTIC_COMMONLIB_DIR:PATH=$sdk" "-DCMAKE_PREFIX_PATH:PATH=$prefix" -DCOMMONLIB_ENABLE_IPO=OFF
cmake --build target/workshop --config Release
ctest --test-dir target/workshop -C Release --output-on-failure
```

Use a fresh build tree when changing toolchains. TIC_COMMONLIB_LIBRARY optionally
selects a prebuilt CommonLib from the same sources, flags, compiler and runtime.
See [dependency notices](third-party/README.md).

The default packaging input is `target/workshop/Release/TIC.dll`. With an
existing `target/alpha` directory or another build tree, point `package.py --dll`
and CheckPackage.py at that tree's Release DLL explicitly.

Generate the [NIF and DDS assets](ASSETS.md) after building the
model. Configure once more to include the VR template readback in CTest.

```powershell
cmake -S . -B target/workshop
ctest --test-dir target/workshop -C Release --output-on-failure
python -B development/tools/package.py
python -B development/src/test/CheckPackage.py target/release/TIC-0.2.0-alpha-SE-VR.zip target/assets/assets-manifest.json target/workshop/Release/TIC.dll
python -B development/src/test/CheckStaging.py
```

## Boundaries

* ForgeModel remains the material simulation. Every section keeps local temperature, roughness, damage and thickness. Workshop couples these to the scene. Its flat and VR paths share heat, cost, progress, shape scoring and quench conditions.
* Brewing uses working-tip coordinates, tilt and elapsed seconds. Its state machine has no SKSE dependency. WorkingTip maps the tracked tool grip to a spout, cutting edge, pestle or ladle. The desktop ray comes from NiCamera::WindowPointToRay at the centre of the game window and intersects the working plane. Attack supplies lowering or pouring.
* Plugin owns one scene at a time. Scene attaches a temporary NiNode beside the player's third-person body and owns the cloned BSFadeNode models and working mesh. A direct child of the cell root can have valid world transforms and shader handles yet be invisible in SE interiors. The public SKSE input callback handles shortcuts and desktop controls. VR reads the player’s wand and headset world nodes on the game thread. OpenVR supplies device validity, trigger and grip state, and short haptic pulses. The game owns the OpenVR session.
* The station frame is anchored once at entry. Transform inversion includes the uniform scale. +Y is forward, X points across the billet, Z is up. VR never calls desktop camera forcing or clamps head angles. Coordinates are Skyrim units unless specified. A gesture arms at 1.2 seconds, times out at five seconds and waits for 180 ms with both grips released. The game and other plugins still receive the native buttons. Disabling native controls for the workshop can cancel a Vive grip-induced crouch. TIC therefore waits another 250 ms of tracked poses after taking controls and sets the height from the current headset before revealing the scene. The default origin is 53 units below the eyes.
* Quenching applies a volume-preserving taper to the worked display mesh. The dagger and sword use separate proportions. Existing hammer marks stay on the blade. Tongs follow the supporting hand in VR or return to the anvil in 0.8 seconds on desktop. Reopening a finished batch rebuilds the same blade or bottle from saved progress.
* SKSEVR encodes game version 1.4.15 with the VR subtype in the last nibble (0x010400F1). Only this exact additional query value is normalized to the module file version 1.4.15.0.

## Forging

A face centre is 20 units along the handle from the grip and 7 units toward the striking end. The hammer must be raised between blows. A segment is intersected with the currently exposed surface triangles, then checked against the rectangular anvil face. Glancing side contacts are excluded. Strength depends on downward speed. Invalid poses, pauses, unsupported work and discontinuities invalidate the previous segment. The stock is held level by the tongs. Turning it over rotates around its longitudinal centreline. The display mesh splits the material model’s thickness reduction between both faces, so these are two ways to work the same material, not separate independent skins.

Zone energy records working-temperature strokes and a cadence bonus. Fit measures distribution of actual thickness changes along the workpiece. It is a forging approximation, not a reconstruction of the final item's mesh. The material quality score stays separate. The bath accepts work only after sufficient coverage, fit and heating. A held result is exchanged against Skyrim.esm materials on confirmation. The model has no XP or perk integration.

## Brewing

A water pour is gated by spout height, tilt and radial distance. Four raised cutting strokes, transfer of petals, four pestle strokes and a second transfer precede stirring. Signed angular travel in a submerged annulus cancels reverse strokes. Simmering and time at full heat affect readiness and quality. A filled ladle commits to the first funnel it pours into. Draining and distilling use different completion times and vanilla potion families. This is an interaction model, with one recipe and two routes. It does not simulate solvent chemistry.

## Persistence and recovery

The SKSE unique ID and original stock record remain 0x31434954, version 1. Extra records 0x32434954 (Work, 44 bytes) and 0x33434954 (Batch, 40 bytes) are version 1. Existing stock carries no invented history of face coverage. Unknown records are skipped. Scene pointers, controller samples, swing state, button latches, camera state and partial quench time are transient. On load the player explicitly re-enters a station. Load invalidation, combat and departure remove the temporary scene. Both paths use the same material and item definitions.

See [testing](testing/README.md) for supported builds, checks and live coverage.
