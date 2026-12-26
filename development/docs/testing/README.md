# Workshop playback in Skyrim Autotest

[Русский](README.ru.md) · [Build](../engineering.md) · [Player guide](../../src/main/README.md) · [0.2.0 alpha results](0.2.0-alpha.md)

## Offline checks

Run CTest, CheckPackage.py and CheckStaging.py as described in the
[build instructions](../engineering.md). The portable tests replay synthetic
hand samples. If Python is available, the playback test covers passive waits,
key ownership, aiming commands and inventory receipts on synthetic data.
It can also run alone with `python -B development/src/test/PlaybackTests.py`.
On Windows the SKSE query test reads the library metadata and
checks supported runtime versions without calling SKSEPlugin_Load.

The scripts exercise an owned new game through the existing DevBench input queue
or the virtual OpenVR driver. There is no test-only way to set quest state,
strike counts, heat, brewing progress or a result inside TIC. Gameplay output
comes from the normal SKSE plugin. The test profile uses the debug trace to
record the height of each VR placement and motion samples in TIC.log.

## Configure the lab

Use the existing test instances only. The working routes here are `mo2 se test`
with Bridge 8938 and `mo2 vr test` with Bridge 8937. The core base profiles are
`Skyrim Autotest SE` and `Skyrim Autotest VR`. Each needs its matching SKSE,
Address Library, Skyrim Autotest and DevBench. Do not enable two copies of TIC.
No changes to the game installation, ordinary MO2 instances or overwrite are needed.

Use the shared Skyrim Launch Queue guide under
`%LOCALAPPDATA%\Skyrim Launch Queue\START-HERE.md`. Use a separate setup
ticket for staging on this machine. Wait for an acquired grant with canLaunch
true and a closed MO2 before touching test folders. Keep the ticket key private.
With a freshly verified target/package tree and the chosen test path in `$mo2`,
run one of the following. The commands create only a mod and a profile inside
the specified existing instance.

```powershell
python -B development/tools/stage_test_profile.py --autotest se --mo2 $mo2 --trace
python -B development/tools/stage_test_profile.py --autotest vr --mo2 $mo2 --trace
```

The helper adds `test_TIC_Workshop_SE` or `test_TIC_Workshop_VR` to a profile
named `TIC Workshop SE` or `TIC Workshop VR`. Local INI and save settings
are required. No saves are copied. Inspect the selected profile for conflicting
hotkeys or other providers. End the setup ticket before using a managed run.
To compare the staged runtime with the archive, add `--staged "$mo2/mods/test_TIC_Workshop_SE"`
to the CheckPackage.py command, substituting the matching mod folder for VR.
The only additional INI setting accepted is a debug trace.
The older mode with no `--autotest` option is a standalone desktop profile
builder and does not supply the Autotest base mods.

Create a private config from the installed se-core or vr-core template with
the right test instance and a dedicated runtime directory. Add the test mod to
required_mods. The VR runtime must already contain the verified virtual driver
dependencies from the local Autotest deployment. Do not put operator configs,
driver packages, tokens, logs or game saves into this repository.

## Run and read the results

The default English HUD, right-handed layout, enabled gestures, zero pitch
offset, and default reach and height are used for the scenarios. Choose the
matching case and a new JSON path. Use the official Autotest.cmd from the
selected edition and supply the dedicated profile name. The managed runner
takes its own queue ticket.

```powershell
python -B development/src/test/AutotestScenarios.py vr --out $scenario
& $tool --config $config config-check --scenario $scenario
if ($LASTEXITCODE) { throw 'Check the configuration and scenario before launch.' }
& $tool --config $config run --json --requester "TIC VR" --profile $profile --scenario $scenario --launch-attempts 1 > $report 2> $diagnostic
python -B development/src/test/CheckRun.py $scenario $report
```

The `se` case starts in QASmoke. It checks keyboard availability and uses
DirectInput scan codes 66 (F8) and 65 (F7) in script mode. The `se-save` case
needs allow_owned_save_load in the private, disposable configuration. It
records a hot hit and a filled pot, then changes the selected item and discards
the mixture. It checks the restored stations after loading the owned ESS/SKSE
pair in the same process.

The `se-forge` case makes a dagger with real keyboard and attack events in the
game queue. The `se-brew` case pours, cuts, crushes, stirs and filters. The
`se-cycle` case works a sword on both faces, quenches it, and distils a potion
in the same session. Heat the stock with both attack buttons released.
The generator uses a passive wait at the coals and during distillation.
A frame gap over 90 ms interrupts the current input. If a button was held,
release it before resuming. CheckRun.py checks the actual wait receipts.

The brewing script reads the starting angles through Papyrus. Each aim uses
a synchronous DevBench scenario with two console commands on the disposable
player, `player.setangle z` for yaw and `player.setangle x` for pitch in degrees.
It never writes player coordinates. At checkpoints the verifier compares
the observed actor rotation to those angles in radians and checks that the actor
and camera remain in place. TIC uses the ordinary first-person camera ray.
The pose assumes the unmodified QASmoke heading and eye height. The
stirring action uses an explicit 30 s maximum hold and a matching release.
No OS cursor movement or physical mouse test is involved.

The `se-guard` case attempts an exchange without a leather strip. It checks
that the ingot and blade survive, supplies the strip, tries a short tap and
chooses practice. Both materials must remain and no weapon may be issued.

The `vr` case starts in RealmLorkhan. Its matrices use a 1.70 m synthetic HMD, 70 game units/m,
and the wand offset measured in that test world. The two-grip gesture enters
and leaves each station. The hand movements select a sword, heat and flip
the billet, hit its middle and pour water. The assertions inspect the actual
HUD via `_root.TICAlphaInfo.text` and `_visible`. A driver lease ending proves
only that the controls returned to neutral. The renderer and physical controller
experience require separate checks.

The `vr-filter` and `vr-distil` cases prepare only the raw materials in the
attempt-owned game. They exercise the dagger and sword respectively, then the
two brewing routes. They check six zones, quenching, transfers, stirring,
the ladle and the chosen receiver. Exit and re-entry before confirmation check
that both completed results remain available. For both stations the assertions include
material counts and the actual item received, including alternative outputs
that must remain absent. Timing and headset offsets can vary between hosts.
Inspect a failed contact in the sampled poses and the game log before changing
the test trajectory.

For image checks, inspect the game client separately from the window frame.
A black RGB area with a visible border does not establish visibility of the
station. The local SE buffer readback in the [alpha report](0.2.0-alpha.md)
is a separate diagnostic and is unnecessary for replay.

Keep stdout, stderr, the exact scenario and build hashes along with the run
directory. Check result passed, restored true and launchNoticeClosed true,
then inspect state.json, result.json, steps.jsonl, step-*.json and evidence/TIC.log.
Confirm the heat and hit changes, the exposed face, the transition to the knife
and hidden HUD after exit. For exchanges compare actual player GetItemCount
before and after. Use only generated attempt-owned checkpoints for save tests.
CheckRun.py compares the saved responses with the action log and the
requested assertions. It checks key ownership and release, the measured VR
placement height in trace mode, and the TIC log. It reads only local artifacts. A matching
HUD value cannot establish whether the world models were rendered. Inspect
a game frame from the same attempt for that.
After testing, use another setup slot with MO2 closed to retire the dedicated
test mod and profile. Leave other profiles and the shared runner in place.
