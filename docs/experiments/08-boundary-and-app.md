# App and boundary experiments

[Experiment index](index.md) · [Porting wiki](../architecture/08-boundary-and-app.md)

These notes cover device measurements, host checks, packaging prototypes and
changes to the shared protocol. Timings apply to the build and conditions of
each run. The [open points](../open-points.md) track outstanding checks.

## Android process and panel checks

### Starting the guest process

Two observations on the RG DS determined how we package the Android guests.

1. The installer extracts only the `lib/arm64-v8a/` directory of an APK, and only files named
   `lib*.so`.
2. An unprivileged app may execute a static 32-bit program from its native-library directory.
   We tested this as uid 10117 in the SELinux context `untrusted_app`.

The APK packages the guest as a static program in `lib/arm64-v8a/libguest.so`.
When both guest programs are present, the app tries to execute the 32-bit
program with no arguments. Only `ENOEXEC` selects the translator.
The probe took 2 ms on RG DS and less than 1 ms on RG DDS.
The property `ro.product.cpu.abilist32` was empty on both devices on 2026-12-17.

The 32-bit guest program is linked statically against the NDK's 32-bit C library for API level 34. A
build for API level 26 aborted at start with "TLS segment is underaligned".

The first test of this ran under SELinux permissive. A later test ran the app, the guest's
seccomp safety net and the boundary with SELinux enforcing on this firmware's policy. Both
worked. A future firmware with another policy or an app seccomp filter is a risk. See
[Limits and risks](../architecture/11-limits-and-risks.md).

### The two panels

