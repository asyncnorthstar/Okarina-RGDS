# Compatibility checks and unresolved observations

[Experiment index](index.md) · [Technical reference](../architecture/03-rg-ds.md#compatibility-and-implementation-limits)

These observations describe the builds available through 2026-12-30.
Use [open points](../open-points.md) to check which follow-up work remains.
A scene sweep, an ending replay and a playthrough exercise different paths.

## What the port does not support yet

### Game images, controls and saved state

- The importer accepts decrypted `.cci` and `.3ds` card images of USA Rev 1, EUR and JPN.
  Encrypted images, `.cia` packages and `.cxi` files are outside the [import format](../architecture/02-3ds-hardware.md#the-rom-container).
- The three images have the same Vulkan pipeline catalogue. The Plus comparison with Vulkan-only presentation used USA Rev 1.
  [EUR and JPN](../open-points.md#european-and-japanese-versions) still need first-start, restart and gameplay checks.
  The D-pad boots hook has verified addresses only for USA Rev 1.
- The RG DS Plus has no motion sensor. The [sensor correction](03-rg-ds.md#aiming-by-motion)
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

### Dungeon checks on 2026-12-30

The maintainer reported no STOP in the Deku Tree, Dodongo's Cavern,
Jabu-Jabu's Belly or the Forest Temple. The following checks covered the
remaining areas in USA Rev 1 with the 32-bit guest from the working tree
at `2207879`, including the save fixes.

The host ran 57 short checks from copies of the 100% save at frame 1700.
The [scene sweep](../../tools/scene-sweep.py) supplied the entrance groups
and the [room tool](../../tools/room-state.py) supplied the scene flag reset.
Each run requested a daytime transition, then moved forward and used A, B
and L+B. The guest reached frame 2000 without a STOP in all 57 runs.
At 1999 the entrance and scene matched the request in every run. The
end states contained 36 distinct pairs of scene and room numbers.

| Area | Scene numbers | Runs | Distinct rooms at the end |
| --- | --- | ---: | ---: |
| Fire, Water, Spirit and Shadow Temples | 4–7 | 12 | 10 |
| Bottom of the Well, Ice Cavern, Gerudo Training Ground and Thieves' Hideout | 8, 9, 11, 12 | 17 | 9 |
| Ganon's Tower, castle and escape | 10, 13–15 | 14 | 10 |
| Boss rooms and finale | 21–26 | 14 | 7 |

These runs included all 54 entrance groups in those scenes referenced by
the scene exit lists, plus entrances 1516 and 1087. Entrance 130 ran at
both ages. Shadow Temple entrance 1258 has no reference in these lists.
This check cannot establish whether a script ever sends the player there.

Host Vulkan replay also processed frames 1700–2000 without a STOP for
19 of the 57 runs. These covered one entrance per scene in the table
and both ages at entrance 130. The other 38 runs checked the guest only.

On the RG DS Plus and host, six guest replays ended without a STOP.
All 28 GX checkpoints matched between the two runs of each input.
These compare command lists from the same state, without the device renderer.

- Morpha, Twinrova, Volvagia and Bongo Bongo used frames 1700–5000.
  The input scripts combined the recorded pad, circle pad and touch
  changes from the Plus logs of 2026-12-15 at 17:54:36, 18:03:23,
  18:11:30 and 18:17:29 respectively. The original guest and renderer
  states matched each recording's checksum. The replay copies used the
  new input scripts and `--lever 8`.
- The existing short replays used `--lever 1032` for Volvagia in Boss Rush
  (`temple`, frames 63960–64800) and Ganondorf (`preflash`, 9641–10800).

The [material sweep](../../tools/material-sweep.py) checked 187 room files
from the regular game and 152 Master Quest variants, plus scene archives.
Of 4,329 material entries, 4,323 passed both settings and six passed with
the test's ambient light. The static check cannot predict the light
registers that the game sets when it draws these six materials.

#### Room lighting on the RG DS Plus

The host prepared short replays for both dungeon layouts. A private RomFS
copy changed only the starting room, position and heading of the first
spawn in each scene. The Master Quest states used the MQ flag and the
matching dungeon table from the game image. The test checked the scene,
room and loaded model before taking each replay state. The device used
the original game image and isolated save directories.

The Plus ran the 32-bit guest and then replayed its captures on the
Mali-G52 with a diagnostic build of the strict headless Vulkan renderer.
It used the player's glslang library to compile shaders on the device.
Player mode was off, so an unsupported draw would stop the replay.
The trace matched each lit draw to the room mesh by its index buffer
address in VRAM, index count, index data prefix and material registers.
The full index sequence occurred at one VRAM address per state.

The first six replays covered frames 1860–1960. The Spirit Temple runs
continued into the boss scene, leaving only one regular and two Master
Quest draws of the target mesh before the transition. Two more replays
covered frames 1800–1860 in that room. Counts below include frame 1860
only once per layout. Material indices start at zero in mesh 0.0.

| Temple | Room | Material | Indices | Regular draws | Master Quest draws |
| --- | ---: | ---: | ---: | ---: | ---: |
| Fire | 21 | 5 | 48 | 50 | 51 |
| Water | 20 | 0 | 12 | 51 | 51 |
| Spirit | 28 | 13 | 432 | 31 | 32 |

All eight guest and renderer runs ended without a STOP. All 28 distinct
GX checkpoints matched the host. In all 266 matching draws the game
enabled two directional lights with nonzero ambient and zero diffuse
colour. The [lighting check](../../runtime/pica/lighting.cpp) accepted
the registers. These short visits do not establish which lights other
items, enemies or puzzle states can activate, or whether the image
matches the original hardware.

#### Enemy, item and puzzle effects on the RG DS Plus

Follow-up replays used the same three rooms. The diagnostic renderer
logged lit draws after issuing the Vulkan draw command. Screens sampled
every ten frames and actor lists from matching host runs distinguished
the effects from room entry, dialogue and camera sequences.

| Room and layout | Replay frames | Observation |
| --- | --- | --- |
| Fire 21, regular | 2380–2520 and 2516–2616 | Casting Din's Fire consumed magic. The expanding flame effect left the room material's ambient colour unchanged. |
| Fire 21, regular | 2058–2128 and 1942–2032 | Two enemies moved towards Link. The runs showed the charged spin attack and contact with the fire column. |
| Fire 21, regular | 2085–2193 | A bomb exploded next to the fire column. Both lights turned white at frame 2145. The trace contained 22 ambient colour pairs. |
| Fire 21, Master Quest | 2068–2160 | As Link approached the moving fire column, the room material used 17 ambient colour pairs. |
| Water 20, Master Quest | 2185–2263 | Link targeted a nearby enemy and struck with the sword. |
| Water 20, regular | 2346–2428 | The water rose to the upper level. Its height in the matching host states went from about 658 to 765. |
| Spirit 28, both layouts | 1800–1860 | Link held a bomb during the fade to the boss scene. The scene changed before the explosion. |

The host control replay started from the same pre-bomb state and left
the controls idle. The same 55 room draws in frames 2085–2193 kept one
ambient colour pair. In the water test, a copy of the active scene's
switch word selected the upper level. The game moved the water. This
does not test playing the song or activating the switch normally.

All ten guest and strict Vulkan replays ended without a STOP. All 91
distinct GX checkpoints matched the host. After counting the overlap
in the two spell captures once, 442 draws matched the three room
materials. All used two directional lights with zero diffuse colour.
The tests cover the encounters shown above. They do not isolate an
enemy's contribution to lighting or cover every combination of
effects. Room 28 had no enemy or puzzle actor in the tested states.

#### Overlapping effects on the RG DS Plus

The host checked that both effects were active in the same guest frame.
The tests used copies of the room states above, with item assignments
and timed button presses. The Plus replayed the inputs and processed the
resulting captures with the strict Vulkan renderer. The frame ranges
include the lead-in and recovery. Each row gives a sample inside the
overlap.

| Room and layout | Replay frames | Evidence from the matching host state |
| --- | --- | --- |
| Fire 21, regular | 2085–2183 | Both bombs were exploding at 2160 beside the fire column. |
| Fire 21, regular | 2110–2176 | The bomb and charged spin attack were active together at 2154. |
| Fire 21, regular | 2123–2175 | The fire arrow effect and bomb explosion overlapped at 2152. |
| Fire 21, regular | 2172–2240 | The bomb exploded during Din's Fire at 2200. A block obscured the camera for part of the cast. |
| Water 20, regular | 2346–2416 | Separate fire, ice and light arrow runs had an active arrow effect at 2404. The water was at 755 and rising towards 765. |
| Water 20, Master Quest | 2404–2469 | Two enemies, the charged spin attack and a bomb explosion were active at 2448. |

All eight replays ended without a guest or renderer STOP. The Plus
matched the host at all 56 GX checkpoints. For all 285 draws of the
target room materials, the logged lighting registers matched the host.
Both lights had zero diffuse colour throughout these draws.

The two ambient colours differed from the single-bomb control in 7 of
50 matching room draws for the chain reaction and 9 of 33 for the spin
attack in Fire Temple. Adding a bomb to Din's Fire changed the ambient
colours in 10 of 34 draws. In Water Temple, each arrow run kept the same
ambient colours as the rising water alone across 36 room draws. The
room material is only one part of the image. The arrow effects were
visible in the rendered frames.

In Spirit Temple room 28, trying to use the Lens of Truth while holding
a bomb produced the same seven GX checkpoints per layout as holding the
bomb alone. These host probes do not establish an overlap and are
excluded from the device counts.

#### Dungeon puzzle activation on the RG DS Plus

The host staged Link near each puzzle using the room-entry method above.
The test states used adult Link, the required equipment and a fresh
scene record, except for the torch puzzle, which used a return visit.
The replays started before the first input. No replay set a puzzle flag.
The host also ran each state with idle controls. In each pair, only the
active run set the switch bit associated with the target actor.

| Dungeon and room | Input | Switch bit | Replay frames |
| --- | --- | --- | --- |
| Fire Temple 17 | Strike the rusty switch with the Megaton Hammer | 9 | 1900–1975 and 1900–2155 |
| Fire Temple 8, Master Quest | Step on the switch | 56 | 1900–1975 |
| Water Temple 3 | Step on the switch to raise the local water level | 26 | 2140–2215 |
| Water Temple 15 | Step on the switch | 62 | 1900–1975 |
| Water Temple 17 | Cast Din's Fire between the two torches | 56 | 1990–2426 |
| Spirit Temple 3 | Strike the crystal with the sword | 3 | 1900–1975 |
| Shadow Temple 10 | Step on the switch | 4 | 1900–1975 |
| Gerudo Training Ground 3 | Step on the switch | 15 | 1900–1975 |
| Inside Ganon's Castle 12 | Step on the switch | 5 | 1900–1975 |

The host states show why the replay length matters. In Fire Temple 17
the switch was active at frame 1974, but both gates were still in place.
At 2154 the gates had moved in opposite directions by 101 units each.
Both stayed in place in the idle run. In Water Temple 17 both torch
actors and their shared switch changed between frames 2330 and 2340.
The switch was still off at 2425 in the control. In Water Temple 3
the local water rose from 125 to 142.3 by frame 2214 and stayed at
125 in the control. The main water level fell to 35 in both runs.

All ten guest and strict Vulkan replays on the Plus ended without a
STOP. All 126 distinct GX checkpoints matched the host, counting the
eight repeated checkpoints in the hammer runs once. The Plus showed
the gate opening in the longer run. These nine activations cover the
inputs in the table. They do not test the routes to the puzzles, song
triggers or eye switches.

#### Eye switches, blocks, reflections and ocarina puzzles

The host staged adult Link near each target and ran an idle control
from the same state. The first five tests below changed only the input
record in the starting state. The last test isolated the response to a
successful recognition event. Switch bits and positions come from the
matching host states. Room numbers refer to the US Rev 1 image.

| Room | Replay frames | Check |
| --- | --- | --- |
| Spirit Temple 6 | 1900–2696 | Link pushed the block from X 340 to 540. It dropped from Y 413 to 213 and set bit 9. The idle block stayed in place. |
| Spirit Temple 1, Master Quest | 1900–2036 | An aimed arrow set bit 56. A level shot used an arrow but missed the eye. |
| Spirit Temple 18 | 1900–2062 | Link raised the Mirror Shield and aimed the reflected beam at the sun. Bit 22 stayed clear when Link raised the shield without aiming. |
| Water Temple 0 | 2186–2326 | A touch opened the ocarina at the upper water symbol. The puzzle began listening and the water switch stayed unchanged. |
| Spirit Temple 13, Master Quest | 2186–3197 | Recorded input activated the music trigger. Bit 57 was clear at 3046 and set at 3106. Opening the ocarina alone did not set it. |
| Water Temple 0 | 2325–2481 | With the recognition event supplied, the game selected bit 30 in place of bit 28. The water rose from 11.7 to 261.7. It stayed at 11.7 in the waiting control. |

The Spirit Temple test reused 18 consecutive input events from the Plus
recording of 2026-12-23 at 17:28:24, starting at offset 5124. The test
shifted the start frame and kept the controls and intervals unchanged.
For the separate Water Temple response test, a copy of the waiting state
changed only the recognition result at play offset `0x2b7e` from 1 to 3.
This exercises the water controller after recognition. It does not
verify the song input for that symbol.

Both handhelds ran the 32-bit guest in isolated directories. The Plus
used the strict headless renderer with PanVK. On the Android RG DS,
the same renderer used the system Vulkan driver and the app's shaderc
library. Each renderer read the captures from its own guest. The
comparison checks the guest command lists and completion of each
Vulkan frame. It does not compare the two drivers' pixel output or
measure frame rate.

All six guest and strict Vulkan replays finished without a STOP on
both handhelds. Each rendered 2,407 frame records and matched the
host at all 242 GX checkpoints. During other play sessions on the
Plus, the last renderer run paused repeatedly and later ran in short
intervals under `SCHED_IDLE` with memory, CPU and temperature checks.

### Smaller gaps in the guest

- The scheduler has room for 16 guest threads, including the main thread.
- The USA Rev 1 scan found sites for `UnmapMemoryBlock` and `Break`.
  [Neither has a handler](../architecture/05-hle-kernel-and-services.md#the-kernel-calls-of-the-game). The guest stops if it reaches one.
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
