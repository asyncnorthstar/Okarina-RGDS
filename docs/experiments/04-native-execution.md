# Guest execution and title patch checks

[Experiment index](index.md) · [Technical reference](../architecture/04-native-execution.md)

[Execution model](#choosing-an-execution-model) · [Native instructions](#native-instruction-counts) · [64-bit guest](#the-64-bit-guest-translated-code) · [Title patches](#title-specific-checks) · [Host tests](#running-on-the-host)

## Choosing an execution model

The [architecture overview](../architecture/README.md#overview) describes how the app and guest divide the work.
The native execution measurements use the RG DS unless a section specifies another device.
The [RG DDS comparison](#the-64-bit-guest-translated-code) explains why that device requires translation.

### History: from a recompiler to native execution

We first planned a static recompiler. It was to translate the ARM11 code into C and compile the C
for ARM64. The first phase built instruction decoders, a block-recovery tool (`romtool cfg`) and
an oracle harness. Its gate asked for 10 000 generated blocks that match QEMU. When we stopped,
it had generated none.

On 2026-11-25 we tested whether the RG DS could run the game code directly. The kernel
configuration showed `CONFIG_COMPAT=y`. A 16 KiB test program in hand-written assembly, loaded at
`0x00100000`, matched `qemu-arm -cpu arm11mpcore` on all [32 CPU result words](#differences-between-the-arm11-and-the-device-cpu).
The test also showed that all 3DS regions map at their own addresses and that the guest can catch a `svc`.

The test ran from a root shell. A second spike, on the same day, started the same program from an
installed, unprivileged app. It also exchanged 2000 requests with the app through a shared file.

We chose native execution for the RG DS.
The static recompiler and `romtool cfg` left the tree on 2026-12-13. Commit `5a2bb03` contains the old tools.

The [shared memory trial](03-rg-ds.md#what-a-crossing-costs) measured about 65 µs per one-way handover on 2026-11-26.
The [Android process checks](03-rg-ds.md#starting-the-guest-process) explain why the empty 32-bit ABI lists on 2026-12-17 could not identify which device could run the native guest.

### Versions and measurements

Okarina RGDS v0.1.0 is the first public release. The v0.0.x tags in the test records identify internal builds.
The v0.0.6 test packages used Vulkan. The default frame rate was 60 FPS.
The source tree at `9ea6fe0` also included
[BananaOS update checks](03-rg-ds.md#bananaos-launcher-updates) and a
[fix for the circular door wipe](#picture-in-between-lever).

The dated tests identify the build, route and settings where available.
Some build identifiers in the original logs have no matching commit in this repository.
Use the linked measurements to identify those runs.

## Native instruction counts

On 2026-11-25 the USA Rev 1 code segment (`.text`) measured `0x3C99A8` bytes, or 992,874 ARM words.
The native guest printed the following counts for the complete segment.

```
guest: patch svc=326 tls=221 barrier=61 cond_svc_like=1261 stub_bytes=10484
```

### How much of the game code we change

The native loader found 608 words for the three instruction rewrites.

| Instruction | Words | Reason for the change |
| --- | --- | --- |
| Kernel call `svc N` | 326, including 4 conditional | Linux would use the call number in `r7`. A stub sends the request to the 3DS handler. |
| Thread-register read | 221, including 53 conditional | A stub supplies the game's thread-local address. The host C library owns the hardware register. |
| CP15 barrier | 61, including 1 conditional | The CPU can execute `DSB` or `DMB` directly. The old instruction would trap into the kernel. |

The loader leaves 1,261 words that resemble a conditional `svc 0` unchanged. They include floating-point constants.
[Native execution](../architecture/04-native-execution.md) describes the tests and the stubs at `0x01000000`.

Title patches are a separate step. The early count of 612 includes the 608 rewrites, one yield in the movie loop and three camera words.
The total depends on the build and settings. The 64-bit translator handles the three instruction classes during translation.
Both guests apply the relevant title patches.

### Identifying instructions in the image

The patcher trusts a pattern only when enough bits are fixed that a data word cannot match by
chance. An unconditional `svc` has 25 fixed bits, a conditional one 21, a thread-register read
20 and a barrier 23. On the game image, each of the four conditional `svc` words with `N != 0` is
an instruction in a recovered code block.

Three rewritten words are outside every block that our block recovery finds: two `svc` and one
barrier. An independent review judged them to be code in functions that the block recovery does
not reach. No run has executed them so far.

The synthetic test program `tests/guest/smoke.s` has one instruction of each kind and checks the
results itself. `tests/guest/run.sh` checks the counts `svc=7 tls=3 barrier=2 cond_svc_like=1`.

The [barrier test](03-rg-ds.md#deprecated-instruction-emulation) measured 359 ns (about 0.4 µs) for an emulated CP15 barrier.

## Register preservation and call overhead

A handler changes only the result registers of its call, usually `r0` and `r1`. All other
registers, the flags, `FPSCR` and `d0`–`d15` come back as the game left them. A 3DS kernel call
behaves the same way, and the game code depends on it. Tests prove this for the core registers
and the flags: a build that skips either restore fails. For `d0`–`d15` the restore exists, but no
test proves it, because no current handler changes these registers.

| Path | Cost per call on the device | Source |
| --- | --- | --- |
| Rewritten site (branch to stub) | about 6 ns (5.84 ns) | spike, 2026-11-25 |
| Safety net (`SIGSYS`) | about 6 µs (6055 ns) | spike, 2026-11-25 |

The safety net is a thousand times slower. It is a net for correctness, not a path that the game
should use. Each `slow path` line names a site that the patcher should rewrite.

`qemu-arm` does not implement seccomp. On the host the guest prints `guest: net seccomp=off`, and
the device prints `seccomp=on`. So a host test must never execute an unrewritten `svc`. A run that
prints a `slow path` line on the device is a run that the host cannot repeat.

## The 64-bit guest: translated code

The CPU of the RG DDS (Snapdragon SG6275P) has no 32-bit state, so it cannot execute the game code.
For it there is a second guest process, `tools/build-guest64.sh`: the same loader, HLE and title
patches, with `runtime/guest64/jit.cpp` in the place of `entry.s`, `patch.cpp` and `trap.cpp`. It
translates ARMv6K and VFPv2 code to AArch64 when the game first reaches it, one block at a time,
and keeps the result. The head of `jit.cpp` lists which host register holds what.

- **Nothing is patched for calls.** A `svc`, the thread register and the barriers are translated.
  The title patches still write into the image and the stub area, before anything is translated.
- **The addresses are the same.** The process is linked above 4 GB, so the game's whole address
  space is free and a guest address is a host address.
- **Unknown code ends the run by name** when the game reaches it, not when a block is translated up
  to it: `guest: STOP jit: <what> at 0x<address> word 0x<word>`. Data can follow a block's exits.
  Thumb, `SWP`, `MSR` with a constant, the `QADD` family, and FPSCR vectors and traps are not
  built. The .text of the USA image has none of them (searched on 2026-12-16); the other titles'
  images were not searched.
- **The CPU needs FlagM** (ARMv8.4); the guest refuses to start without it.
- **A data abort names the game's address**, as on the 32-bit guest. There is no safety net for
  calls (`seccomp=off` in the log): no untranslated `svc` can run.
- **Savestates** work, but not across the two guests: the image's bytes differ, and the load is
  refused by name.

For the movie polling loop the translated guest uses a stub with `svc 0x100` and a branch to the original target.
See the [native poll yield](../architecture/04-native-execution.md#poll-yield) for the scheduler behaviour.

On 2026-12-16 the stripped 32-bit guest was identical before and after the addition of the translator.

`tests/guest64` runs every synthetic program, random code and the savestate scripts under both
guests and compares them. Measured on the RG DDS on 2026-12-16 with 6000 frames of the boss
recording: 0.69 to 0.94 ms a frame, the mean of each 600.

## Title-specific checks

### The boots on the d-pad

The guest's `--boots` places one hook, in the player's button routine (`0x0034CC78`). The routine
returns early wherever the game takes no item. Its loop looks for a newly pressed item button; with
none, and the d-pad's left or right newly down, the stub at `0x010FF400` gives item 69 (Iron Boots)
or 70 (Hover Boots) to the game's own use of an item, `0x0034D688`. That function puts the boots on,
or takes them off when they are worn, with their sound. The d-pad's boots keep the rules of a slot:
not for a child, only boots that are owned, and not while one of the four state bits is set that
keep a slot with boots greyed out (`0x00476C24`). `runtime/hle/boots.cpp` has the addresses.

Checked on the host with the 100 % save (2026-12-18), on both guests: left puts the Iron Boots on,
right changes to the Hover Boots, the same key takes them off. The game ignores a second press that
comes too soon: 51 frames after the first it did nothing, 55 frames after it did, the same for the
d-pad and for a touch on slot I.

Which boots is the app's word (`app_boots`), read at each press. EUR and JPN have no address for the
hook yet; the guest says `guest: boots not offered: <why>` and plays on. A recording holds the d-pad
but not the choice, so a replay needs the settings it was played with.

### Frame divider lever

The game shows a new picture at most at every second top-screen VBlank. Two instructions hold the
constant 2. The frame start at `0x0041AF74` sets the earliest VBlank for the present to "count +
2". The present at `0x003FD3C4` adds 2 to a frame counter. The lever changes both constants
to 1.

A spike showed that the game logic steps once per picture. So with this lever the game draws 60
pictures a second and also runs twice as fast. The lever is a measuring tool, not a way to play.
It prints `guest: lever divider 1`.

### Full-panel lever

The maintainer accepted the full panel on the RG DS on 2026-12-03.
For 4:3 panels the app combines the camera change (8) and the HUD correction (16).
The renderer applies the HUD correction. The app removes renderer bits before it passes the mask to the guest.
The guest prints `guest: lever panel`. The RG DDS has a 5:3 upper panel and needs neither correction.

### Picture-in-between lever

The player passes `--interp-offer 1`. The guest reports `guest: interp offered` when it can install the hooks.
Otherwise it reports `guest: interp not offered: <why>` and the game continues at 30 FPS.
An explicit `--lever 1024` requires the hooks and fails if they are unavailable.

All supported devices default to 60 FPS. The menu can change `app_interp` at run time.
The game logic still advances at 30 Hz. When the checks below permit it, the guest draws the upper view twice.
The intermediate picture uses the camera and model poses halfway between the preceding step and the current step.
The regular picture uses the current values. Only the regular draw updates the bottom screen.

In all three decoded images, the main loop calls the draw at `0x00418B88` with a
`bl` at `0x00416398` (checked on 2026-12-24). The sort call at draw offset
`0x28` targets `0x0041AC64` (USA), `0x0041AC88` (EUR) or `0x0041AC3C` (JPN).
`interp_patch()` follows the branch in each image. The other draw offsets and
checked instructions match.

To locate the top VBlank counter, start at each row's `divider_frame`.
The load 12 bytes before it reads the pointer at `divider_frame + 0x10`.
The game reads the word at that pointer plus 8, adds two and stores the
earliest presentation time at renderer offset `0x8C`. This gives the same
counter address, `0x0054CC3C`, in all three images.

The lever sends the main loop's call to a stub, and four
places inside the draw to four more (`interp_patch()`; the stubs are at `0x010FF200`). They carry
numbers from `0x101` on, like the poll yield's. The work is in `runtime/hle/interp.cpp`:

- **Blend.** The draw queue names the models. Their world matrices (one per bone) and the camera
  (eye, projections, view) are kept from step to step in the loader's own memory. A rotation is
  blended as a quaternion, so a fast turn keeps its size. After the picture in between, the true
  values go back.
- **Once a step.** The draw also sorts the queue and runs seven updates (the HUD's, texture
  animations). These run in the picture in between and are left out of the true one. Run twice,
  the game crashed at a scene change. The bottom screen is drawn with the true picture only.
- **Circular wipe.** The transition at a shop door writes nine pairs of texture coordinates
  into the next vertex buffer once per step (USA Rev 1, call at `0x45F958` to `0x317D1C`).
  The pointer at `0x531274` is shared by the three images. The buffer index at offset
  `0x124` advances during the draw. Restore it after the extra draw so both pictures use
  the updated coordinates. Otherwise one buffer keeps its initial values throughout the wipe.
- **No blend.** At a camera cut, without a camera, or when a VBlank has passed already, the step has
  one picture. A model that was put somewhere else is drawn where it is now.
- **Load.** Three occupied slots, a render thread using at least 90% of a CPU over four steps,
  or a low audio reserve start recovery. Eight consecutive clear steps end recovery.
  The rules for an extra picture during recovery depend on the player.
  - **BananaOS.** [The launcher](../../tools/linux/vulkan/launch.sh) sets a target of 22 unread blocks and `READY_ONLY=1`.
    With a clear CPU check, the guest can draw an extra picture on consecutive steps with at least 16 blocks.
    [One dip to 15](09-performance.md#an-isolated-dip-in-the-audio-reserve) can qualify after two ready steps
    if the queue, CPU and time checks in [`isolated_dip`](../../tools/linux/vulkan/game-steps.h) pass.
  - **Android.** At 60 FPS the RG DS targets 16 blocks. With 11–16 blocks and a clear CPU check,
    the guest can draw an extra picture on even steps during recovery.
    The RG DDS targets eight blocks. The reserve check is inactive, so recovery uses one picture per step.
  - **Diagnostics.** Bit 14 of `--lever` disables extra pictures during recovery.
    Bit 13 disables the reserve check. Neither changes the audio target or the virtual clock.
- **Savestates.** None is made while blended values are in memory. A request waits for the next
  VBlank pair. Format 5 preserves the last real camera and pose so the next draw can blend
  immediately. Formats 3 and 4 start with a camera cut. The new player measures queue and
  sound levels afresh, so it may still skip a picture at a different step.

The 3D scene of a step reaches the screen one present after the bottom screen's picture. With a
second present in each step the true pictures come one VBlank earlier than without the lever, and
the pictures in between take their old place. Over the boss recording (13184 frames, 2026-12-17, on
the host) all 6402 true top pictures are the same to the pixel: 6375 one VBlank earlier, and 27,
after a step with one picture, at the old place. The bottom screen's picture is the same at each
frame, and so are the save files.

The door wipe fix entered the tree after v0.0.6 in `30d811f`. On 2026-12-28 the Plus replayed `20261228-194958-transition60` from frame 5131 at 2×
with adaptive 60 FPS. Separate runs captured adjacent upper panel pictures. At frames
5316–5317 the absolute change in mean RGB (0–255) fell from 78.30 to 0.03. At 5761–5762
it fell from 79.45 to 0.02. Over the complete fades in the host Vulkan replay
(5300–5389 and 5740–5829), the largest changes fell from 80.56 and 81.66 to 6.24
and 6.41. The same input at 30 FPS gave 6.27 and 6.40.

What is drawn from vertices that the game computes itself (particles, some effects), texture
animations and the HUD are not blended: they change every second picture. [Performance](09-performance.md)
has the cost. The guest prints `guest: lever interp`, and `guest: interp …` at the end of a
`--frames` run.

## Differences between the ARM11 and the device CPU

The game was written for an ARM11 MPCore (ARMv6K with VFPv2). The Cortex-A55 runs ARMv6K user
code in AArch32 state with the same results, with one exception.

| Item | ARM11 (3DS) | Cortex-A55 (device) | Effect on the game |
| --- | --- | --- | --- |
| VFPv2 short-vector mode (`FPSCR.LEN`, `FPSCR.STRIDE`) | supported | not supported; the field reads back 0 | none: the game writes `FPSCR` once, with vector length 0 |
| CP15 barriers | native | trapped and emulated by the kernel | rewritten to `DSB`/`DMB` |
| `SWP` | native | trapped and emulated by the kernel (`abi.swp=1`) | none: the game has no `SWP` |
| Thread register (`c13, c0, 3`) | the kernel sets it for the game | owned by the C library | rewritten to a stub |
| `svc` | 3DS kernel call | Linux system call in `r7` | rewritten to a stub |

The spike compared 32 CPU result words between the device and `qemu-arm -cpu arm11mpcore`. The
words covered VFPv2 arithmetic, flush-to-zero and default-NaN mode, conversions and compare flags.
They also covered `SWP`, `LDREX`/`STREX`, the ARMv6 media instructions, long multiply, unaligned
loads, the carry chain and ARM-Thumb interworking. All 32 words were identical in three runs.

The single `FPSCR` write of the game sets flush-to-zero and default-NaN with a vector length of 0.
If a future game version requested short-vector mode, the results would be wrong without any
error. We have no check that would catch that.

The handlers must keep `FPSCR` and `d0`–`d15` unchanged, and `runtime/` is never compiled with
`-ffast-math`. The game's floating-point state is the game's.

## Running on the host

On the development PC, `tools/run-guest.sh` selects `qemu-arm` or `qemu-aarch64` from the guest binary's ELF class.

```
sh tools/run-guest.sh <image.elf> <seconds> <guest-binary> [guest arguments]
```

The script does three things:

- It starts QEMU in a private pid namespace (`unshare -Urpf --mount-proc`). The 32-bit C
  library refuses process ids above 65535, and a desktop Linux gives out larger ones. In the
  namespace, the ids start at 1.
- It ends a guest that runs longer than the time limit. The exit code is then 137, with no named line.
- It prevents core files. A core file of the guest would hold the game memory.

The RG DS Android firmware had a process ID limit of 32768 on 2026-11-25.
The first host and device tests gave matching call logs. The safety net was off on the host.
[Virtual time](../architecture/05-hle-kernel-and-services.md#the-virtual-clock) makes fixed tests repeatable.
Adaptive play also depends on the load on the device.

## Output contract

The tests read these lines, so their wording is fixed.
See the [full output contract](../guest-process.md#3-output-contract) for details.

| Line | Meaning |
| --- | --- |
| `guest: image exec 0x…+0x… end 0x… entry 0x… stack 0x…` | The game image is mapped |
| `guest: patch svc=N tls=N barrier=N cond_svc_like=N stub_bytes=N` | The counts of rewritten instructions |
| `guest: net seccomp=on\|off` | Whether the safety net is active |
| `guest: enter pc=0x… sp=0x…` | The first game instruction is next |
| `svc 0xNN Name r0=… r1=… r2=… r3=… r4=… lr=… site=…` | One kernel call, with the registers that the game set |
| `guest: STOP unimplemented svc 0xNN Name at site 0x…` | A kernel call with no handler |
| `guest: STOP <reason>` | A handler met a request that we did not make |
| `guest: STOP data abort at pc …` | A fault, see [The fault handler](../architecture/04-native-execution.md#the-fault-handler) |
| `guest: END after <n> frames` | `--frames <n>` ended the run |
| `guest: EXIT ExitProcess` | The game ended itself |
| `guest: FAIL <what>: …` | The image or a command-line argument was refused |

The first STOP line of a run names the next work. Implement that request, run again, and read the
next STOP line.

| Exit code | Meaning |
| --- | --- |
| 0 | The game called `ExitProcess` |
| 2 | Load or patch failure, a refused argument, or a frame recording that could not be written |
| 3 | `STOP`: a request with no handler |
| 4 | `END`: `--frames` ended the run |
| 5 | `END`: the app asked the guest to stop |
| 6 | `END`: the app is gone |
| 7 | `END`: the app asked for a savestate load; it starts a new guest |
| 137 | The time limit of `tools/run-guest.sh` killed the guest |
| 139, 135 | `SIGSEGV`, `SIGBUS` after a `data abort` line |

For a bounded host run of the game, pass `--frames <n>`. A normal end then gives exit code 4.
The player can run without this limit. A host timeout gives 137 and no named end line.

## Related investigations

- [Firmware, native execution and process startup](03-rg-ds.md)
- [Image layout and call sites](../rom-layout.md#usa-rev-1-image-analysis)
- [Kernel calls and service traces](../hle-services.md#kernel-and-service-experiments)
