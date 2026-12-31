# Okarina RGDS porting wiki

[Overview](#overview) · [Technical reference](#technical-reference) · [Glossary](#glossary) · [Experiments](../experiments/index.md) · [Installation](../../README.md#install)

## Tasks

- **Start a port.** Read the [clean-room rules](10-method.md#the-clean-room). Follow the [porting sequence](#porting-sequence).
- **Check a new device.** Compare the [hardware](03-rg-ds.md#device-comparison) and the [system requirements](03-rg-ds.md#portability-checklist).
- **Trace a late picture.** Follow [one game step](#follow-one-game-step) and [one Vulkan submission](12-vulkan.md#follow-one-submission).
- **Find a sound gap.** Check the [audio ring](07-audio.md#the-audio-ring-in-the-boundary) and the [frame queue](09-performance.md#queue-depth-and-latency).

## Technical reference

| Area | What to check |
| --- | --- |
| [3DS hardware](02-3ds-hardware.md) | Processor, memory, services, graphics, sound and card image |
| [Handhelds](03-rg-ds.md) | Panels, sensors, device interfaces and [compatibility limits](03-rg-ds.md#compatibility-and-implementation-limits) |
| [Native execution](04-native-execution.md) | Loader, ARM instructions, title patches and intermediate pictures |
| [Kernel and services](05-hle-kernel-and-services.md) | Kernel calls, threads, virtual time, files and game languages |
| [Graphics](06-graphics.md) | PICA200 commands, frame records and the reference renderer |
| [Sound](07-audio.md) | DSP, mixer, audio buffers and playback |
| [Boundary and app](08-boundary-and-app.md) | Shared memory, input, saves, installation and updates |
| [Timing and resources](09-performance.md) | Frame rate, display delay, sound and memory |
| [Method](10-method.md) | Clean room, reference pictures and STOP lines |
| [Vulkan](12-vulkan.md) | Pipeline preparation, rendering and display output on Linux and Android |

## Test results and experiments

The [experiment index](../experiments/index.md) lists test procedures and device measurements.
The [design history](../experiments/04-native-execution.md#choosing-an-execution-model) explains the choice of guest architecture.

## Overview

Okarina RGDS supplies the 3DS interfaces that *Ocarina of Time 3D* uses.
The RG DS and RG DS Plus run the 32-bit ARM game code directly.
The RG DDS uses a [64-bit translator](../experiments/04-native-execution.md#the-64-bit-guest-translated-code).

| Device | Operating system | [Package](08-boundary-and-app.md#getting-the-game-onto-the-device) | Display and sound |
| --- | --- | --- | --- |
| RG DS, RG DDS | Android | `Okarina.apk` | Two Vulkan swapchains and AAudio |
| RG DS, RG DS Plus | BananaOS | `Okarina.sh` | DRM/KMS and ALSA |

### What runs where

```text
                Guest                             64-bit app
     ┌─────────────────────────┐        ┌─────────────────────────────┐
     │ ARM game code           │        │ Android or BananaOS         │
     │    ↓                    │        │                             │
     │ Kernel and services     │        │                             │
     │   GSP  ─────────────────┼───────►│ Vulkan → upper/lower panels │
     │   DSP  ─────────────────┼───────►│ Resampler → audio output    │
     │   HID  ◄────────────────┼────────│ Buttons, touch, motion      │
     │   FS   ↔ RomFS and saves│        │                             │
     │   Scheduler and state ◄─┼───────►│ Pause, save and load        │
     └─────────────────────────┘        └─────────────────────────────┘
                                shared
                                memory
```

The guest owns the 3DS address space. A thread can make a kernel call and get its result without waking the app.
The app controls the graphics driver, display surfaces, sound and input devices.
The [boundary](08-boundary-and-app.md#the-boundary) transfers complete frame records, sound blocks, input and control messages between the processes.

Android on the RG DS supplies only 64-bit graphics libraries. The 64-bit app loads them.
The kernel can also start a separate 32-bit guest with a statically linked C library.
BananaOS uses the same division of work.

### Porting sequence

Follow the [clean-room rules](10-method.md#the-clean-room) at each step.
Keep extracted files and saved games outside version control.
The packages contain no game data. The player supplies a decrypted card image.

1. Check that the [processor and kernel](03-rg-ds.md) can run the program. Check access to both panels and a sound device.
2. Identify the [card image](02-3ds-hardware.md#the-rom-container). Compare the decoded segments and stack with the program header.
3. Before the first instruction, [reserve the 3DS address space](04-native-execution.md#address-space), map the segments and prepare to intercept calls.
4. Implement [thread waits, wake-ups and service messages](05-hle-kernel-and-services.md). Advance the clock even when all threads sleep.
5. [Capture the memory](06-graphics.md) that each draw uses. [Mix sound](07-audio.md) at the guest sample rate.
6. [Show each screen](12-vulkan.md) on the correct panel. Map [input](08-boundary-and-app.md#input) back to the game.
7. Coordinate pause, resume, game saves, [savestates](08-boundary-and-app.md#savestates) and shutdown across both processes.
8. Track [timing](09-performance.md) on each panel and check the audio reserve. Omit optional work when the app falls behind.

### From the card image to the running game

The importer checks the card and program headers and the ExeFS `.code` hash.
It stores the decoded program in `code.elf`. On Android it copies the read-only file system to `romfs.bin`.
On BananaOS it records the byte range in the original card image. The player must keep that image on the card.

The guest checks the program hash before it changes any instructions.
The [title table](../../runtime/guest/title.cpp) supplies the patch addresses, console region and game languages.
Unless specified otherwise, addresses in this wiki refer to USA Rev 1.

| Okarina build | Product code | Game languages |
| --- | --- | --- |
| USA Rev 1 | `CTR-P-AQEE` | English, French, Spanish |
| EUR | `CTR-P-AQEP` | English, French, German, Italian, Spanish |
| JPN | `CTR-P-AQEJ` | Japanese |

One product code can cover several revisions. Check the image before you use an address from the table.
For example, the movie loop moves between builds while a call in the draw loop stays at the same address.
A single offset cannot relocate all the [title patches](04-native-execution.md#title-patches).

### Follow one game step

1. A VBlank event makes input available to the game. The scheduler wakes the threads that can run.
2. The game updates the scene. The guest answers kernel calls and service requests on the calling thread.
3. The game submits a command list and transfers through `gsp::Gpu`. The guest records the commands and the memory they use.
4. The app reads the records in order. The Vulkan renderer reconstructs the pictures and schedules each panel independently.
5. The next step uses the next input sample. While the guest waits, the scheduler can deliver audio events or wake sleeping threads.

Sound has a separate clock. The guest mixes blocks of 160 stereo samples at 32,728 Hz.
One block per picture would give the wrong playback speed.
The app resamples the blocks at the device rate.
The guest normally waits when the [audio ring](07-audio.md#the-audio-ring-in-the-boundary) reaches its fill target.

The game targets 30 logic steps per second. At 60 FPS the guest can draw an intermediate view on the upper panel.
It must preserve the game state across that draw. The lower panel receives regular updates.
See [picture timing](09-performance.md) for the relation between guest frames, game steps and displayed pictures.

### Adapting the design to another game

Compare the [3DS hardware](02-3ds-hardware.md) with the [implementation limits](03-rg-ds.md#compatibility-and-implementation-limits).
Another title can use different instructions, schedule work on both cores or request different graphics state.
Check these requirements before you reuse a handler or patch.
Keep the [STOP line](10-method.md#the-stop-line) that identifies the first unsupported operation and its context.

## Glossary

[Port](#the-port-and-its-parts) · [Execution](#how-the-game-code-runs) · [3DS](#the-3ds-operating-system) · [Graphics and sound](#graphics-and-sound) · [Device interfaces](#device-interfaces) · [Method](#method)

### The port and its parts

| Term | Meaning |
| --- | --- |
| **port** | Okarina RGDS, the software that runs the game on the [supported handhelds](#overview). |
| **game** | *The Legend of Zelda: Ocarina of Time 3D*. The port supports USA Rev 1, EUR and JPN. |
| **game code** | The ARM machine code of the game, as the 3DS executes it. |
| **game image** | The decoded program file (`code.elf`) from the player's decrypted card image. |
| **RomFS** | The read-only file system in the game's ROM container. It holds the models, textures, sound and text. |
| **guest process** | Executes the game code and implements kernel calls, services and sound mixing. |
| **app process** | The 64-bit process that draws pictures, plays sound and reads input on Android or Linux. |
| **in-game save** | Files that the game writes through `fs:USER` and commits to its save archive. |
| **savestate** | A snapshot of the guest and renderer at a guest frame. It includes a copy of the game's save files. |
| **boundary** | The shared file that connects the guest process and the app process (`runtime/shared/boundary.h`). |
| **host** | The development computer used to build the packages and inspect guest output. |
| **device** | The handheld running the port. [Device interfaces](03-rg-ds.md) depend on the model and operating system. |

### How the game code runs

| Term | Meaning |
| --- | --- |
| **native execution** | The CPU executes the 32-bit ARM game code directly after the loader rewrites selected instructions. The RG DS and RG DS Plus use this path. |
| **emulator** | A program that reproduces another system's behaviour. The project uses an unchanged emulator for reference observations. |
| **AArch32** | The 32-bit ARM execution state of the native guest. The app runs in the 64-bit state, AArch64. |
| **ABI** | Application binary interface. It specifies how compiled code passes arguments, returns results and uses registers and memory. |
| **rewritten instruction** | A kernel call (`svc`), thread-register read or CP15 barrier that the loader replaces before the game starts. |
| **stub** | A short piece of code that the loader makes for one rewritten instruction. |
| **title patch** | A change at an address for a specific game build. Each patch checks the original instruction first. |
| **lever** | An on/off setting, for example the full-panel view of the top screen. |
| **safety net** | The native guest's seccomp filter for kernel calls that the loader missed. |

### The 3DS operating system

| Term | Meaning |
| --- | --- |
| **HLE** | High-level emulation. Our C++ code answers the requests of the game. The 3DS operating system itself does not run. |
| **kernel call** | A request to the 3DS kernel through the `svc` instruction, for example `CreateThread`. |
| **service** | A 3DS system program that the game sends requests to, for example `fs:USER` (files) or `gsp::Gpu` (graphics). |
| **service request** | One message from the game to a service, sent with the kernel call `SendSyncRequest`. |
| **handler** | The C++ function that answers one kernel call or one service request. |
| **handle** | A 32-bit number that the game uses to name a kernel object (thread, event, mutex, session …). |
| **guest lock** | The lock that lets only one game thread run at a time. |
| **virtual clock** | The time the game sees. It advances at calls and moves to scheduled events at idle. |
| **VBlank** | The signal at the start of each screen refresh. The port schedules 60 VBlank pairs per virtual second. |
| **tick** | One unit of the 3DS system clock. There are 268,111,856 ticks in one second (`GetSystemTick`). |
| **audio frame** | One block of 160 stereo samples that the DSP mixes at 32,728 Hz. |

### Graphics and sound

| Term | Meaning |
| --- | --- |
| **PICA200** | The GPU of the 3DS. |
| **command list** | A list of PICA200 register writes that the game gives to the GPU. |
| **frame record** | The data for one guest frame. It includes GX commands and the memory they use. Live records can refer to an earlier command list. |
| **renderer** | Our code that converts command lists into Vulkan commands (`runtime/pica`). |
| **combiner** | The six PICA200 stages that mix colours from textures, lighting and vertex colour. |
| **DSP** | The 3DS sound processor. In the port, our C++ code does its work in the guest process. |
| **guest frame** | One VBlank pair. The guest counts these pairs for `--frames` and savestate positions. |
| **game step** | One update of game logic. The target is 30 steps per second at either frame rate. |
| **intermediate picture** | The extra upper view at 60 FPS. It uses an interpolated camera and model poses. The guest can omit it under load. |
| **picture** | An image for one panel. The upper panel can receive an extra picture between regular game updates. |
| **top screen**, **bottom screen** | The two screens of the 3DS. The top screen is 400×240, the bottom screen 320×240. |
| **upper panel**, **lower panel** | The handheld's physical displays for the top and bottom screens. [Display numbers and sizes](03-rg-ds.md) depend on the device. |

### Device interfaces

| Term | Meaning |
| --- | --- |
| **Vulkan** | The graphics API the app uses to send work to the GPU. |
| **swapchain** | A set of images that the app acquires, draws into and presents to an Android surface. |
| **DRM/KMS** | Direct Rendering Manager and Kernel Mode Setting. The Linux app uses these interfaces to configure the displays and present images. |
| **CRTC** | A display controller that supplies the timing and pixel stream for an output. |
| **DMA-BUF** | A Linux interface for sharing a buffer between devices. The app uses it to share image memory between Vulkan and DRM. |
| **fence** | A synchronization object that signals completion of work, for example when the GPU finishes writing an image. |
| **page flip** | A switch to a different display buffer. The previous buffer can be reused once the display has released it. |
| **AAudio**, **ALSA** | The Android and Linux interfaces respectively that send samples to the sound device. |
| **audio reserve** | The number of complete, unread DSP blocks in the [audio ring](07-audio.md#the-audio-ring-in-the-boundary). |

### Method

| Term | Meaning |
| --- | --- |
| **STOP line** | A diagnostic that identifies an unsupported operation or fault. [Player mode](06-graphics.md#effects-the-renderer-does-not-have) can omit a draw with unsupported state. |
| **clean room** | Our rule that no one who writes code for the port reads emulator source code or leaked documents. |
| **oracle** | The unchanged Azahar program used for comparison. [Method](10-method.md#two-teams) describes the separate role that supplies behaviour notes. |
| **reference frame** | A picture of a known moment of the game, made with the oracle. We compare our picture with it. |
| **frame recording** | A file of frame records of one run (`--capture`). The host tool `pica-replay` draws it again. |
| **input recording** | The input and timing of a played run. A [replay](09-performance.md#short-replays-from-a-savestate) supplies that input to the guest. |
