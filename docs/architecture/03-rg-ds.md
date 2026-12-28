# RG DS and RG DS Plus hardware

[Porting wiki](README.md) · [Device measurements](../experiments/03-rg-ds.md)

The two handhelds use the Rockchip RK3568. They differ in panel resolution, available memory and motion input.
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

Check these requirements when adapting the port to another firmware.

| Requirement | Why it matters |
| --- | --- |
| The kernel supports 32-bit tasks, for example with `CONFIG_COMPAT`. | The kernel must load the guest executable and enter AArch32. |
| The installed app can start the guest and share memory with it. | An interactive shell can have different permissions from an installed app. |
| The guest address range is free. | The game contains absolute pointers. The loader reserves the range before it maps individual segments. |
| CPU instructions and floating-point modes have compatible semantics. | The guest replaces selected ARM11 instructions. Unsupported modes require a separate implementation. |
| The device can load the Vulkan driver in the app process. | Driver availability and the ability to execute the game code are independent. |

The [native loader](04-native-execution.md) handles system calls, thread-local storage and memory barriers.
Each Cortex-A55 core has the same architecture. The port can overlap guest execution, rendering and audio output,
but a single long operation on the guest thread still delays the next request.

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
The Plus has no motion sensor. The input service must still deliver the events the game waits for.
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
