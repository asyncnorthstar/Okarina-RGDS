# RG DS and RG DS Plus porting wiki

Okarina RGDS runs *Ocarina of Time 3D* on the RG DS and RG DS Plus.
The two devices run the 32-bit game code directly.
The guest process supplies the 3DS kernel and services.
The 64-bit app process uses Vulkan to show the pictures on two panels.

## Tasks

- To start a port, use the [porting sequence](01-overview.md#porting-sequence) and the [clean-room rules](10-method.md#the-clean-room).
- For a different device, compare the [hardware](03-rg-ds.md#device-comparison) and the [system requirements](11-limits-and-risks.md#portability-checklist).
- For a problem with display timing, examine [one game step](01-overview.md#follow-one-game-step) and [one Vulkan submission](12-vulkan.md#follow-one-submission).
- For a sound problem, examine the [audio ring](07-audio.md#the-audio-ring-in-the-boundary) and the [frame queue](09-performance.md#queue-depth-and-latency).

## Technical reference

| Chapter | Subject |
| --- | --- |
| [01 Overview](01-overview.md) | Operating systems, game versions and the two processes |
| [02 The 3DS](02-3ds-hardware.md) | Processor, memory, services, graphics, sound and card image |
| [03 Handhelds](03-rg-ds.md) | Panels, sensors and device interfaces on Android and BananaOS |
| [04 Native execution](04-native-execution.md) | Loader, ARM instructions, title patches and intermediate pictures |
| [05 Kernel and services](05-hle-kernel-and-services.md) | Kernel calls, threads, virtual time, files and game languages |
| [06 Graphics](06-graphics.md) | PICA200 commands, frame records and the reference renderer |
| [07 Sound](07-audio.md) | DSP, mixer, audio buffers and playback |
| [08 Boundary and app](08-boundary-and-app.md) | Shared memory, input, saves, installation and updates |
| [09 Timing and resources](09-performance.md) | Frame rate, display delay, sound and memory |
| [10 Method](10-method.md) | Clean room, reference pictures and STOP lines |
| [11 Compatibility](11-limits-and-risks.md) | Hardware requirements, firmware and software limits |
| [12 Vulkan](12-vulkan.md) | Pipeline preparation, rendering and display output on Linux and Android |

Use the [glossary](glossary.md) for technical terms.
The [title table](../../runtime/guest/title.cpp) gives the patch addresses for each version.
Game addresses in this wiki are for USA Rev 1 unless the text gives a different version.

## Test results and experiments

The [experiment index](../experiments/index.md) gives the test procedures, measurements and results for each chapter.
For installation on a handheld, refer to the [installation instructions](../../README.md#install).
