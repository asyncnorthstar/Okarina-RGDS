# RG DS and RG DS Plus hardware and compatibility

[Porting wiki](README.md) · [Device measurements](../experiments/03-rg-ds.md) · [Compatibility and implementation limits](#compatibility-and-implementation-limits) · [Verification records](../experiments/11-limits-and-risks.md)

Both handhelds use the Rockchip RK3568. They differ in panel resolution, available memory and motion input.
On the RG DS, the operating system also determines how the port opens the displays and reads the controls.

## Device comparison

| Property | RG DS | RG DS Plus |
| --- | --- | --- |
| Systems covered here | Android and Linux (BananaOS) | Linux (BananaOS) |
| CPU | Four Cortex-A55 cores, up to 2 GHz | Four Cortex-A55 cores, up to 2 GHz |
| GPU | Mali-G52 | Mali-G52 |
| Guest execution | 32-bit ARM in AArch32 user mode | 32-bit ARM in AArch32 user mode |
| Physical panels | Two 640×480 panels at 60 Hz | Two 1024×768 panels at 60 Hz |
| Memory visible to the OS | About 2.9 GiB on Android | About 981 MiB on BananaOS, no swap |
| Motion input | Gyroscope and accelerometer | No motion sensor |
| Lower panel | Touch input | Touch input |

The memory figures describe the operating systems used by the port. Firmware, reserved memory and running services affect the available budget.
For the Plus, include the display buffers and the driver allocations when sizing a cache.

## CPU and operating system

A 64-bit ARM processor can support several execution states.
Native execution of this game requires **AArch32 in user mode** and kernel support for a 32-bit program.
The Android list of installed application binary interfaces (ABIs) describes the user space.
It does not establish whether the kernel can execute a static ARM program.

On the RG DS, Android uses 64-bit system libraries. The [guest executable](../../tools/build-guest.sh)
links its C library statically. The [app](../../app/jni/app.cpp) loads the graphics driver and starts the guest.
This places the driver and the game's fixed addresses in separate address spaces.
BananaOS uses the same guest architecture with a native Linux app.

After a [firmware change](#firmware-dependence), check these requirements.

| Requirement | Why it matters |
| --- | --- |
| The kernel supports 32-bit tasks, for example with `CONFIG_COMPAT`. | The kernel must load the guest executable and enter AArch32. |
| The installed app can start the guest and share memory with it. | An interactive shell can have different permissions from an installed app. |
| The guest address range is free. | The game contains absolute pointers. The loader reserves the range before it maps individual segments. |
| CPU instructions and floating-point modes have compatible semantics. | The guest replaces selected ARM11 instructions. Unsupported modes require a separate implementation. |
| The device can load the Vulkan driver in the app process. | Driver availability and the ability to execute the game code are independent. |

The [native loader](04-native-execution.md) handles system calls, thread-local storage and memory barriers.
The port can run the guest, renderer and audio output in parallel on the four identical cores.
A long operation on a guest thread can still delay the [next request](#one-guest-core-instead-of-two).

## Display interfaces

The 3DS uses a 400×240 top screen for each eye and a 320×240 bottom screen.
The handheld presents one upper view and one lower view. Each panel has its own output queue.

| Interface | Upper panel | Lower panel |
| --- | --- | --- |
| RG DS Android window | `Presentation` on the secondary display | Activity window on the primary display |
| BananaOS DRM connector, default | `DSI-2` | `DSI-1` |
| Source image at 2× | 800×480 | 640×480 |

### Android

[Main.java](../../app/src/dev/okarina/app/Main.java) uses `DisplayManager` to find the presentation display.
The app obtains a surface for each window and creates one Vulkan swapchain per surface.
The Android display ID, the physical display identifier and the touch device identifier belong to different interfaces.
Resolve the mapping from the API in use. Recreate resources for a surface if Android replaces it.

### BananaOS

[The Linux player](../../app/linux/main.cpp) opens the DRM device. Each connected output needs a mode and a distinct display controller (CRTC).
[The KMS implementation](../../app/linux/kms.cpp) checks the connector and controller assignments.
The app shares Vulkan images with DRM as DMA-BUFs. A release fence signals when the GPU has finished writing the image.
A subsequent page flip releases the previous image for reuse. The two signals protect different parts of the image lifetime.
See [Vulkan presentation](12-vulkan.md#follow-one-submission).

### Screen geometry

Keep the guest coordinates, internal rendering resolution and panel resolution separate.

| Image | RG DS | RG DS Plus |
| --- | --- | --- |
| Bottom screen at 2× | 640×480 fits the panel exactly. | Scale 640×480 by 1.6 on each axis. |
| Top screen with the 5:3 view | A 640×384 picture leaves 48 rows above and below. | Fit the width and centre the picture vertically. |
| Top screen with the 4:3 view | Fill 640×480. | Fill 1024×768. |

A plain stretch from 5:3 to 4:3 distorts a circle. Okarina changes the camera projection before scaling the picture
and corrects the heads-up display (HUD) separately. See [the full-panel view](06-graphics.md#the-full-panel-view).
This is a game-specific solution. A different game can preserve its original composition by leaving borders.

## Input and audio

| Signal | Android on RG DS | BananaOS |
| --- | --- | --- |
| Buttons and sticks | Android input events | Linux [evdev](../../app/linux/evdev.cpp) |
| Touch | Lower window coordinates | Absolute axes of the lower touch device |
| Motion on RG DS | Android sensor events | [IIO](../../app/linux/motion_iio.cpp) gyroscope and accelerometer |
| Sound | AAudio | [ALSA](../../app/linux/audio_alsa.cpp) |

Map a touch through the inverse of the lower picture's placement. A point in a border must not become a touch inside the picture.
For a full lower panel, scale the coordinates to 320×240 and limit the result to the guest coordinate range.

The RG DS sensors move with the lower half of the device.
Transform angular velocity and acceleration into the same coordinate system before combining them.
The Plus has no motion sensor. The [input service](05-hle-kernel-and-services.md#hiduser) must still deliver events to waiting threads, even when the values stay constant.
See [motion input](08-boundary-and-app.md#aiming-by-motion) and [the sound output](07-audio.md).

## Memory and storage

The Plus has 2.56 times as many pixels per panel as the RG DS.
For example, one 32-bit image at 1024×768 uses 3 MiB before padding.
The same image at 640×480 uses about 1.17 MiB. Multiply the cost by the number of images in each queue.
Include depth buffers, textures, intermediate targets and driver memory separately.

BananaOS reads the RomFS from the game file on the storage card.
Keep high-frequency communication in [shared memory](08-boundary-and-app.md#the-boundary).
A file mapping on removable storage can block a write while the kernel prepares a dirty page.
See [resource budgets](09-performance.md) for the effects of queue depth, caching and memory pressure.

## Compatibility and implementation limits

The port supplies the 3DS interfaces that *Ocarina of Time 3D* uses.
Check which assumptions apply to a different device, firmware or game.

### Portability checklist

| Change | What can stay | What needs a new check |
| --- | --- | --- |
| RG DS to RG DS Plus | Native guest, service handlers and Vulkan renderer | Larger panel buffers, available memory, touch ranges and the absence of motion sensors |
| Android to BananaOS on RG DS | Shared records, game logic and rendering commands | Process startup, DRM/KMS, input events, motion axes, audio output, paths and shutdown |
| New firmware | Game-specific interfaces | 32-bit process support, permissions, display assignments and driver capabilities |
| New game revision | 3DS architecture and service protocols | Image identity, patched instructions, region, text, file paths and pipeline coverage |
| Different title | Device interfaces and the division into two processes | CPU modes, scheduler assumptions, service requests, graphics state, DSP protocol and save semantics |

### Differences from a 3DS by design

#### One guest core instead of two

The game requests processor 1 for the sound thread and processor 0 for a helper thread.
In the port, one scheduler and one guest lock let only one guest thread run at a time.
A slow file read on the main thread can therefore delay the next audio block.

| Operation | 3DS | Port |
| --- | --- | --- |
| Threads on the application core | One at a time, highest priority first | Same order |
| Thread on processor 1 | Runs in parallel with the application core | Waits for the guest lock |
| Preemption | When a higher-priority thread wakes | Only during a kernel call or service request |

#### No interrupt from outside the game's calls

A 3DS interrupt can wake a higher-priority thread at any instruction.
The guest changes threads at calls. It delivers scheduled VBlank and audio events when the scheduler becomes idle.
A loop without a call can block all other threads and events without a STOP line.

The movie thread for a Sheikah stone vision polls a state byte.
In USA Rev 1 the loader replaces the branch at `0x00494BE4` with a [yield](04-native-execution.md#poll-yield).
When only polling threads remain ready, the clock can advance to the next event.

#### Virtual time and real time

The [virtual clock](05-hle-kernel-and-services.md#the-virtual-clock) advances at calls and at idle.
The game sees 60 VBlank pairs per virtual second while display events are active.
The app can delay the guest while it reads [frame records](08-boundary-and-app.md#the-boundary) or [audio blocks](07-audio.md#back-pressure).

A late picture or an empty audio ring can occur even when the virtual clock is correct.
At 60 FPS the guest can omit intermediate pictures under load.
The same input and savestate can therefore give different picture counts in adaptive play.

#### Short-vector floating point

ARMv6 VFP supports short vectors. The Cortex-A55 lacks this mode on both handhelds.
The game writes `FPSCR` at one site. It sets vector length zero, flush-to-zero and default-NaN.
A program that uses short vectors can give incorrect results without a fault.
Check these modes before you extend [native execution](04-native-execution.md) to another title.

### Game images, controls and saved state

The [importer](02-3ds-hardware.md#the-rom-container) accepts supported decrypted `.cci` and `.3ds` card images.
Encrypted files, `.cia` packages and `.cxi` files are outside this interface.
[USA Rev 1, EUR and JPN](README.md#from-the-card-image-to-the-running-game) share a Vulkan pipeline catalogue.
The [boots shortcut](04-native-execution.md#the-boots-on-the-d-pad) requires USA Rev 1.

An [in-game save](05-hle-kernel-and-services.md#fsuser) consists of the files that the game commits together.
A process interruption during a background write can lose the newest change. The previous complete commit provides a recovery point.
A [savestate](08-boundary-and-app.md#savestates) also depends on the program image, guest implementation and state format.
The guest writes format 5 when it has a previous pose.
After a restore from format 3 or 4, the first regular picture lacks this pose for interpolation.

### Kernel and sound

- The [scheduler](05-hle-kernel-and-services.md#threads) has room for 16 guest threads, including the main thread.
- The [dispatcher](05-hle-kernel-and-services.md#the-dispatcher) knows the names of calls such as `UnmapMemoryBlock` and `Break`.
  Without a handler, reaching one of those calls stops execution. A named service can also lack specific commands or parameter combinations.
- The [mixer](07-audio.md#what-stops) handles effects that the game computes through the auxiliary buses.
  It rejects nonzero DSP effect blocks and ignores the undocumented front bypass bit. The port outputs stereo.

### Renderer gaps

| Area | Limit |
| --- | --- |
| [Fragment lighting](06-graphics.md#fragment-lighting) | The renderer supports directional lighting, normal maps, the D0 table and highlight clamping. Other lookup tables, spot lights, distance attenuation, Fresnel and shadows can still stop a draw. |
| Zero light vector | [The lighting code](../../runtime/pica/lighting.cpp) assumes a zero direction with no diffuse contribution. The hardware result remains uncertain. |
| [Combiner](../../runtime/pica/combiner.cpp) | Stage 0 rejects previous-buffer source 13. With lighting off, sources 1 and 2 give zero, including alpha. A disabled texture unit also gives zero. |
| Intermediate pictures | A second draw must preserve the state the next regular draw expects, including the vertex buffer index. An effect that updates state on every draw needs special handling. |
| Screen effects | The ending's sepia readback and inverted RGB shader remain outside the supported effects. |

[Player mode](06-graphics.md#effects-the-renderer-does-not-have) can omit a valid draw with unsupported state and warn the player.
The resulting picture is incomplete. Malformed commands, Vulkan failures and guest stops still end the run.
See [the STOP line](10-method.md#the-stop-line) for the diagnostic format.

### Firmware dependence

A firmware update can change the kernel, system libraries and access policies independently.
BananaOS uses only the native guest. Check the [processor and kernel requirements](#cpu-and-operating-system) from the installed app.
Check that the guest can install its filter.
If launch fails, distinguish file access or policy errors from an unsupported executable format.

For each panel, check orientation and ownership from the [device interface](#display-interfaces) to the [Vulkan submission](12-vulkan.md#follow-one-submission).
A driver can support rendering and still lack a presentation or synchronization feature.
After a surface change, check that touches still map to the displayed rectangle.

### Scope of a compatibility claim

Importing an image establishes its identity. Reaching a scene establishes one path into it.
Entry from normal play can require inventory, event flags or a return location that direct entry lacks.
Trace a failure through the preceding state changes before you identify the cause.

For device and revision coverage, see the [verification records](../experiments/11-limits-and-risks.md)
and [open points](../open-points.md).
