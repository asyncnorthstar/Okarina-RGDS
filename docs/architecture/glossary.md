# Glossary

[Porting wiki](README.md)

These terms distinguish the game, the two processes and the data that passes between them.

## The port and its parts

| Term | Meaning |
| --- | --- |
| **port** | Okarina RGDS, the software that runs the game on the RG DS and RG DS Plus. |
| **game** | *The Legend of Zelda: Ocarina of Time 3D*. The port supports USA Rev 1, EUR and JPN. |
| **game code** | The ARM machine code of the game, as the 3DS executes it. |
| **game image** | The decoded program file (`code.elf`) from the player's decrypted card image. |
| **RomFS** | The read-only file system in the game's ROM container. It holds the models, textures, sound and text. |
| **guest process** | The process that executes the game code and implements kernel calls, services and sound mixing. |
| **app process** | The 64-bit app process on Android or Linux. It draws the pictures, plays the sound and reads the input. |
| **in-game save** | Files that the game writes through `fs:USER` and commits to its save archive. |
| **savestate** | A snapshot of the guest and renderer at a guest frame. It includes a copy of the game's save files. |
| **boundary** | The shared file that connects the guest process and the app process (`runtime/shared/boundary.h`). |
| **host** | The development computer used to build the packages and inspect guest output. |
| **device** | The handheld running the port. [Device interfaces](03-rg-ds.md) depend on the model and operating system. |

## How the game code runs

| Term | Meaning |
| --- | --- |
| **native execution** | The CPU executes the 32-bit ARM game code directly after the loader rewrites selected instructions. The RG DS and RG DS Plus use this path. |
| **emulator** | A program that reproduces another system's behaviour. The project uses an unchanged emulator for reference observations. |
| **AArch32** | The 32-bit ARM execution state used by the guest. The app runs in the 64-bit state, AArch64. |
| **ABI** | Application binary interface. It specifies how compiled code passes arguments, returns results and uses registers and memory. |
| **rewritten instruction** | One of the instructions that the loader replaces before the game code starts: a kernel call (`svc`), a thread-register read or a CP15 barrier. |
| **stub** | A short piece of code that the loader makes for one rewritten instruction. |
| **title patch** | A change at an address for a specific game build. Each patch checks the original instruction first. |
| **lever** | A setting that changes how the port runs, for example the full-panel view of the top screen. A lever can be on or off. |
| **safety net** | The native guest's seccomp filter for kernel calls that the loader missed. |

## The 3DS operating system

| Term | Meaning |
| --- | --- |
| **HLE** | High-level emulation. Our C++ code answers the requests of the game. The 3DS operating system itself does not run. |
| **kernel call** | A request of the game code to the 3DS kernel, made with the `svc` instruction (for example `CreateThread`). |
| **service** | A 3DS system program that the game sends requests to, for example `fs:USER` (files) or `gsp::Gpu` (graphics). |
| **service request** | One message from the game to a service, sent with the kernel call `SendSyncRequest`. |
| **handler** | The C++ function that answers one kernel call or one service request. |
| **handle** | A 32-bit number that the game uses to name a kernel object (thread, event, mutex, session …). |
| **guest lock** | The lock that lets only one game thread run at a time. |
| **virtual clock** | The time the game sees. It advances at calls and moves to scheduled events at idle. |
| **VBlank** | The signal at the start of each screen refresh. The port raises it on a grid of 60 points in one second of the virtual clock. |
| **tick** | One unit of the 3DS system clock. There are 268,111,856 ticks in one second (`GetSystemTick`). |
| **audio frame** | One block of 160 stereo samples that the DSP mixes at 32,728 Hz. |

## Graphics and sound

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

## Device interfaces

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
| **audio reserve** | The number of complete, unread DSP blocks in the [sound ring](07-audio.md). |

## Method

| Term | Meaning |
| --- | --- |
| **STOP line** | A diagnostic that identifies an unsupported operation or fault. [Player mode](06-graphics.md#effects-the-renderer-does-not-have) can omit a draw with unsupported state. |
| **clean room** | Our rule that no one who writes code for the port reads emulator source code or leaked documents. |
| **oracle** | The unchanged Azahar program used for comparison. [Method](10-method.md#two-teams) describes the separate role that supplies behaviour notes. |
| **reference frame** | A picture of a known moment of the game, made with the oracle. We compare our picture with it. |
| **frame recording** | A file of frame records of one run (`--capture`). The host tool `pica-replay` draws it again. |
| **input recording** | The input and timing of a played run. A [replay](09-performance.md#short-replays-from-a-savestate) supplies that input to the guest. |
