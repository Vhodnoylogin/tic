# TIC — Trully Immersive Craft

[Русский](README.ru.md) · [Player guide](development/src/main/README.md) · [Testing](development/docs/testing/README.md)

Shape a hot billet with tongs and a hammer, or brew a potion by hand in Skyrim.
TIC **0.3.1 alpha** is in development for Skyrim SE 1.7.104.0 and Skyrim VR 1.4.15.0.
Both editions use one SKSE plugin. Forge an iron dagger or sword.
Brew potions of health, magicka or stamina using water, wine or mead.
Straining restores the chosen attribute. Distilling increases its maximum.

The original TIC source and assets are **free and open source** under the
[MIT License](LICENSE). Keep the copyright notice and license with copies.
[Third-party notices](development/docs/third-party/README.md) cover the dependencies.

## Source and release layout

```text
architecture/graph/      Historical requirements, decisions and evidence
development/docs/        Engineering, asset generation and testing guides
development/src/main/    SKSE plugin, shared models, settings and player guides
development/src/test/    Model tests, package checks and Skyrim Autotest scenarios
development/tools/       Asset generation, packaging and test profile setup
target/                  Ignored build products and local archives
```

Development is on `develop`. See [architecture and history](architecture/README.md)
for the scope of the earlier desktop prototype. The archive contains runtime files,
player guides, licenses and a file manifest. Build tools and tests stay in the repository.

## Installation

Install a built ZIP in a dedicated Mod Organizer 2 profile. Enable the matching
SKSE and Address Library, install the Visual C++ x64 runtime and disable older
TIC versions. Keep the supplied meshes and textures loose. No ESP is needed.

Use **F8** for the forge and **F7** for the apothecary. In VR, sheathe your weapons
and hold both grips for 1.2 seconds. Raise the left hand for forging or the right
for brewing, then release both. To use the hammer and brewing tools in your left
hand, set `LeftHanded=1` under `[VR]` in `SKSE/Plugins/TIC.ini` before
starting Skyrim. Entry gestures stay the same.

With left-handed tools, use the tongs in your right hand to move the stock
to the coals on the right and the bath on the left. Select the blade with
the left trigger and flip the stock with the right. To choose a potion base,
hold the jug upright and tap the left trigger before pouring. Hold the left
trigger for one second to take a finished item.
See the [controls and recipes](development/src/main/README.md).

## Build and verify

Run the following from the repository root for the simulation tests on Windows.

```powershell
cmake -S . -B target/model -A x64 -DTIC_BUILD_PLUGIN=OFF
cmake --build target/model --config Release
ctest --test-dir target/model -C Release --output-on-failure
```

For the DLL, follow the [engineering guide](development/docs/engineering.md)
and [asset build](development/docs/ASSETS.md). After both builds, run
`python -B development/tools/package.py`. The default output is
`target/release/TIC-0.3.1-alpha-SE-VR.zip`. The [test guide](development/docs/testing/README.md)
separates offline verification from in-game checks with a virtual headset.

[Repository](https://github.com/Vhodnoylogin/tic) · Developed with [OpenAI Codex](https://github.com/openai/codex).
