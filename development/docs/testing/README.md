# Workshop playback in Skyrim Autotest

[Русский](README.ru.md) · [Build](../engineering.md) · [Player guide](../../src/main/README.md) · [0.3.1 results](../../src/test/results/0.3.1-alpha.md) · [0.3.0 results](../../src/test/results/0.3.0-alpha.md) · [0.2.0 results](0.2.0-alpha.md)

## Offline checks

Run CTest, CheckPackage.py and CheckStaging.py as described in the
[build instructions](../engineering.md). The portable tests replay synthetic
hand samples. If Python is available, the playback test covers passive waits,
key ownership, aiming commands and inventory receipts on synthetic data.
It can also run alone with `python -B development/src/test/PlaybackTests.py`.
On Windows the SKSE query test reads the library metadata and
checks supported runtime versions without calling SKSEPlugin_Load.

The `virtual-hands` test converts the generated driver matrices back into
station-local poses and passes them to a separate executable linked to TIC's
model. It samples both hands at nine rates from 30 to 180 Hz with offsets
of −3.17, −2, 0, 2 and 3.17 game units. The publish/observe intervals of
75, 120, 200 and 250 ms are synthetic. They exercise stepped input with no
interpolation. The slowest brewing trajectory is expected to overheat and
yield tier I. A separate series models a 125 ms publish and 125 ms per
additional observation during stirring. It must retain tier II.

The wine recipe also runs with one knife or pestle pose held at its
previous position for the entire input interval. All 70 individual
positions are tried on both hands with unchanged timing and buttons.
The four actual cuts and four pestle contacts must still yield tier II.
Holding the tool still for a whole preparation stage must instead stop
progress at that stage. These checks model a stale pose. They cannot
replace a missing in-game reading, measure physical reach or verify
haptic feedback.

The `inventory` test compiles the same Feedback.cpp against an isolated
inventory fixture. It checks ingredient and liquid counts before and after
delivery, changes since the preview, missing records, short removal, and a
failed delivery with an existing item stack. The private header under
`development/src/test/inventory` is visible only to this test. It can check
TIC's refund requests but cannot guarantee that the engine honours them.

The `desktop-stir` test projects the actual console yaw and pitch pairs
onto the pot in QASmoke coordinates. It checks whether the compiled brewing
model reaches scooping from a hot mixture at nine rates and three eye
heights. Each view change is a single step. Neither camera damping nor the
timing of the game's input queue is simulated here.

The scripts exercise an owned new game through the existing DevBench input queue
or the virtual OpenVR driver. There is no test-only way to set quest state,
strike counts, heat, brewing progress or a result inside TIC. Gameplay output
comes from the normal SKSE plugin. The test profile uses the debug trace to
record the height of each VR placement and motion samples in TIC.log.

