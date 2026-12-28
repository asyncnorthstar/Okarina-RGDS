# How to port a 3DS game to the RG DS and RG DS Plus

[Porting wiki](README.md) · [Design history](../experiments/01-overview.md)

The RG DS and RG DS Plus can execute the 32-bit ARM instructions used by *Ocarina of Time 3D*.
The game also expects the memory layout, kernel, graphics processor and sound processor of a Nintendo 3DS.
The port supplies these interfaces and connects them to the handheld.

Use this page to plan a port or follow a request through Okarina.
The [device comparison](03-rg-ds.md#device-comparison) covers both handhelds.
The supported game images, patches and service coverage belong to Okarina.

| Device | Operating system | [Package](08-boundary-and-app.md#getting-the-game-onto-the-device) | Display and sound |
| --- | --- | --- | --- |
| RG DS | Android | `Okarina.apk` | Two Vulkan swapchains and AAudio |
| RG DS | BananaOS | `Okarina.sh` | DRM/KMS and ALSA |
| RG DS Plus | BananaOS | `Okarina.sh` | DRM/KMS and ALSA |

## What runs where

```text
             32-bit guest                         64-bit app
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

The guest owns the 3DS address space. A thread can make a kernel call and receive its result without waking the app.
The app owns the graphics driver, display surfaces, audio device and input devices.
The [boundary](08-boundary-and-app.md#the-boundary) transfers complete frame records, sound blocks, input and control messages between them.

On the RG DS, Android supplies only 64-bit graphics libraries.
A 32-bit process cannot load them. The 64-bit app can, and the Linux kernel can start a separate, statically linked 32-bit program.
BananaOS uses the same division of work.

## Porting sequence

Each step supplies an interface for the next one. When adapting the design, establish the game-specific assumptions again.

| Step | What to establish | Where to start |
| --- | --- | --- |
| 1. Identify the target | The processor and kernel can run the program. The app can open two displays and a sound device. | [Hardware and operating systems](03-rg-ds.md) |
| 2. Identify the image | The input is a supported decrypted card image. The decoded segments and stack match the program header. | [The ROM container](02-3ds-hardware.md#the-rom-container) |
| 3. Start the guest | The loader can reserve the 3DS address space, map the segments and intercept calls before the first instruction. | [Native execution](04-native-execution.md) |
| 4. Supply the kernel interfaces | Threads can wait, wake and exchange service messages. The clock advances even if all threads sleep. | [Kernel and services](05-hle-kernel-and-services.md) |
| 5. Produce graphics and sound | Capture the memory that each draw uses. Mix sound at the guest sample rate. | [PICA200](06-graphics.md) and [DSP](07-audio.md) |
| 6. Connect the handheld | Present each screen on the correct panel. Map input in the opposite direction. Keep the two processes in sync. | [Vulkan](12-vulkan.md) and [app interfaces](08-boundary-and-app.md) |
| 7. Preserve the session | Coordinate pause, resume, game saves, savestates and shutdown across both processes. | [Savestates](08-boundary-and-app.md#savestates) |
| 8. Control latency | Track each panel and the audio reserve. Omit optional work when the app falls behind. | [Timing and resources](09-performance.md) |

Use the [clean-room method](10-method.md#the-clean-room) throughout. The packages contain no game data.
The player supplies a decrypted card image. Keep extracted files and saved games outside version control.

## From the card image to the running game

On Android the importer stores the decoded program in `code.elf` and copies the read-only file system to `romfs.bin`.
On BananaOS it stores `code.elf` and retains a byte range in the original card image.
The player must keep that file on the BananaOS card.

The importer checks the card and program headers and the ExeFS `.code` hash.
The guest then identifies the decoded program by its hash before it changes any instructions.
The [title table](../../runtime/guest/title.cpp) supplies addresses for title patches, the console region and language choices.

| Okarina build | Product code | Game languages |
| --- | --- | --- |
| USA Rev 1 | `CTR-P-AQEE` | English, French, Spanish |
| EUR | `CTR-P-AQEP` | English, French, German, Italian, Spanish |
| JPN | `CTR-P-AQEJ` | Japanese |

A product code can cover more than one revision. Match the image before applying an address from a table.
For example, the movie loop moves between these builds while a call in the draw loop stays at the same address.
A single offset cannot relocate all the [title patches](04-native-execution.md#title-patches).

## Follow one game step

1. A VBlank event makes input available to the game. The scheduler wakes the threads that can now run.
2. The game updates the scene. The guest answers kernel calls and service requests on the calling thread.
3. The game submits a command list and transfers through `gsp::Gpu`. The guest records the commands and the memory they reference.
4. The app consumes the records in order. The Vulkan renderer reconstructs the screen contents and schedules each panel independently.
5. The next step uses the next input sample. While the guest waits, the scheduler can deliver audio events or wake sleeping threads.

Sound has a separate clock. The guest mixes blocks of 160 stereo samples at 32,728 Hz.
Tying one block to one picture would produce the wrong playback speed.
The app resamples the blocks at the device rate.
The guest normally waits when the [audio ring](07-audio.md#the-audio-ring-in-the-boundary) reaches its fill target.

The game targets 30 logic steps per second. At 60 FPS the guest can draw an intermediate view on the upper panel.
It must preserve the game state across that draw. The lower panel receives regular updates.
See [picture timing](09-performance.md) for the distinction between guest frames, game steps and displayed pictures.

## Adapting the design to another game

Keep CPU compatibility, system interfaces and changes to game code separate.
The [3DS hardware reference](02-3ds-hardware.md) describes the environment that software expects.
[Implementation limits](11-limits-and-risks.md) identify where this port relies on the behaviour of one game.

A different title can use other instructions, schedule work on both cores or use graphics state that Okarina never requests.
Identify these requirements before reusing a handler or a patch.
A named STOP records the first unsupported operation and its context. Preserve that diagnostic when adding support.
