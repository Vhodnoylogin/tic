# TIC — Trully Immersive Craft

Desktop forging alpha for Skyrim SE runtime 1.7.104.0. The SKSE plugin checks
this version on load. Start with F8 (StartKey in Data/SKSE/Plugins/TIC.ini).
The full in-game forging and save/load cycle remains unverified.

## Build from the repository root

Use CMake 3.25+, C++23 and an x64 Visual Studio generator. For model tests only:

```powershell
cmake -S . -B target/alpha -A x64 -DTIC_BUILD_PLUGIN=OFF
cmake --build target/alpha --config Release
ctest --test-dir target/alpha -C Release --output-on-failure
```

For the plugin configure the same build with -DTIC_BUILD_PLUGIN=ON and
-DTIC_COMMONLIB_DIR:PATH=../../Tools/CommonLibSSE-NG. Supply the SDK dependencies
(spdlog, DirectXTK, rapidcsv and OpenVR headers) via the SDK checkout and your
CMake toolchain. Use a fresh build tree when changing toolchains.
TIC_COMMONLIB_LIBRARY optionally selects a matching prebuilt CommonLib library.
Repeat the Release build and tests.

Follow [asset generation](development/docs/ASSETS.md), then run
`python development/tools/package.py` with clean target/package output.
It combines target/alpha/Release/TIC.dll, the INI and generated assets into
target/package and a ZIP under dist. For isolated testing run
`python development/tools/stage_test_profile.py --mo2 <test-instance>`.
This stages the TIC Alpha profile using SE-Testing as the default template.
Provide SKSE64 and Address Library in the test instance.

## Source history

[Architecture snapshot](architecture/graph/graph-snapshot.json) preserved from
6ea3898ed08f3175a8e5c3e7013f0920740a9e0d. Its paths and evidence refer to
5b03ce9d3c563e71168e191f197f6e0e41e06bd4. Historical src files now live directly
in development/src/main alongside include/ and config/. Tests moved to
development/src/test and scripts to development/tools. The historical installed
DLL has no confirmed build provenance.
