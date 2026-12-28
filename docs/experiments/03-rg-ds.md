# Handheld measurements and firmware checks

[Experiment index](index.md) · [Technical reference](../architecture/03-rg-ds.md)

The Android observations below describe a particular RG DS firmware and the installed app used at the time.
Use [the device notes](../device-rgds.md) for the original readings.
The [RG DDS comparison](#the-rg-dds) documents a different CPU and display arrangement.
The [BananaOS notes](#the-rg-ds-and-rg-ds-plus-on-bananaos) cover the two RK3568 handhelds.

## Identity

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

`screencap -d 2` fails with an empty file. To capture the upper panel, use `screencap -d 1`.

### Which panel is which: settled by a look

The display table does not say which physical panel is which. We first read the order from
`dumpsys` output and took display 0 for the upper panel. The first device build therefore put the
3DS top screen on display 0.

On 2026-11-26 the maintainer looked at the device. Display 0 is the lower panel and display 2 the upper
one. We swapped the screens, and the maintainer confirmed the order. A finger on the lower panel reaches
the activity on display 0.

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

The maintainer tested the axes on 2026-12-04, with the device held like a 3DS. Yaw is the integral of
the z rate, pitch of the x rate, and roll of the y rate.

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
| Resolution | 3x, the panels' own size; the top panel is 5:3 like the 3DS's, so the view is not widened | [Graphics](06-graphics.md) |
| Upper panel | 60 FPS by default, as on the other devices | [Native execution](04-native-execution.md#picture-in-between-lever) |
| Motion sensor | the panels are upright by nature, so the axes are turned | [Boundary and app](08-boundary-and-app.md) |
| Earlier standalone APK settings | 1×, 2× and 3× in 5:3 | [Boundary and app](08-boundary-and-app.md#settings) |

Android 16 halves the composition rate for content at 30 pictures a second. The app asks for 60 Hz
with `Surface.setFrameRate` (`Main.java`).

## The RG DS and RG DS Plus on BananaOS

The Plus test unit ran BananaOS 0.7.0 with kernel 7.2.7 on 2026-12-13.
It has the same RK3568 as the RG DS, about 981 MiB of RAM and no swap.
Both panels refresh at 60 Hz. At the default 2× scale, the renderer produces a 640×480 bottom screen.
The display path scales it to the 1024×768 lower panel.

The Linux app reads the controls through evdev and writes audio through ALSA.
The RG DS also supplies motion data through IIO. On 2026-12-28 the maintainer confirmed bow aiming
after the app applied the same rotation to the accelerometer and the gyroscope.
The [sensor measurements](08-boundary-and-app.md#aiming-by-motion) explain why a pitch correction alone failed.
The Plus supplies zero rotation.

The [Linux package](../architecture/12-vulkan.md) includes the Vulkan driver for the Mali-G52 (Mesa PanVK).
The app presents Vulkan images through DRM/KMS. On the Plus, track available memory as well as process RSS.
Graphics buffers can consume memory outside the process totals.
See the [performance measurements](09-performance.md) and [longer tests still needed](../open-points.md#linux-bananaos).

## Sources

- `docs/device-rgds.md`: identity, compute, displays and their order, touch controllers, thermal zones, frequency tables, sensors, constraints
- `tools/device-measure.sh`: how a measured device run finds the device and logs clocks, temperatures and memory
- [Android panel selection](../../app/src/dev/okarina/app/Main.java) and [guest selection](../../app/jni/guest_pick.h)
- [Linux device information](../development.md), [Linux player](../../app/linux/) and [Vulkan measurements](../../tools/linux/vulkan/README.md)
- [Motion measurements](../open-points-history.md) and [remaining device checks](../open-points.md)
