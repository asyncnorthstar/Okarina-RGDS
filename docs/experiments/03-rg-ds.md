# Handhelds, app and shared memory

[Experiment index](index.md) · [Device interfaces](../architecture/03-rg-ds.md) · [App architecture](../architecture/08-boundary-and-app.md)

| Task | Measurements and checks |
| --- | --- |
| Identify a handheld | [RG DS on Android](#identity), [RG DDS](#the-rg-dds) or [BananaOS](#the-rg-ds-and-rg-ds-plus-on-bananaos) |
| Check Android hardware | [ADB commands](#checks-with-adb), [panel IDs](#the-two-panels), [clocks](#clocks) and [temperature](#temperature-and-power) |
| Check CPU support | [32-bit programs](#the-kernel-still-runs-32-bit-programs), [guest startup](#starting-the-guest-process) and [process isolation](#security-selinux-and-seccomp) |
| Trace the guest and app | [Process launch](#process-launch-and-ipc), [shared memory](#shared-memory) and [frame queue](#the-frame-queue) |
| Repeat an app test | [Controls](#input-and-menus), [savestates](#savestates), [installation and updates](#installation) or [recordings](#play-recordings) |

The measurements apply to the firmware, player build and conditions of each run.
The [open points](../open-points.md) track outstanding checks.

## Identity

The following readings are from the RG DS on Android.

| Property | Value |
| --- | --- |
| `ro.product.model` | `RG DS` |
| `ro.product.device` | `rk3568_u` |
| `ro.board.platform` | `rk356x` |
| `ro.hardware` | `rk30board` |
| Android | 14, SDK 34 |
| `ro.product.cpu.abi` | `arm64-v8a` |
| Kernel | 6.1.141 |
| Build type | `userdebug` |
| Fingerprint (2026-12-09) | `Anbernic/rk3568_u/rk3568_u:14/UQ1A.240205.004.B1/eng.builde.20260518.174052:userdebug/release-keys` |
| Storage | 32 GB internal, and a TF card slot |

### Checks with ADB

Run these commands on the host with the Android RG DS connected.
Use `adb shell getprop` with a property name from the table to check one value.

```sh
export PATH="$PATH:$HOME/Tools/android-sdk/platform-tools"
adb devices -l
adb shell getprop ro.product.model
adb shell dumpsys display | grep -E 'DisplayDeviceInfo|mDisplayId'
adb shell dumpsys input
adb shell dumpsys sensorservice
adb shell dumpsys thermalservice
adb shell 'cat /sys/class/thermal/thermal_zone*/temp'
```

For frame timing, use `adb shell dumpsys SurfaceFlinger --latency <surface>`
and `adb shell dumpsys gfxinfo <package>`. To record ten seconds of scheduler
activity, clock changes and idle time, run these commands from the repository root.

```sh
mkdir -p build
adb shell perfetto -o /data/misc/perfetto-traces/t.pftrace -t 10s sched freq idle
adb pull /data/misc/perfetto-traces/t.pftrace build/
```

## Compute

| Part | Value |
| --- | --- |
| System chip | Rockchip RK3568 |
| CPU | 4x Cortex-A55, up to 2.0 GHz (`nproc` = 4) |
| GPU | ARM Mali-G52 2EE |
| Graphics API | Vulkan 1.1 |
| RAM | 3 027 716 kB total (about 2.9 GiB), about 1.9 GiB free when idle |
| Java heap limit | `dalvik.vm.heapsize = 512m` |

The original RG DS acceptance check required a combined resident size below 900 MiB.
The [RG DS Plus criteria](09-performance.md#the-ship-gate-on-the-rg-ds-plus) use a different memory budget.

### Clocks

The CPU has one frequency policy for all four cores, and the GPU has its own.

| Unit | Frequency steps | Governor | Measured |
| --- | --- | --- | --- |
| CPU (policy 0, cores 0–3) | 408, 600, 816, 1104, 1416, 1608, 1800, 1992 MHz | `performance` | 1992 MHz at rest and under the game |
| GPU (devfreq `fde60000.gpu`) | 200, 300, 400, 600, 700, 800 MHz | `performance` | 800 MHz |

On 2026-12-08 the CPU stayed at 1992 MHz and the GPU at 800 MHz in samples about 1.2 s apart.
An Android performance hint for the render thread on 2026-12-09 changed neither clock.

## The two panels

The device has two real Android displays, not one tall display. Both are 640x480 at
60.000004 Hz.

| Android display | Name | Type | Density | Touch controller | Physical panel |
| --- | --- | --- | --- | --- | --- |
| 0 | "Built-in Screen", `local:0` | INTERNAL | 160 | `gt9xx-0` | lower panel |
| 2 | "HDMI Screen", `local:1` | EXTERNAL, `FLAG_PRESENTATION` | 213 | `gt9xx-1` | upper panel |

The lower panel receives the Android activity. The upper panel receives the presentation.
See [panel selection](../architecture/08-boundary-and-app.md#the-two-panels) for the application interfaces.

### Display numbers are not the same everywhere

Three tools use three numbering schemes. This cost time more than once.

| Tool | Upper panel | Lower panel |
| --- | --- | --- |
| Android (`DisplayManager`, `dumpsys display`, `input -d`) | display 2 | display 0 |
| SurfaceFlinger (`screencap -d`) | 1 | 0 |
| `dumpsys input` touch viewport | `local:1`, port 1 | `local:0`, port 0 |

`wm size` and `wm density` report only the default panel (640×480, density 160) without a display ID.
`screencap -d 2` fails with an empty file. To capture the upper panel, use `screencap -d 1`.

### Which panel is which: settled by a look

The display table does not say which physical panel is which. We first read the order from
`dumpsys` output and took display 0 for the upper panel. The first device build therefore put the
3DS top screen on display 0.

On 2026-11-26 the maintainer looked at the device. Display 0 is the lower panel and display 2 the upper
one. We swapped the screens, and the maintainer confirmed the order. On 2026-11-27 the maintainer
confirmed that a touch on the lower panel reached the game through the activity on display 0.

We keep a rule from this. What a person sees, such as which panel or which way up, is settled by a
look against a reference. A log does not settle it.

### Touch on display 2

On 2026-11-26 an unprivileged app on display 2 received injected touches in its own 640x480 coordinates, with
no offset: the presentation has no status bar or navigation bar.

On display 0 the app window does not have the full height. `Display.getHeight` gives 432 because
the navigation bar takes space, and the status bar takes 72 pixels at the top.

**Trap.** When the device dozes, both displays are off. The app still logs a shown presentation and
completed swaps, but every screenshot is black. Wake the device first
(`input keyevent KEYCODE_WAKEUP`, `wm dismiss-keyguard`). A black screenshot alone does not prove a
rendering fault.

## The Android system: 64-bit only

The Android user space of the device is 64-bit only:

| Property | Value |
| --- | --- |
| `ro.product.cpu.abilist` | `arm64-v8a` |
| `ro.product.cpu.abilist32` | empty |
| Zygote | `zygote64` only |
| `/system/lib` | absent: there are no 32-bit system libraries |

So no 32-bit Android app can run, and no 32-bit program can load an Android library. That
includes the GPU driver.

### The kernel still runs 32-bit programs

The kernel is built with `CONFIG_COMPAT=y` and `CONFIG_ARMV8_DEPRECATED=y`. With `CONFIG_COMPAT`, it
starts 32-bit ARM programs and runs them in AArch32 mode. Such a program must be static: it cannot
use a dynamic loader or libraries from the system, because there are none.

The guest process is such a program. It is a static 32-bit ARM program, built with the NDK for
API level 34. A build for API level 26 aborts at start with "TLS segment is underaligned".

### Deprecated-instruction emulation

ARMv8 removed or changed some ARMv6 and ARMv7 instructions. With `CONFIG_ARMV8_DEPRECATED`, the
kernel can emulate them. The device has three switches on:

| Switch | Instruction | State |
| --- | --- | --- |
| `abi.swp` | `SWP`, `SWPB` | 1 (emulated) |
| `abi.cp15_barrier` | CP15 barrier instructions | 1 (emulated) |
| `abi.setend` | `SETEND` | 1 (emulated) |

The game uses CP15 barriers at 61 sites. They work through this emulation, but each one costs a
kernel trap, measured at about 359 ns. So the loader replaces them with the native `DSB` and `DMB`
instructions. The game has no `SWP`.

### What the CPU gives a 32-bit program

A spike on 2026-11-25 ran one hand-written ARMv6K program on the device and under
`qemu-arm -cpu arm11mpcore` on the host. It compared 32 result words:

| Question | Result |
| --- | --- |
| Same results as the ARM11 reference? | Yes, on every word: VFPv2 single and double arithmetic, flush-to-zero and default-NaN, conversions, compare flags, `SWP`, `LDREX`/`STREX`, the ARMv6 media instructions, long multiply, unaligned loads, the carry chain, ARM and Thumb interworking. |
| Do all 3DS regions map at their own addresses? | Yes: the program at `0x00100000`, heap, stack, linear heap, VRAM, the shared pages and the thread-local page. |
| Does the thread-register read work? | Yes. `mrc p15, 0, rX, c13, c0, 3` returns the value that `set_tls` stored. |
| VFPv2 short-vector mode (`FPSCR.LEN`)? | No. ARMv8 dropped it, and the field reads back zero. The game does not use it. |

The three device runs were identical except for the timings. This result is the base of the whole
design. [Native execution](../architecture/04-native-execution.md) uses it.

### The `svc` hazard

On this kernel, a 32-bit `svc N` ignores `N`. It runs the Linux system call whose number is in
`r7`. It does not fault. It does something arbitrary.

So a 3DS kernel call must never reach the Linux kernel. The spike measured two ways to catch one:

| Way | Cost per call | Use in the port |
| --- | --- | --- |
| Rewrite the `svc` word into a branch to a stub | about 6 ns | The normal path, for all 326 sites |
| A seccomp filter turns each `svc` from the game's address range into `SIGSYS`; a handler answers it | about 6 µs | The safety net, for a site that the loader missed |
| A Linux system call from our own code, with the filter active | about 360 ns | (cost of the filter for our calls) |

These are micro-measurements: three runs at 1.99 GHz and 31 °C. They are not rows of
the measurement log.

### Process numbers

The 32-bit C library refuses process ids above 65 535. The device's limit is 32 768, so this holds
here. A desktop Linux hands out larger ids, so the host runs the guest process under `qemu-arm` in
a private pid namespace (`tools/run-guest.sh`).

### Run the native guest for 60 frames

On 2026-11-25 the maintainer approved the USA Rev 1 copy at
`/data/local/tmp/oot3ds/oot3d.cci`. Its SHA-256 matched the host copy.
The guest reads the image in place. Put `guest` and the matching `code.elf`
in the same directory. Always set `--frames` because the device has no time limit.

```sh
adb shell 'cd /data/local/tmp/oot3ds &&
  chmod 755 guest &&
  save=$(mktemp -d ./save.XXXXXX) &&
  ./guest code.elf --romfs oot3d.cci:0x2fd800:0x1c00c3f0 --save-dir "$save" --frames 60'
```

Expect `guest: END after 60 frames` and exit code 4. For another image,
run `sh tools/rom-range.sh "$ROM"` on the host. Replace the file name in its
output with the device file name and use the matching `code.elf`.
[`device-measure.sh`](../../tools/device-measure.sh) takes just the offset and
size in `ROMFS_RANGE=<offset>:<size>`. See the [host run](../toolchain.md#try-it)
and [guest output contract](../guest-process.md#3-output-contract).
The [synthetic guest tests](../../tests/guest/run.sh) use `romfs.bin:0x1000:0x1800`.

## Process launch and IPC

A second spike, on 2026-11-25, proved that an installed app can start the 32-bit process:

| Question | Result |
| --- | --- |
| Does the installer extract a 32-bit program from the APK? | Yes, from `lib/arm64-v8a/` under a `lib*.so` name. That is the only ABI directory that this installer extracts. |
| May an unprivileged app start it? | Yes: uid 10117, SELinux context `untrusted_app`, no root. |
| Does the spike's ARMv6K test still pass in that process? | Yes, all of it, the seccomp trap included. |
| Can the two processes share memory? | Yes: a file in the app's private storage, mapped `MAP_SHARED` by both. 2000 of 2000 exchanges were correct. |

The same spike measured about 0.33 ms per round trip with naive polling. A later spike replaced
polling with a futex in the shared file. It measured about 65 µs one way at 30 fps, with the
waiting side at 0.1 % CPU (2026-11-26). That is fast enough to hand over one frame record per frame. It is far too
slow for a kernel call. So every kernel call is answered inside the guest process.

## Security: SELinux and seccomp

The firmware that Anbernic ships is a `userdebug` build. SELinux is permissive, and `adb shell`
runs as root. App processes carry no seccomp filter (`Seccomp: 0`, also for `zygote64`). Stock
Android installs one.

These facts mattered, because every early test ran on a permissive system. A spike on 2026-12-09
switched SELinux to enforcing with `setenforce 1` and ran two paths:

| Path | Result under enforcing |
| --- | --- |
| The development app starts the guest process | It ran 1500 frames, then 3000 frames, with the title on both panels. The guest process printed `guest: net seccomp=on`. No STOP line. |
| The builder APK reads the dump, builds a game APK and installs it | The install worked. The built game started from the launcher with picture and sound. |

Over five enforcing windows, the kernel log showed one denial per window, always the same one. The
Mali driver's render thread read a sysfs file of its kernel module. The driver falls back, and every
run worked. No denial came from the guest process, its seccomp filter, the shared file, the futex,
the sound or the package installer.

So native execution does not depend on a permissive SELinux, for this firmware's policy. The test
did not cover a different policy in a future firmware, enforcing from boot, or an app seccomp
filter. A firmware update that adds one of these is the main risk to the design.
[Limits and risks](11-limits-and-risks.md) lists it.

## Temperature and power

### Thermal zones

| Zone | Trip points | Cooling devices |
| --- | --- | --- |
| `soc-thermal` (zone 0), governor `power_allocator` | 75.0 °C passive, 85.0 °C passive, 115.0 °C critical | CPU frequency and GPU frequency, bound on the 85 °C trip |
| `gpu-thermal` (zone 1) | 115.0 °C critical only | none |
| `battery` (zone 2) | none | none |

Zone 0 reported 2 °C hysteresis, `sustainable_power` 905, `k_po` 92 and `k_pu` 185.
The CPU and GPU each had weight 1024 at the 85 °C trip. The maximum cooling
states were 7 for device 0 (`cpufreq-cpu0`), 0 for device 1 (`devfreq-rkvdec`)
and 5 for device 2 (`devfreq-gpu`). The system app `com.cghs.stresstest`
remained resident after `am force-stop`.

The first trip that can act is the passive trip at 75 °C. We read a run as "throttled" when any of
these is true:

- the CPU policy's `scaling_max_freq` is below 1992000,
- the GPU's `max_freq` is below 800000000,
- cooling device 0 or 2 has a `cur_state` above 0,
- the Android Thermal Status is above 0.

### Measured temperatures

| Date | Run | Peak | Throttled |
| --- | --- | --- | --- |
| not dated in the source | the title, 25 minutes, ship layout | 66.3 °C GPU, 67.5 °C system chip | no |
| 2026-12-02 | the 20-minute run of the P5 gate | 63.9 °C | no |
| 2026-12-08 | a replay of the Ganondorf fight, 3 runs | 67.5–68.1 °C GPU | no |

Scene runs that started at 50 °C ended at 57–59 °C. Read GPU temperature from `gpu-thermal`.
None of these runs reached the first trip point. The results apply to the builds and scenes in the table.
They do not establish the temperature during a long session with the current Vulkan player.

### Power

The device draws more power under the game than a PC's USB port gives. On 2026-12-08, on PC USB
at 97 % charge, the battery current was a mean of -768 mA (3160 mW) during a scene run. Long
measurement runs use a wall charger, with `adb` over WLAN.

## Other hardware the port uses

| Part | Facts | Use |
| --- | --- | --- |
| Gyroscope | Rockchip `gyro`, fixed 200 Hz, about 148 Hz observed. The driver does not remove a bias of about 0.01 rad/s. | Aiming by motion (`hid:USER`) |
| Accelerometer | `Accel Sensor`, up to 100 Hz | Gravity for `hid:USER` |
| Sensor position | In the lower half. Its axes are the lower panel's natural Android frame. | The angle of the lid does not change gravity. |
| Lid | A Hall switch exists | Planned for the 3DS sleep event (`APT:U`) |
| Gamepad | Android `InputDevice` | Buttons and circle pad |

On 2026-12-04 the maintainer measured +Z up with the unit flat, +Y and +Z in the
playing position (about 44°), and +X up on the left edge. Moving the lid from
fully open to about 30° left the gravity reading unchanged. With the device held
like a 3DS, yaw is the integral of the z rate, pitch of the x rate, and roll of the y rate.

## The RG DDS

The port also supports the Anbernic RG DDS. It takes the same APK. Read from the maintainer's unit
over `adb` on 2026-12-19:

| Property | RG DDS | RG DS |
| --- | --- | --- |
| `ro.product.model` | `RG DDS` | `RG DS` |
| System chip | Qualcomm SG6275P (`pineapple`) | Rockchip RK3568 |
| CPU | 8 cores: 3 up to 1.90 GHz, 4 up to 2.61 GHz, 1 up to 2.80 GHz | 4 cores up to 2.0 GHz |
| 32-bit programs | none: `execve` fails with `ENOEXEC` | the kernel runs them |
| GPU | Adreno 22 | Mali-G52 2EE |
| RAM | 7 508 240 kB | 3 027 716 kB |
| Android | 16, SDK 36, SELinux enforcing | 14, SDK 34 |
| Kernel | 6.1.162, pages of 4096 bytes | 6.1.141 |
| Display 0, the activity's | 1200x720, the upper panel: the 3DS top screen | 640x480, the lower panel: the bottom screen |
| Display 2, the presentation's | 960x720, the lower panel: the bottom screen | 640x480, the upper panel: the top screen |

The following comparison describes the software at the time of the measurements.

| Subject | On the RG DDS | Chapter |
| --- | --- | --- |
| Game code | translated by the 64-bit guest | [Native execution](04-native-execution.md) |
| Resolution | 3x, the panels' own size; the top panel is 5:3 like the 3DS's, so the view is not widened | [Graphics](../pica-capture.md#internal-resolution) |
| Upper panel | 60 FPS by default, as on the other devices | [Native execution](04-native-execution.md#picture-in-between-lever) |
| Motion sensor | the panels are upright by nature, so the axes are turned | [Motion tests](#aiming-by-motion) |
| Earlier standalone APK settings | 1×, 2× and 3× in 5:3 | [Boundary and app](#settings) |

Android 16 halves the composition rate for content at 30 pictures a second. The app asks for 60 Hz
with `Surface.setFrameRate` (`Main.java`).

## The RG DS and RG DS Plus on BananaOS

The Plus test unit ran BananaOS 0.7.0 with kernel 7.2.7 on 2026-12-13.
It has the same RK3568 as the RG DS, about 981 MiB of RAM and no swap.
Both 1024×768 panels refresh at 60 Hz. At the default 2× scale, the renderer
produces an 800×480 top image and a 640×480 bottom image. To fill the panels,
the display path scales the widths by 1.28 and 1.6 respectively and both heights by 1.6.

The Linux app reads the controls through evdev and writes audio through ALSA.
The RG DS also supplies motion data through IIO. On 2026-12-28 the maintainer confirmed bow aiming
after the app applied the same rotation to the accelerometer and the gyroscope.
The [sensor measurements](#aiming-by-motion) explain why a pitch correction alone failed.
The Plus supplies zero rotation.

The [Linux package](../architecture/12-vulkan.md) includes the Vulkan driver for the Mali-G52 (Mesa PanVK).
The app presents Vulkan images through DRM/KMS. On the Plus, track available memory as well as process RSS.
Graphics buffers can consume memory outside the process totals.
See the [performance measurements](09-performance.md) and [longer tests still needed](../open-points.md#linux-bananaos).

## App and boundary experiments

### Starting the guest process

The [Android launch test](#process-launch-and-ipc) determined where to package the guest.
The APK installs it as `lib/arm64-v8a/libguest.so`. When both guests are present,
the app tries to execute the 32-bit program without arguments. Only `ENOEXEC` selects the translator.
The probe took 2 ms on RG DS and less than 1 ms on RG DDS.
The property `ro.product.cpu.abilist32` was empty on both devices on 2026-12-17.

See the [static build for API level 34](#the-kernel-still-runs-32-bit-programs),
[SELinux tests](#security-selinux-and-seccomp) and [firmware limits](../architecture/03-rg-ds.md#firmware-dependence).

### Android panel selection

The [physical check](#the-two-panels) established the panel order on the RG DS.
On 2026-12-28 the two Vulkan swapchains had build and host simulation coverage.
The [hardware checks](../open-points.md#android) are separate.

### RG DDS comparison

The [RG DDS](#the-rg-dds) uses the same app interface with a translating `libguest64.so`.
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

### Shared screenshots on RG DS

On 2027-01-01 we tested internal storage on the RG DS with Android 14 over USB.
We used **Play** and opened **Settings** > **Screenshot** at the title screen.
The installed launcher (APK SHA-256 prefix `149ef62d5b18`) wrote the PNG to
private storage. After an in-place update with `adb install -r` (APK
`fe2c58136f13`), the launcher exported that PNG and one older picture.
**Settings** > **Info** showed `/storage/emulated/0/Okarina-RGDS/screenshots`.
The top screen confirmed **Saved Okarina-RGDS/screenshots/**.

Two A presses sent through ADB at frame 864 produced separate files,
`okarina-20270101-160206.png` and `okarina-20270101-160206-1.png`. The PNGs were
identical. After resuming and pausing at frame 1174, a simulated tap on
the lower panel captured the new picture. Both screens appeared in a
single 640×960 PNG, top above bottom, without the pause menu.

After **Quit game** and another launcher start, the folder and Android
MediaStore each contained five PNGs. The launcher made no duplicate exports.
Android Gallery displayed the last capture from its MediaStore URI.
The four test pictures transferred with `adb pull` matched their SHA-256
checksums on the device. All 13 files under `saves/` and `states/` matched
their checksums from before the test. No SD card was mounted.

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

Commit `834fae1` added the [online updater](../architecture/08-boundary-and-app.md#bananaos-launcher-updates).
On 2026-12-28, the Plus ran an isolated test launcher with the version number v0.0.5.
It downloaded internal build v0.0.6 from GitHub and started it. Scripted controls
covered detection, skip, retry, offline start and an interrupted download.
The test simulated game launch. Physical controls, layout on both panels
and return to play still need a device check.

### Standalone Android launcher

In the Android update test, `Okarina.apk` from internal build v0.0.6 replaced v0.0.5.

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

## Sources

- [ADB readings](#checks-with-adb) and [device measurements](../../tools/device-measure.sh) for clocks, temperatures and memory
- [Android panel selection](../../app/src/dev/okarina/app/Main.java) and [guest selection](../../app/jni/guest_pick.h)
- [BananaOS test commands](../toolchain.md#tests-on-the-rg-ds-plus), [Linux player](../../app/linux/) and [Vulkan measurements](../../tools/linux/vulkan/README.md)
- [Motion measurements](../open-points-history.md) and [remaining device checks](../open-points.md)