On the Android RG DS, the initial interpretation of `dumpsys` reversed the
panels. A visual check identified display 0 as the lower panel. On
2026-12-28 the two Vulkan swapchains had build and host simulation coverage.
The [hardware checks](../open-points.md#android) are separate.

### RG DDS comparison

The RG DDS uses the same app interface with a translating `libguest64.so`.
In this Android configuration the `Activity` on display 0 drives the upper
panel and the `Presentation` on display 2 drives the lower panel.
The default 3× targets are 1200×720 and 960×720. The upper view is 5:3.
The panels are portrait in their natural orientation and reported rotation 1.
The Android audio target on this model is eight blocks.

The native and translated guests compute different savestate image hashes after instruction processing.
[Guest comparisons](../../tests/guest64/run.sh) cover the refusal to load
a savestate from the other guest.

## Shared memory

### What a crossing costs

We measured the hand-over in a spike with a 32-bit child and a 64-bit app on the RG DS
(2026-11-26). Each run sent 1000 frames of 256 KiB at 30 frames per second.

| Wait | One way, guest to app (p50 / p95) | Waiting side's CPU |
| --- | --- | --- |
| futex, non-private | 62-65 µs / 73-81 µs | 0.1 % |
| polling with `sched_yield` | about 1 µs | 98.5-99.8 % of a core |
| polling in a tight loop | 0.3-0.6 µs | 99.3-99.8 % of a core |

Polling is faster by about 60 µs. But it holds one of the four cores at almost 100 %, and the
render thread needs that core. The 65 µs come from waking an idle core. The CPU's idle state
`cpu-sleep` declares an exit latency of 220 µs. The futex costs under 1 % of a 33.3 ms
picture.

Reading the data costs more than the wake-up. 256 KiB took 145 µs to read once, about
1.8 GB/s. Copying the largest 7.2 MB record costs about 4 ms on each side, once. The 95th
percentile record costs about 0.2 ms.

A rewritten `svc` on the RG DS entered the 32-bit handler in about 6 ns.
The cross-process wake-up took about 10,000 times as long. The two
measurements used different paths. The ratio illustrates why the guest
handles frequent synchronous requests locally.

### Wake-ups

The frame counters are plain words beside the futex words. An earlier sketch used the frame
counters themselves as futex words. Then a stop request changed no futex word, and a wake sent
between the waiter's check and its `FUTEX_WAIT` was lost. A counter that changes with every
event the other side waits for avoids that race.

The futex must be the non-private form. A test with `FUTEX_WAIT_PRIVATE` showed that no wake-up
ever crossed between the two processes. Every wait ended at its 100 ms timeout.

### The frame queue

On 2026-12-27 the two Android guests ran Kokiri through frame 60
under QEMU with a fast reader. They built all 61 records directly
in the slots, avoiding 16,110,056 bytes of copying for ARM32 and
16,111,496 for ARM64. Each matched its own control's records and
204 audio blocks. With the reader held back, both switched to a
local buffer and preserved frame order. Slot availability under
Android display load remains unmeasured.

Under QEMU we also compared the packaged guest binaries from Android
templates `short27/and11` and `and12` with `and10`. The ARM32 guest gave
byte-identical live records and PCM for Kokiri through 180,
`boss` 2841–3510 and 11201–11640, `024458` 9641–10082,
`020004` 13251–13504 and Hyrule 7651–7829, for 2,166 records and
7,377 blocks in total. The ARM64 guest matched its control for
181 records and 613 blocks in Kokiri. The test read the queue
with file capture disabled.

A record can use 8 MiB minus the 64-byte slot header. The largest record
we measured is 7.2 MB (frame 2 of the game, when
the first heap comparison records all that the game put there). The 95th percentile is 373 KB
and the median 42 KB. A larger frame is refused by name (`kTooBig`).

### Layout versions

See [`boundary.h`](../../runtime/shared/boundary.h) for the corresponding
field offsets. Some retired fields still reserve space in the layout.

| Version | Added |
| --- | --- |
| 1 | the control page and the three-slot frame queue |
| 2 | the input block: buttons and touch |
| 3 | the circle pad and the latch for short presses |
| 4 | the audio ring |
| 5 | system events (HOME, SLEEP) |
| 6 | the player's marks (retired, space reserved) |
| 7 | the publish time of each frame slot |
| 8 | savestate requests and answers |
| 9 | the gyroscope's turn angles |
| 10 | the gravity from the accelerometer |
| 11 | the render thread's CPU time (`app_busy_us`), the player's switch for the pictures in between (`app_interp`) and the guest's word whether it has them (`guest_interp`) |
| 12 | the boots on the d-pad (`app_boots`) and the guest's word whether it has the hook for them (`guest_boots`) |
| 13 | the in-game save queue (`guest_commit`) |

### Nothing waits for the card

In the original file-backed boundary on the Plus, the kernel wrote dirty
pages to the exFAT card approximately every two seconds. A later write could
block in `exfat_page_mkwrite`. See the [SD card measurements](../open-points-history.md#16-sd-card-stalls)
and [Kokiri file reads](09-performance.md#kokiri-reads-between-audio-writes)
for the distinction between shared writes and game reads.

## Input and menus

### Aiming by motion

The game aims in first person with the 3DS gyroscope, which `hid:USER` reports in a ring of its
shared memory. On the RG DS, BananaOS exposes the ICM-42607P at I²C bus 2, address 0x68.
On 2026-12-27 both IIO devices reported a mount matrix of diag(-1, 1, -1) and the gyro
reported 100 Hz. The Linux thread (`app/linux/motion_iio.cpp`) polls the raw axes at that
rate and applies each sensor's scale. In RG DS recording 20261228-004609, pitch inversion
alone made gyro and gravity disagree. One turn measured +18.7 degrees by gyro and
-18.6 degrees from the change in atan2(Y,Z) over 45 samples with gravity delayed by
three samples. Rotate both sensors by 180 degrees about Z after the mount transform,
giving (+X,-Y,-Z) from raw axes with pitch inversion off. With the hinge raised on
the RG DS on 2026-12-28, eight samples averaged Y = +6.20 and Z = +7.47 m/s² in screen
coordinates, confirming positive pitch (39.7 degrees).
The maintainer confirmed bow aiming in play that day. The Linux thread timestamps
samples with a monotonic clock. In a standalone RG DS test on 2026-12-27 it delivered
290 samples in three seconds, none during a one-second pause and 198 in the next
two seconds. Scripted runs skip the thread.
The RG DS Plus has no IMU and supplies zero rotation.

### Keys of the port

On the RG DS the joypad's key layout has L2 and R2 as keys (312, 313) and as trigger axes. The app
takes either, and both at once are one press (checked on 2026-12-18 with `sendevent`).

On the Plus, the menu key was `BTN_MODE` (316) on the joypad on 2026-12-14.
Home was a separate device (`adc-keys-back`, 309).

### The menu

On the Android RG DS, the joypad mapped scancode 68 to `KEYCODE_F10`.
Each press moved the key focus to the other display
(`KEYCODE_F10: switchFocusedScreen` in logcat, 2026-12-14).
Consuming the key in the app did not prevent that switch. The second window
refused focus and the buttons stopped working after every second press.
Letting both windows accept focus and forward events to the Activity fixed it.

Until 2026-12-19, quitting from the Android menu left the frozen game and
the exit message visible. The menu now closes the task on a normal quit.
A run that ends by itself can still display the message.

The port removed **Brightness** on 2026-12-19. In a test app on the RG DS
that day, setting the lower window to 0.7 changed its backlight from 24
to 179 of 255. The upper backlight stayed at 36 with every window setting
and writable system setting we tried. On the RG DDS each window controlled
its own panel.

The port removed **Smoothing** on 2026-12-14. The upscale filter used GPU
time needed for the fight against Ganondorf. The app ignores `smooth=` in
older settings files.

## Savestates

One slot took about 45 MB on the Plus in a Kokiri replay on 2026-12-14.

### The save point

An early RG DS test resumed all 20 parked-thread cases under seccomp.
[Host checks](../../tests/guest/state_hostile.sh) exercise damaged state files.

### Save and load over the boundary

On the Plus, synchronous saves before 2026-12-19 held the game for 4.4–7.3 s
during file synchronization. Android shared storage returned `EINVAL` for
`RENAME_EXCHANGE`. The [save protocol](../architecture/08-boundary-and-app.md#save-and-load-over-the-boundary)
describes the replacement and recovery paths.

Before the background writer, a Quick save in shared storage
held the game for 1.78-1.88 s on the RG DS, against 1.09 s in private storage. On the RG DDS it was
0.38-0.56 s, against 0.23-0.38 s (2026-12-19, `docs/savestate.md`).

Earlier Android measurements gave 0.24 s to load on the RG DS and
0.33–0.57 s from key press to first picture on the RG DDS.

### Reproducing a state comparison

Host comparisons restore the state's save files into a fresh directory.
`tools/state-same.sh <route> <N> <M> [capture|boundary]` compares an
uninterrupted host run to frame M with a run split at frame N. It checks the
filtered logs, per-frame GX fingerprints, guest state at M (allowing new host
file descriptors), save files and audio after the load. `capture` also compares
the frame records and both screens' digests. `boundary` checks both screens
through `pica-live`. `STATE: SAME` applies to that route and configuration.
[Device replays](09-performance.md#short-replays-from-a-savestate) measure timing and recovery.

## Installation

### Installation checks and repairs

The 2026-12-30 [installation checks](../architecture/08-boundary-and-app.md#installation-checks-and-repairs)
used USA Rev 1. We used `replay/` on the BananaOS RG DS Plus and an
isolated APK with internal storage on the Android RG DS.
The initial checks found no errors.

- On the Plus, the launcher showed the missing file name `USA.cci` and
  the folder `roms/3ds`. We put the ROM back. **Search again** found
  damage to `README.txt` and `code.elf` (three bytes each).
- On Android, we changed seven bytes in `romfs.bin` without a change
  in file size. The check found the damage. We stopped the app with
  169,316,352 bytes in staging and started the repair again.

The repaired files had their initial SHA-256 values. After repair and
graphics cache reset, the ROM, settings and test files for saves and
save states kept their SHA-256 values. Each device showed the first
picture and published 121 frames (limit 120) without guest or app
timeouts. The warm start on the Plus had no audio underruns.
After the cache reset on Android with wireless ADB, Vulkan preparation
time was 216.887 s. The log showed 45 audio underruns.

An Android test APK simulated 509 MB of available space. With the stamp
missing, the app rejected the repair before the first write (510 MB necessary).
Without the simulation, the stamp and the two files had their initial
SHA-256 values after repair. With wireless ADB and a warm cache, Vulkan
preparation time was 1.892 s. The app published 121 frames with two
guest timeouts, no app timeouts and 244 audio underruns.

Host tests simulated an interruption during a BananaOS repair and
a readback error. In each test, the launcher recovered the previous files.

### BananaOS shelf scan

On 2026-12-30 the RG DS Plus took 14.51 and 14.72 s from entry into
`/usr/libexec/banana/run-3ds` to the first launcher UI call with `e644d85`.
Starting the same package directly with Bash took 0.23, 0.19 and 0.19 s.
We used an isolated `OKARINA_DIR` with the installed importer and game
selection. An `OKARINA_UI` probe read `/proc/uptime` and returned Back.
These times exclude the shelf transition, panel setup and game start.

Before it starts Bash, BananaOS uses BusyBox sed to look for a game ID.
The scan took 13.511 s for the header alone, including one 246,238-byte
line with the compressed display. Reading the entire package took 0.008 s.
Wrapping the Base64 data at 76 columns reduced the header scan to 0.040 s.
The full scan took 0.960 s. With the same binaries and probe, the three
starts through `run-3ds` took 1.22, 1.26 and 1.23 s.

### Launcher controls and warm starts

On 2026-12-30 we compared the launcher in `08c95a7` with the changes for
[#60](https://github.com/asyncnorthstar/Okarina-RGDS/issues/60) on the RG DS Plus.
Both packages used the same isolated USA Rev 1 installation on exFAT.
After a warm-up for each package, we let the two-second countdown expire
three times. All six runs published 121 frames with a limit of 120.

| Version | Time to first picture (s) | Median (s) | Home peak (KiB) | Player peak (KiB) |
| --- | --- | ---: | ---: | ---: |
| Before | 17.55, 15.06, 17.59 | 17.55 | 13,896 | 71,076 |
| With #60 | 16.22, 14.32, 13.92 | 14.32 | 13,980 | 71,112 |

A monitor started with the shelf script and checked for `first frame shown`
in the new player log at intervals of approximately 55 ms. The times include
the countdown, ROM check and Vulkan preparation. The two memory columns give
the largest observed `VmHWM` in `/proc/<pid>/status` for each process across
the three starts. The launcher and player run in sequence. The ROM check and
Vulkan times varied between runs, so the timings do not establish a speedup.

We tested **SELECT** with simulated gamepad input on the Plus and with
ADB on the Android RG DS. Both launchers kept **Play** selected after
the countdown paused. We compared **Last save** with the modification
times of synthetic slot files. Both devices ignored a newer empty slot
and a newer system file. The Plus displayed the time in the shelf's local
time zone. Both launchers remembered **Automatic start** set to **Off**
after a restart. The Android test package used its own storage and had
no network permission. After moving the synthetic slots out of the save
folder, we selected **Play** manually. Both devices published 121 frames.

On the Plus, we selected a second copy of the USA dump with a long
filename. The language changes kept the second entry selected. On
Android we changed the language by touch. We checked both screens in
all five languages on both devices. Host tests used different game
builds to check that each build on BananaOS shows its own save time.

### Launcher animation

On 2026-12-30 we compared two versions of the [launcher](../../app/linux/launcher.cpp)
on the RG DS Plus. We used `4f9e9f9` for the test before the changes to the
background, the lights and the letters. The two versions showed four menu
items in German and the time of the last save.

| Menu | Time (s) | Before (FPS) | After (FPS) |
| --- | ---: | ---: | ---: |
| Countdown | 2 | 19.50 | 30.00 |
| Pause message | 3 | 19.67 | 30.00 |
| After the message | 17 | 24.65 | 30.00 |

We measured the time after each update to the two 1024×768 framebuffers.
We included the initial picture at each start.
The countdown test stopped after 2 seconds.
The test in pause mode stopped after 20 seconds.
The maximum interval between updates decreased from 52.98 to 35.38 ms.
For `okarina-ui`, `getrusage` gave a maximum of 13,864 KiB before the changes
and 13,760 KiB after the changes (`ru_maxrss`). We did not start the game.

We also compared 600 pictures on the Plus and 2,000 on the host.
We used the same animation times for the two versions.
All pixels were the same.

### First start and restart

On 2026-12-30 we tested the [launcher steps](../architecture/08-boundary-and-app.md#launcher-screens)
with USA Rev 1. We used an isolated installation under `replay/` on the RG DS Plus
and a separate test APK with its own storage on the RG DS. Both used a limit of
120 frames. Each successful run logged the first picture and 121 published frames.
These are Vulkan preparation times from the player log. They exclude the countdown,
the game check and installation.

| Device | First start | Warm start |
| --- | ---: | ---: |
| RG DS Plus, BananaOS | 116.94 s | 4.45 s |
| RG DS, Android 14 | 214.19 s | 2.01 s |

We checked both screens in English and German. The sword screen named the
current phase and showed the corresponding count. The other screen explained
the cache. On the Plus the first import took 16.71 s. The warm start skipped
the package check and installation. The exFAT check still took 8.27 s.
On Android the import took 7.28 s. The warm start used the installed game.

In a second clean installation on the Plus, a simulated **Home** hold
cancelled preparation before the guest started. The player logged the
1.5 s hold and released the displays. On restart the launcher reused the
installation. Vulkan preparation took 114.09 s and the game started.

### BananaOS installation

On the Plus on 2026-12-25 the ELF occupied 5 MiB, the Mesa cache 118 MiB
and `vulkan.bin` 10 MiB. The launcher used a 192 MiB reserve for the ELF,
filesystem overhead and caches in addition to the package size.

On 2026-12-27 an isolated USA installation on the Plus reached the first
frame on initial play and automatic restart. Vulkan preparation took 120.38 s
cold and 2.11 s warm. SELECT, X and B worked. See the [remaining checks](../open-points.md#linux-bananaos).

### BananaOS launcher updates

The [v0.0.6 release](../../README.md#update-on-bananaos) uses manual updates.
Replace the shelf script and confirm **Replace version**. The online updater
entered development after this release (`834fae1`).

On 2026-12-28 a Plus running an isolated development launcher labelled
v0.0.5 downloaded and restarted the published v0.0.6. Scripted controls
covered detection, skip, retry, offline start and an interrupted download.
The test simulated game launch. Physical controls, layout on both panels
and return to play still need a device check.

### Standalone Android launcher

The v0.0.5 to v0.0.6 upgrade installed `Okarina.apk` over the existing app.

On 2026-12-26 the RG DDS imported USA Rev 1 from SD in 18.296 s on `0902ddd`.
The installed RomFS matched the source range. That earlier 2× build reached
the first picture in 171.801 s cold and 1.833 s warm, excluding the countdown.
On 2026-12-27 a separate RG DS package on internal storage recovered from a
permission reset. **Search again** found the dump and X followed by X cancelled
deletion. The dump, saves and states had unchanged hashes. [SD tests on the
RG DS](../open-points.md#android) are still open.

### Three earlier packaging methods

These development paths predate the standalone launcher. The measurements
below describe the December 2026 prototypes.

| Method | Where it runs | Result |
| --- | --- | --- |
| PC builder | Computer | `oot3d-builder build --rom <rom> --out <apk>` checks the dump, adds the executable and RomFS to a template and signs the result |
| Shell APK import | RG DS | Imports the dump into private storage on the device |
| Builder APK | RG DS | Builds and signs a game APK on the device and starts Android's package installer |

The template contains no game data. A generated game APK uses `dev.okarina.game`
and the dump's HOME Menu icon. A developer build uses `dev.okarina.app`.

In a game APK, the RomFS is stored uncompressed and 4-byte aligned in
`assets/game/romfs.bin`. The guest process reads it in place from `base.apk` with `pread`:
`--romfs <sourceDir>/base.apk:<offset>:<size>`. Nothing is stored twice. `code.elf` is
unpacked once into `files/` at the first start.

Measured on the RG DS:

| Step | Time | Source |
| --- | --- | --- |
| import in the shell APK (check, copy while hashing, `code.elf`) | 11.07-11.22 s | measurement log, 2026-12-05 |
| builder APK: build of the 474 MB game APK | 12.5-13.7 s, of which the dump read 7-8 s and the v2 signature 1.1 s | a spike, 2026-12-08 |
| builder APK: first install, with one Install tap | 13.4 s | `docs/builder.md`, 2026-12-09 |

The first install needs the "install unknown apps" switch and one Install tap. A later build by
the same builder installs as an update without a dialog on Android 14 and keeps the game's
private files.

The signature is APK Signature Scheme v2 with RSA-2048 and SHA-256, made with Android's own
APIs. No third-party library is used. The builder makes the player's key at the first build
and keeps it in its private storage. If the key is lost, the builder guides the player through
one reinstall.

### Settings

The standalone `Okarina.apk` offers storage selection and launcher language before
play. Its manifest omits `SettingsScreen`. Before Vulkan setup,
`Launcher.displaySettings` reads the view and counter from `settings.txt` in the
selected volume's private runtime directory.
Without a saved `view`, the RG DS starts at 2× in 4:3 and the RG DDS at 3× in 5:3.
The RG DDS always uses 5:3. The app ignores `settings.properties`.

The builder-generated APK used `assets/settings.properties` for render size
(2×, panel size or 1×), the 4:3 upper view, motion sensitivity and inversion,
and the frame counter. On the RG DDS the screen offered 3× and 1×.
Its top panel already had a 5:3 aspect ratio and 3× matched the panel
dimensions. Sound stayed on.

The settings screen wrote changes to `files/settings-override.properties`.
Intent extras took priority over overrides, then builder values and finally
built-in constants. A change to a builder value at rebuild time replaced
the player's earlier override of the same key.

## Play recordings

`tools/recording.sh pull` reads `files/recordings` from the Android developer
package `dev.okarina.app` through `adb run-as`. `tools/recording.sh replay`
runs the game code on the host with the recorded input and initial save.
It reports the matching log lines and fingerprints.

```
REPLAY: SAME <k> lines and <j> GX fingerprints through frame <n>
```

The virtual clock and frame-indexed input let us compare guest behaviour.
For an interrupted recording with no end marker the tool compares through
the last GX fingerprint. A match says nothing about display pacing or the
time a save took on the card. Use [short device replays](09-performance.md#short-replays-from-a-savestate)
for those measurements. Older recordings may still contain diagnostic
comments in the form `# mark <k> at frame <n>`.

The [recording tool](../../tools/recording.sh) handles the Android development
build. See [the recording format](../architecture/08-boundary-and-app.md#play-recordings)
for the input and state needed to reproduce a run.
