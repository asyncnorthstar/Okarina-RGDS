# Okarina experiments and test results

[Porting wiki](../architecture/README.md) · [Open points](../open-points.md) · [Measurement history](../open-points-history.md)

These records explain how the project established hardware capabilities, chose implementation techniques and investigated failures.
Each page links back to the matching chapter of the technical reference.
The records include comparisons with the RG DDS where they explain the choice of guest architecture.

## Find a procedure

| Task | Starting point |
| --- | --- |
| Check a delay, a stutter or a sound gap | [Short replay from a savestate](09-performance.md#short-replays-from-a-savestate) and [commands for the Plus](../savestate.md#replaying-recorded-input-from-a-savestate-on-the-plus) |
| Compare pictures | [Reference frames](10-method.md#reference-frames) and [picture equality](06-graphics.md#picture-equality) |
| Compare two Vulkan changes | [Controlled comparison](12-vulkan.md#run-a-controlled-comparison) and [Linux replay tools](../../tools/linux/vulkan/README.md) |
| Locate a delay between rendering and display | [Frame pacing case study](../vulkan-frame-pacing.md) and [regression diagnosis](12-vulkan.md#diagnose-a-regression) |
| Check the scope of a result | [Route coverage](09-performance.md#what-the-current-measurements-show) and [remaining risks](11-limits-and-risks.md#the-risk-register) |

## Records by chapter

| Records | What they cover |
| --- | --- |
| [01 Execution model](01-overview.md) | Native execution, the original recompiler plan and the builds used for comparison |
| [02 Game image](02-3ds-hardware.md) | USA Rev 1 headers, memory layout and instruction counts |
| [03 Handhelds](03-rg-ds.md) | CPU compatibility, firmware checks, display mapping and differences between devices |
| [04 Guest execution](04-native-execution.md) | Instruction checks, the translated guest, game hooks and interpolation |
| [05 Kernel and services](05-hle-kernel-and-services.md) | Call traces, scheduler comparisons and service replies |
| [06 Graphics](06-graphics.md) | Frame capture, picture comparisons, screen geometry and texture decoding |
| [07 Sound](07-audio.md) | Voice traces, clock choices, sound gaps, ring reads and wake behaviour |
| [08 Boundary and app](08-boundary-and-app.md) | Process startup, shared memory, controls, savestates, packaging and recordings |
| [09 Performance](09-performance.md) | Timing criteria, profiles, storage, memory, heat, successful changes and failed trials |
| [10 Method](10-method.md) | Reference images, host checks, ROM tests and assumptions that failed |
| [11 Compatibility](11-limits-and-risks.md) | Forced entrances, game faults, playthrough coverage and firmware dependence |
| [12 Vulkan](12-vulkan.md) | Rendering costs, shader preparation, caches, panel output and paired trials |

## Interpreting a result

- Match the device, firmware, player build, route and settings. Some records describe older renderers, menu options or launch flags.
  Use the [wiki](../architecture/README.md) for the current design and [development guide](../development.md) for the current workflow.
- Distinguish a host check, a replay on a handheld and a session played from the start.
  A short replay can isolate a delay. A longer run can reveal cache pressure, heat or a problem with the preceding state.
- Compare the same guest frames and identify which caches were warm. Keep the two panels separate.
  Count sound loss and long intervals as well as average frame rate.
- Read dates, references to the current build and conclusions in the context of each record.
  A proposal in an older entry can have a different outcome in a later one.

Record the procedure, conditions, result and remaining uncertainty together.
Keep the game, recordings, saved data and generated images outside Git under the [clean-room rules](../architecture/10-method.md#game-data-stays-out).