Use [CheckBench.py](../ASSETS.md) to check bottle sightlines, funnel and
cauldron wall contact and receiver clearances on the generated NIF files.
Pass `--model target/workshop/Release/tic-workshop-tests.exe` to compare
the hammer and tongs with the compiled contact points and check the
simulated blades against the wooden bath. The forge simulations include 81 sets
of displaced blows at 30, 72 and 120 Hz on both faces of an angled blank.
With local installations, run `python -B development/src/test/CheckGameData.py --model target/workshop/Release/tic-workshop-tests.exe "$seData/Skyrim.esm" "$vrData/Skyrim.esm"`.
This checks form types, editor IDs and effect links directly in each installed master.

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
After verifying the release ZIP, select the test path in `$mo2` and run one
of the following. The helper reads the ZIP in `target/release` directly.
Use `--archive` for a different local path. Entries and SHA-256 values are
checked before the helper writes the mod or creates its profile.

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
A trace setting is allowed in the test copy. For a previously verified ZIP
you can remove the build tree and pass the SHA-256 from its original full
check as `$digest`. Use the digest for the matching revision in the
[report](../../src/test/results/0.3.1-alpha.md#verified-archive). The retained
archive check compares the exact ZIP, its entry list and digests, and
the two billet streams. A new ZIP still needs the full build check.

```powershell
python -B development/src/test/CheckPackage.py target/release/TIC-0.3.1-alpha-SE-VR.zip --sha256 $digest --staged "$mo2/mods/test_TIC_Workshop_SE"
```

Omit `--staged` when checking the archive alone. For VR use its own test mod
path. The `--left-handed` switch permits the corresponding VR hand setting.
The older mode with no `--autotest` option is a standalone desktop profile
builder and does not supply the Autotest base mods.

Create a private config from the installed se-core or vr-core template with
the right test instance and a dedicated runtime directory on D: in this workspace. Add the test mod to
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
DirectInput scan codes 66 (F8) and 65 (F7) in script mode. The `se-save` and `se-formula-save` cases
need allow_owned_save_load in the private, disposable configuration. It
records a hot hit and a filled pot, then changes the selected item and discards
the mixture. It checks the restored stations after loading the owned ESS/SKSE
pair in the same process.

The `se-formula-save` variant selects Nord mead before pouring. It verifies that
the recipe stays locked while full and restores after discard and load.
The `se-magicka` and `vr-magicka` cases use opposite receivers and different
ordinary Wine records. The SE case checks refusal without wine, both ingredients
retained and a retry with the alternate bottle. A cancelled hold between those
attempts must show the price of the replenished recipe immediately.
The `se-stamina` and `vr-stamina` cases use mead with the still and filter
respectively. In `vr-gaps`, clustered sword blows leave gaps. Separate repair
strikes should clear the advice and allow quenching. Use `vr-workshop-magicka`
to perform that repair and distil a wine batch in the same world.

`vr-left` works the dagger with the left hand, moves the tongs with the right
hand and filters the health recipe. In `vr-left-magicka`, check the left trigger
for sword selection, right trigger for flipping and a cancelled practice hold
before claiming the sword. At the pot the empty right hand tries to change
the recipe and pour. The left hand then selects wine, distils the mixture
and takes the potion. `vr-left-stamina` works a sword in 12 blows, cycles
twice to mead, filters the batch and tests an interrupted reset. Both triggers bring up the warning.
With only the left trigger still down for over a second, the bottle must
stay put. Check the second tracking sample and prices before a fresh press.
The three routes move the hands aside for inspection after brewing.
Stage and check these cases with `--left-handed` on both
stage_test_profile.py and CheckPackage.py.
The stock archive defaults to the right tool hand. A normal staging pass
restores that TIC setting.

Use `--game-hand left` on both stage_test_profile.py and AutotestScenarios.py
to check Skyrim VR's own handedness. This is independent of `--left-handed`.
The staging tool changes only the existing `[VRInput]` / `bLeftHandedMode`
in the local test profile. The scenario reads the effective value with
Utility.GetINIBool before and after play. CheckRun reports `skyrimGameHand`.
Omitting the switch leaves the current game preference unchanged. Pass
`--game-hand right` to restore a right-handed fixture. The two added reads
change step numbers, so choose frame intervals from the generated scenario.

If VRIK publishes its finger API, CheckRun
checks that poses match the physical hands and that each hand is released
before leaving the station. CheckRun also compares paired OpenVR publications
and tracking responses for the headset and both controllers. A matching pose
alone cannot confirm tool contact. Check the corresponding strike, recipe
state, inventory change and a frame from the owned game process where available.

For each scripted VR blow, the verifier checks the face, zone, working
temperature, force and deviation from the requested Y. `maxStrokeErrorY`
reports the greatest deviation in station units. In the continuous stirring
sequence, keep all 116 poses, sample tracking at every fifth position and
check `firstTurn` in the HUD halfway through. The driver reports the same
sequence and time fields for multiple poses, so the comparisons describe
the observed transforms and buttons only.

Compare `immediatePairs` with `trackedPairs`. At two-grip release only,
the first read must already show neutral controls. Both controllers may
still have the exact previous grip transforms if the next scheduled read
shows both neutral poses before any further input. `delayedReleases`
lists those first reads by step. Every other paired read, including each
strike and trigger, must match immediately. For close inspection, put
frame captures inside stationary holds. A capture overlapping a motion
does not justify ignoring a mismatch. A failed paired check keeps its
nonzero exit code. The error includes the step, action and independent
observations when the rest of the replay has sufficient evidence.

The `grips` summary compares accepted two-hand holds and full releases
before the station switches. It counts sneaking at those two instants.
Player Z and eye-height spread are sampled on grip changes and accepted
holds. The `vrHeightSpread` fields cover separate settled placements.
A detected crouch on a hold can end before placement. These snapshots
cannot rule out a brief jump between readings.

The `se-forge` case makes a dagger with real keyboard and attack events in the
game queue. The `se-brew` case pours, cuts, crushes, stirs and filters. The
`se-cycle` case works a sword on both faces, quenches it, and distils a potion
in the same session. The `swordZones` summary counts actual contacts from
heel to tip on each face. The verifier matches each scripted hammer tap
to a hot contact on the expected face, checks the direction of the pass
and requires at least two blows per zone. Heat the stock with both
attack buttons released.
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
chooses practice. The tap must show the replenished price and a partial hold
percentage. Both materials must remain and no weapon may be issued.
`se-workshop-save` continues from the reset. It saves a sword in progress and
a mead batch, discards that batch and reloads the checkpoint. Enable owned
save and load as for `se-formula-save`. Run the wine retry in `se-magicka`
separately to keep the stirring commands out of the lifecycle event window
used by the save check.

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
The observer skips samples with a uniform central RGB region, even when
the border and alpha channel vary. A nonuniform frame still needs a visual
check for station placement and legibility. The local SE buffer readback in the [alpha report](0.2.0-alpha.md)
is a separate diagnostic and is unnecessary for replay.

### Optional frame observations

Run `development/src/test/ObserveFrames.py` alongside the current managed
attempt. Pass its private working directory with `--job` (scenario.json and
the redirected managed.json), `--runtime`, `--game` and one or more zero-based
`--interval FIRST LAST` ranges in increasing order without overlap. For VR pass the Autotest
`--window-frames <window_frames.exe>` tool to sample the game mirror.
For animation phases, `--delay-ms FIRST MS` schedules the sample within a
selected interval. For example, `--interval 207 210 --delay-ms 207 850`
waits 850 ms after the observer first reaches that range. This affects
only the observer. Use the actual immersion indices in your scenario.
The script checks the scenario hash, mod, executable, process creation time,
and step range around each sample. It reads the live path and creation
time on a single limited-query handle in Windows. A missed interval supplies no evidence.
Its `--timeout` covers the entire observation, including queue time. The default
is 2,400 seconds because Autotest 0.5.1 can wait 1,800 seconds before launch.

For the SE buffer diagnostic build the optional `TICFrameProbe` target. Under
a setup ticket, add only that DLL to SKSE/Plugins in the disposable TIC test
mod after checking for other providers. With no `--window-frames`, the script
requests individual frames under `target/test-frames/<pid>-<birth>`. The probe
only handles unpaused SE 1.7.104 in QASmoke with TIC and DevBench loaded.
It reads the game swap chain on demand, without modifying rendering settings.
Its buffer holds up to 1,920 × 1,080 pixels. Request at most 18 samples
in the first three minutes after data load. The observer's queue allowance
does not extend this in-game sample window.
Keep the probe out of the shipping ZIP and ordinary game profiles. Remove it
in the next setup slot after diagnostic runs. Remove the matched sample
directory with the finished attempt. Never fall back to native screenshots.

While verifying each run, keep its stdout, stderr and exact scenario available.
Check result passed, restored true and launchNoticeClosed true,
then inspect state.json, result.json, steps.jsonl, step-*.json and evidence/TIC.log.
Confirm the heat and hit changes, the exposed face, the transition to the knife
and hidden HUD after exit. For exchanges compare actual player GetItemCount
before and after. Use only generated attempt-owned checkpoints for save tests.
CheckRun.py compares the saved responses with the action log and the
requested assertions. It checks key ownership and release, the measured VR
placement height in trace mode, and the TIC log. The default VR fixture requires
one standing placement per entry, 53 units below the current head. The report
also shows the within-run range of actor Z, eye height above the actor and
station Z. A crouch during the initial grip is measured separately from the
settled placement. The checker reads only local artifacts. A matching
HUD value cannot establish whether the world models were rendered. Inspect
a game frame from the same attempt for that.
Keep the case, build hash and a brief account of the result or failure in
development/src/test/results. After checking restoration, empty restoreErrors,
unchanged original saves and the closed ticket, remove the owned run directory
and temporary diagnostics including backups, logs, captures and dumps. Preserve
any files needed for an incomplete restoration. After the series use another
setup slot with MO2 closed to remove only the owned test mod and profile.
