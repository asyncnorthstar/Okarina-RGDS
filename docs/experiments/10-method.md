# Comparison procedures and development experiments

[Experiment index](index.md) · [Technical reference](../architecture/10-method.md)

Follow the [clean-room rules](../architecture/10-method.md#the-clean-room) for all comparisons.
Use local copies of the game, recordings and reference images. Record the build, inputs and environment with each result.

## Limits of reference observations

An observation can mislead. Azahar runs the game as the only process. So an answer that depends
on other processes, such as the HOME Menu or the first client of GSP, shows Azahar's choice and
not the hardware's. One early fix rested on such an answer. It made the game take a path that 3dbrew
says official applications "normally" do not use. We dropped the fix before the merge.

The [behaviour notes](../architecture/10-method.md#two-teams) cover the combiner's sources when a unit is off, fragment lighting and texture wrap with dot3.
On 2026-12-09 the private reference collection held 212 files, including the Linux man-pages 6.13 description of `futex(2)`.
The [source list](../reference/SOURCES.md) identifies the public documents.

## Reference frames

A reference frame is a picture of a known moment of the game, made with the [oracle](../architecture/10-method.md#the-oracle). Reference frames live in `build/reference/`, never in git. We reach the same
moment in both programs with a save, an input script and, where needed, the GDB stub.

`sh tools/route-compare.sh <route>` compares the pictures at the checkpoints in `docs/input/<route>.checkpoints`.
It reports each checkpoint. If a difference exceeds the tolerance, the final line names the checkpoint furthest over its limit.
A picture is accepted only by a comparison against a
reference or by the maintainer's eye. Once accepted, our own picture of that moment becomes a
regression golden under `build/golden/`, and `tools/golden-check.sh` compares later runs with
it. Generate a fresh set after switching to Vulkan. Never relabel old images.

```sh
sh tools/golden-check.sh --make build/golden/title-vulkan
sh tools/golden-check.sh build/golden/title-vulkan
```

Inspect both screens before accepting the new set. To use it in the ROM tests,
set `HOST_SET=build/golden/title-vulkan`. The host check matches the line
`Vulkan device <name>` in `renderer.txt` against the replay probe.
For `sh tools/golden-check.sh --device FRAMES SET`, put the same line from the
device log in **both** directories. Supply `136`, `266` and `616` as
`<frame>-top-device.png` and `<frame>-bottom-device.png` in each, with
`shift 16` in `SET/frames.txt`. A device comparison needs no host replay.

## Investigating a STOP

The [STOP line](../architecture/10-method.md#the-stop-line) identifies the unsupported operation.
Replace the ROM path, offset and size with the values for the local import.

### The loop

1. Run the game on the host:
   `sh tools/run-guest.sh build/import/code.elf 60 build/guest/guest --romfs "$ROM:$OFFSET:$SIZE" --save-dir "$(mktemp -d)" --frames 60`.
2. A final `guest: STOP …` is the work.
3. If the run ends `guest: END`, record it with `--capture` and replay it with `pica-replay`.
   Its `pica: STOP …` is the work.
4. If nothing stops, compare our picture with the reference frame of the same moment.

"No STOP" proves only that nothing stopped. It does not prove that the picture is right. The
title screen once replayed to the end without a stop and was still mirrored.

### Finding stops nobody has reached

A run reaches only the places its input visits. Two tools look further:

- `tools/scene-sweep.py` loads every entrance of the game and runs each for a few hundred
  frames. A sweep loaded 1526 of 1581 entrances to the end with no guest STOP.
- `tools/material-sweep.py` judges every material in the RomFS against what the renderer
  handles.

Each new STOP from a sweep becomes work.

## Host first, then the device

| Question | Check | Limit of the result |
| --- | --- | --- |
| Do both guests produce the expected results? | [Guest tests](../../tests/guest64/) with `qemu-arm` and `qemu-aarch64` | The native seccomp filter needs a device test. |
| Does the renderer reproduce a recorded picture? | Headless Vulkan with `pica-replay` | Compare exact pixels on the same Vulkan device. Lavapipe, Mali and Adreno can differ. |
| Does the app handle a change in platform state? | [App tests](../../tests/app/) with platform substitutes | The real driver, displays, controls and audio sink still need a device test. |
| Does the change improve play? | Run the installed package on the target device. | A short replay covers the selected scene, settings and device. |

The first device build ran at about 5.6 FPS and showed the screens in the wrong order.
Host tests had missed both problems. Test the smallest complete path on the device early.

For repeatable slowdowns, stutter or audio loss, start with a
[short replay from a savestate](09-performance.md#short-replays-from-a-savestate).

1. Save before the problem. Keep the input, settings, build identity and original logs.
2. Restore the same state and input for the control and for each change. Include the same warm-up.
3. Compare the same guest frames and the recovery. Check both panels, the longest gaps and any inserted silence.
4. If the short replay misses the fault, start earlier. Use the full route to confirm the result.

For startup work, record which caches were empty. A restore after startup cannot measure the first launch.
For image comparisons, record whether pose selection was fixed. Adaptive play can omit a different intermediate picture after a restore.

## Tests

`sh tests/run.sh docs` runs one area. Each selected area must exit successfully and end with `AREA <area>: PASS`.
The driver checks the verdict even when the process exits with code 0.

| Command | When | Checks |
| --- | --- | --- |
| `sh tools/preflight.sh --fast` | Before a commit | Build, working-tree guard, areas selected by staged paths and the docs tests |
| `sh tools/preflight.sh` | Before a merge or push, and in CI | Build, both guards, all fixture areas, development APK and ROM stage |

The [fast stage](../development.md#checking-your-work) always selects `docs`. Unknown paths select every area.
`FAST_PATHS` can supply a file of paths for an unstaged change. The Git hooks are optional.
CI runs the full stage for pull requests, pushes to `main` and manual runs, including documentation changes.

Preflight checks the build and required outputs before it starts the tests.
The full stage can run fixture tests, the APK build and the ROM stage at the same time.
Their individual times can therefore add up to more than the elapsed time.
Check the final verdict for skipped checks. A missing local ROM gives `ROM STAGE: SKIPPED`.
This leaves the game tests unverified even when preflight passes.

### Tests inside the loader

The [synthetic guest programs](../../tests/guest/) use the real loader.
Most use `guest_test.h`. Assembly tests cover instruction rewrites.
The programs report results through `OutputDebugString`. They exercise successful calls and invalid arguments.
Use `sh tests/run.sh guest guest64` to check both execution paths on the host.
The driver builds the programs once per run. Each area gets its own copies and
private saves. When the 32-bit binaries match, the comparison can use the completed
32-bit logs and exit codes from this run for programs with the same inputs.
It runs both paths itself for other programs or when you select only `guest64`.
Each path must reach the expected outcome. Random programs must produce the full
sequence of register dumps and exit normally. Service tests check each selected
save point and compare the entire remaining audio stream after a restore.

### The ROM stage

[The ROM tests](../../tests/rom/run.sh) use the local USA Rev 1 image by default.
Other regions need a matching game image. The driver reports checks that apply only to USA.
The checks cover the container, RomFS, title patches, recorded input and savestates.
The divider and panel tests share the unmodified title recording and its digest
within a single run. Each still records and checks its own patched version.
On hosts with at least four available CPUs, `setsid` and `pkill`, the driver starts
the graphics comparisons after the panel test. It runs the remaining checks in order while
the graphics tests use a private directory. It waits for the worker and checks
its exit status and final line. Set `AREA_SERIAL=1` to run every check in sequence.

[The savestate comparison](../../tests/rom/checks/state-same-frames.sh) runs an uninterrupted route,
a run that saves at frame N and a new process that loads the state and continues to frame M.
It checks the title at frames 30–60 for all regions. The sword route at 4000–4600 uses USA input timings.

| Mode of [`tools/state-same.sh`](../../tools/state-same.sh) | What must match from N through M |
| --- | --- |
| `capture` | The frame records byte for byte and the pictures from the restored renderer |
| `boundary` | The digests of both screens from `pica-live` as the guest supplies the records |

Each mode has its own guest processes and working directory. With at least two CPUs and
no `AREA_SERIAL`, the two modes run concurrently. The capture check compares the records
as a stream. The driver checks both exit codes, the GX fingerprint counts and all
`M − N + 1` pictures. The audio comparison uses the DSP block count in the saved state
and the final count from the guest. The resumed WAV file must contain the entire interval.
See [Savestates](../savestate.md) for the state files.

The [USA save test](../../tests/rom/checks/save-kill.sh) creates a checkpoint at frame 900
in the first writer. The test verifies that the checkpoint has an empty save archive
and precedes the first interrupted write. Writers 2 through 9 load it into separate
fresh saves. Every reader and the final uninterrupted writer start from the game image.
The test checks the exit status and named step for all nine write interruptions
and all six recovery interruptions.

CMake builds `rom-vulkan-catalog` with the host tools. Each run still derives the
pipeline keys from the local game and compares both vertex input layouts.
The [tools tests](../../tests/tools/run.sh) use synthetic input to exercise the ROM
checks even on hosts without a game image.

### Assumptions

An assumption in code is a comment in one fixed form:

```
// ASSUMPTION: <fact>; flips if <what>
```

The "flips if" part names the evidence that would make it false. A reader can then check the
condition instead of trusting the claim.

Keep the observation that disproved an assumption. These examples affected the design.

| Belief | What disproved it |
| --- | --- |
| `.code` is compiled ARM11 code | it scored 7.30 % of words with the "always" condition against 6.25 % for random data; it was compressed |
| the exheader's flags say `.code` is not compressed | the flag is one byte at `+0x0D`, read by its documented field, and it was set |
| the lower panel's touch goes to display 2 | the maintainer's look at the device |
| one raw gyroscope unit is 1/16 °/s | the game divides the coefficient out again; one unit is 1 °/s |
| save files written through need no commit | a kill between the game's writes left a torn save |

## Spikes

A spike is a short, time-limited test of one question. It has a timebox set before it starts,
and it ends with one of three verdicts: keep, kill or needs-more. A verdict is written for
someone who did not run it, and it records what the spike cost.

Some spikes that changed the project:

| Question | Verdict |
| --- | --- |
| Can the device execute the game's ARMv6K code natively? | keep: identical results to `qemu-arm -cpu arm11mpcore` on every word tested; this ended the recompiler |
| Can an installed app start a 32-bit process and share memory with it? | keep: yes, without root |
| What does the rest of boot need, with guessed replies? | keep: a throwaway run listed the rest of the phase; an estimate of 15-30 steps became 8 |
| Does a frame cross between the processes with a blocking wake-up? | keep: about 65 µs one way |
| Can the frame divider alone give 60 FPS? | It doubles the speed of the game. [Interpolation](04-native-execution.md#picture-in-between-lever) keeps the logic at 30 Hz. |
| Does a performance hint let the device lower its clocks? | kill: the clocks never moved |

The private working repository keeps all of them.

## Rules we learned

1. **Check the field in the specification.** The exheader byte at `+0x0D` identified compressed code after a day of measuring the wrong data.
2. **Check the installed package.** A standalone test can use different clocks, drivers or launch options.
3. **Record the build, inputs and conditions with each result.** A rate without a route and measurement window cannot identify a regression.
4. **Check the verdict as well as the exit code.** An earlier CI job passed when the test files were missing.
5. **Keep the first STOP and compare the picture.** A run once finished with a mirrored title screen.
6. **Check panel order on the device.** Android display numbers alone led us to swap the two screens.
7. **Separate reachability from behaviour.** An entrance sweep can force combinations of scenes and game state that normal play never uses.
8. **Keep test inputs on the guest clock.** Wall time in `GetSystemTick` made logs differ. A clock that advanced only on that call left a yield loop waiting forever.
9. **Trace the whole wait.** A missing accelerometer event blocked the ocarina. In another run a display delay interrupted the sound.
10. **Separate failures by scene and interval.** An average over a route hid late pictures at area changes.

On the RG DS, a small program established that the CPU and kernel could run the game code directly.
The RG DDS failed the same execution requirement. The [guest selection test](../../app/jni/guest_pick.h)
uses the kernel's response to select the execution path.

## Sources

- `docs/guest-process.md` §9: what `qemu-arm` cannot test
- `tools/run-guest.sh`, `tools/route-compare.sh`, `tools/scene-sweep.py`, `tools/material-sweep.py`: the work sources
- `tests/rom/checks/`: facts that the real program shows, as checks
- `docs/reference/SOURCES.md`: the public addresses of the saved documentation pages
- `tests/run.sh`, `tools/preflight.sh`: the gate's two stages and verdict lines
- `runtime/shared/boundary.h`, `runtime/pica/lighting.cpp`: examples of a saved-page citation and an `ORACLE-NOTE`
