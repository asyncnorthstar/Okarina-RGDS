# Compatibility checks and unresolved observations

[Experiment index](index.md) · [Technical reference](../architecture/11-limits-and-risks.md)

These observations describe the builds available through 2026-12-28.
Use [open points](../open-points.md) to check which follow-up work remains.
A scene sweep, an ending replay and a playthrough exercise different paths.

## What the port does not support yet

### Game images, controls and saved state

- The importer accepts decrypted `.cci` and `.3ds` card images of USA Rev 1, EUR and JPN.
  Encrypted images, `.cia` packages and `.cxi` files are outside the [import format](../architecture/02-3ds-hardware.md#the-rom-container).
- The three images have the same Vulkan pipeline catalogue. The Plus comparison with Vulkan-only presentation used USA Rev 1.
  [EUR and JPN](../open-points.md#european-and-japanese-versions) still need first-start, restart and gameplay checks.
  The D-pad boots hook has verified addresses only for USA Rev 1.
- The RG DS Plus has no motion sensor. The [sensor correction](08-boundary-and-app.md#aiming-by-motion)
  was verified on the RG DS with BananaOS.
- A [savestate](../savestate.md) needs a matching image identity. A state from the native guest cannot load in the translated guest.
  Formats 3 and 4 lack the previous pose. Format 5 preserves it when one is available.

### Renderer gaps

| Area | Current behaviour and limit |
| --- | --- |
| [Fragment lighting](../architecture/06-graphics.md#fragment-lighting) | The renderer supports directional lighting, normal maps, the D0 table and highlight clamping. Other lookup tables, spot lights, distance attenuation, Fresnel and shadows can still stop a draw. |
| Zero light vector | [The lighting code](../../runtime/pica/lighting.cpp) uses a zero direction, with no diffuse contribution. This is an assumption. Check scene 107, setup 7 against a reference. |
| [Combiner](../../runtime/pica/combiner.cpp) | Stage 0 still rejects previous-buffer source 13. With lighting off, sources 1 and 2 give zero, including alpha. A disabled texture unit also gives zero. |
| [Door transitions](04-native-execution.md#picture-in-between-lever) | Restoring the vertex buffer index after the extra draw removed the alternating brightness at two shop entrances. Other transitions still need a check. |
| [Ending](../open-points.md#deferred) | The ending replay completes. The sepia readback and inverted RGB shader near frame 100678 remain deferred. |
| Movie playback | The game's own player ran a Sheikah stone vision. This covers one path through the video service. |

[Player mode](../architecture/06-graphics.md#effects-the-renderer-does-not-have) can omit a valid draw with unsupported state.
An injected error on 2026-12-14 confirmed the warning and continued play on the [Plus and Android RG DS](../open-points-history.md#3-renderer-errors).
That test checked error handling. It cannot confirm that a picture with an omitted draw is correct.
Malformed commands, Vulkan failures and guest stops still end the run.

### The game's own faults

The scene sweep forces the game to load an entrance directly. Some entrances then fault inside
the game code:

- In the sweep of all 1581 entrances, 42 runs ended with `guest: STOP data abort`. We traced
  these to the game's own reads of table entries that it never pairs with those setups in play.
- In the sweep of cutscene setups, data aborts remain at `pc 0x00478340`, `0x003513F4`,
  `0x0024AF54` and `0x0011800C`. One more abort at `pc 0x00256C4C` comes from a spawn command.
  Each is either a gap of the port or a read that the forced pair causes. This is not settled.
- Random runs out of the grottos (scenes 60 and 62) ended in a data abort at `pc 0x003EF278`: the
  forced entrance left the place their exit leads back to empty, which the hole a player falls
  through fills. Settled on 2026-12-16 ([scene exits](../open-points-history.md#15-scene-exits)). The sweep fills it now.
- One cutscene setup runs into the time limit: the guest loops on `SleepThread` and
  `SendSyncRequest`.

A fault that occurs on a normal route needs its own replay. A forced entrance can lack state that normal play supplies.

### Not played through

The maintainer reached the sword, the Deku Tree, Hyrule Field, the market and the Temple of Time from a new game.
Other runs reached Goron City and the Lost Woods. The Ganondorf fight started from a late save.
The [boss room tests](../open-points-history.md#13-boss-rooms) cover some entrances without the fights.
These tests leave the sequence of first visits, inventory changes, songs, saves and reloads across a full game unverified.

### Smaller gaps in the guest

- The scheduler has room for 16 guest threads, including the main thread.
- The USA Rev 1 scan found sites for `UnmapMemoryBlock` and `Break`.
  [Neither has a handler](05-hle-kernel-and-services.md#the-kernel-calls-of-the-game). The guest stops if it reaches one.
- The [64-bit translator](04-native-execution.md#the-64-bit-guest-translated-code) needs FlagM.
  It stops when execution reaches an unsupported instruction.
- The [mixer](../architecture/07-audio.md#what-stops) handles effects that the game computes through the auxiliary buses.
  It rejects nonzero DSP effect blocks and ignores the undocumented front bypass bit. The port outputs stereo.

## Firmware dependence

The following measurements apply to the RG DS Android firmware. Repeat them after a firmware change.

| Condition | Measured on |
| --- | --- |
| the kernel runs 32-bit programs (`CONFIG_COMPAT=y`, kernel 6.1.141) | 2026-11-25 |
| the kernel emulates `SWP`, CP15 barriers and `SETEND` for 32-bit code | 2026-11-25 |
| an unprivileged app may execute a 32-bit program from its library directory | 2026-11-25 |
| app processes carry no seccomp filter that kills a 32-bit child | 2026-11-25 |
| the guest, its seccomp safety net and the boundary work with SELinux enforcing on this firmware's policy | 2026-12-09 |
| the process id limit is 32768 (the 32-bit C library needs at most 65535) | 2026-11-25 |

A firmware update could change any of these. Stock Android installs a seccomp filter for apps;
this firmware does not. The SELinux test set the mode at run time; it did not test enforcing
from boot.

After a firmware change, compare the CPU test with `qemu-arm -cpu arm11mpcore`.
Then test the installed app's ability to start the guest and exchange records.

The [guest selector](../../app/jni/guest_pick.h) tries the 64-bit guest only when it is available and the kernel reports `ENOEXEC`.
It cannot fix a permission or policy failure. BananaOS ships only the native guest.
An early BananaOS test on the RG DS passed 433 of 433 guest programs and reached the main loop.
The current package still needs a [full RG DS check](../open-points.md#linux-bananaos).

## The risk register

| Risk | What we measured | What still needs a check |
| --- | --- | --- |
| [Frame pacing](12-vulkan.md#presentation-checks) | On 2026-12-28 the first 6,000 warm Kokiri frames on the Plus at 2× matched the control at 59.047 upper and 29.829 lower FPS. The longest upper gap grew from 116.673 to 133.345 ms at startup. | Measure gaps and sound over longer routes and other scales. Six of nine full replays on the earlier `649e12e` missed 58.8 upper FPS. |
| [File selection](../open-points.md#linux-bananaos) | A separate 700-frame run with `--shot 500` had 4.33 s of inserted silence and 13 pipeline calls. A repeat gave identical images, no pipeline calls and no lost audio. | Repeat the same start sequence with and without capture. The cause remains unknown. |
| [Audio during scene changes](09-performance.md#the-second-actor-archive) | Reading the second actor archive before play reduced silence at 3003 from 186.52 ms to zero in two cold comparisons. The OS can evict those pages. | Check longer routes under memory pressure. The [dip near 3418](09-performance.md#an-isolated-dip-in-the-audio-reserve) remains unexplained. |
| [Quick saves](07-audio.md#resuming-after-save-state) | Eight earlier Quick saves lost sound during the copy. The app now pauses audio for Quick saves and numbered slots. | Repeat the shortcut on the Plus. Measure the first picture and sound after the copy separately from the disk write. |
| [Heat and memory](../open-points-history.md#11-heat-and-battery) | At 2× and 30 FPS, Plus build `444233a` ran about 27 minutes per power source without sampled throttling. Available memory stayed above 402 MiB on the charger and 386 MiB on battery. | Check several hours of continuous play at 60 FPS. Include GPU allocations and available memory. Process RSS alone missed an earlier memory failure. |
| [Android displays](../open-points.md#android) | The current Vulkan swapchains have build and host simulation coverage. Earlier device runs used another presentation path. | Check both panels on the RG DS and RG DDS, including orientation, menu overlays, pause, resume and display timing. |

## Lessons from beliefs that turned out false

Some limits were found only after we believed the opposite. They show where the next surprise
may come from:

- **A wait nobody signals.** We believed that HID writes nothing without input. The ocarina then
  waited forever for the accelerometer's event while the music played on. Since then HID updates
  the accelerometer and signals its event every frame once enabled.
- **A torn save.** We believed that save files written through to the host need no commit. A
  kill between two of the game's writes left a torn save. On restart the guest can restore the last complete commit.
  A kill during the background write can still lose the newest change.
- **A skipped VBlank.** We believed that the clock may skip a VBlank while all threads sleep. The
  guest then ran 59.44-59.75 VBlanks in one second, and each skipped VBlank was a late picture.
  While VBlank delivery is active, the scheduler now stops at each grid point during a long sleep.
- **The emulator's own setting.** An observation of the oracle once showed a GSP answer that
  depends on other processes. Azahar runs the game alone, so the answer was its own choice, not
  the hardware's. We dropped the fix before it merged.

## Sources

- [Open points](../open-points.md), [device history](../open-points-history.md) and [Linux Vulkan comparisons](../../tools/linux/vulkan/README.md)
- [Title table](../../runtime/guest/title.cpp), [guest limits](../../runtime/guest/guest.h) and [scheduler](../../runtime/hle/threads.cpp)
- [Lighting](../../runtime/pica/lighting.cpp), [combiner](../../runtime/pica/combiner.cpp) and [player mode](../../runtime/pica/replay/replay.h)
- [RG DS firmware tests](03-rg-ds.md) and [savestate format](../savestate.md)
