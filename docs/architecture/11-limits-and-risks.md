# Compatibility and implementation limits

[Porting wiki](README.md) · [Coverage and unresolved observations](../experiments/11-limits-and-risks.md)

Okarina supplies the 3DS interfaces that *Ocarina of Time 3D* uses.
Direct CPU execution leaves the operating system, memory layout, timing and peripherals to the port.
Use these limits to decide which parts of the design can transfer to another device or title.

## Portability checklist

| Change | What can stay | What needs a new check |
| --- | --- | --- |
| RG DS to RG DS Plus | Native guest, service handlers and Vulkan renderer | Larger panel buffers, available memory, touch ranges and the absence of motion sensors |
| Android to BananaOS on RG DS | Shared records, game logic and rendering commands | Process startup, DRM/KMS, input events, motion axes, audio output, paths and shutdown |
| New firmware | Game-specific interfaces | 32-bit process support, permissions, display assignments and driver capabilities |
| New game revision | 3DS architecture and service protocols | Image identity, patched instructions, region, text, file paths and pipeline coverage |
| Different title | Device interfaces and the division into two processes | CPU modes, scheduler assumptions, service requests, graphics state, DSP protocol and save semantics |

## Differences from a 3DS by design

### One guest core instead of two

The 3DS application runs on one core, and the game also starts threads on the second core. The
game passes processor id 1 for its sound-frame thread and 0 for a helper thread. In the port,
all guest threads run under the one guest lock and the one scheduler. Exactly one guest thread
executes at any moment.

| | 3DS | Port |
| --- | --- | --- |
| threads on the application core | one at a time, highest priority first | the same |
| a processor-1 thread | runs in parallel with the application core | waits for the guest lock like every other thread |
| preemption | only when a higher-priority thread is woken | only inside a kernel call or a service request |

The guest lock preserves the order of threads that share the 3DS application core.
It also prevents the sound thread on processor 1 from running in parallel with the main thread.
A slow file read on one guest thread can therefore delay the next audio block.

### No interrupt from outside the game's calls

A 3DS interrupt can wake a higher-priority thread at any instruction.
The guest changes threads at calls. It delivers scheduled VBlank and audio events when the scheduler reaches idle.

A loop without a call can prevent the next event. The movie thread for a Sheikah stone vision polls a state byte.
The loader changes the branch at `0x00494BE4` in USA Rev 1 to a [yield](04-native-execution.md#poll-yield).
When only polling threads remain ready, the clock can advance to the next event.
Another loop of this kind could hang the guest without a STOP line.

### Virtual time and real time

The [virtual clock](05-hle-kernel-and-services.md#the-virtual-clock) advances at calls and at idle.
The game sees 60 VBlank pairs per virtual second while the display events are active.
The app can delay the guest while it reads [frame records](08-boundary-and-app.md#the-boundary) or [audio blocks](07-audio.md#back-pressure).

A late picture or an empty audio ring can occur even when the virtual clock is correct.
The 60 FPS setting lets the guest omit intermediate pictures under load.
The same input and savestate can therefore produce different numbers of pictures in adaptive play.

### Short-vector floating point

ARMv6 VFP has a short-vector mode, set by the vector length in `FPSCR`. The Cortex-A55 lacks this mode on both handhelds. The game writes `FPSCR` at one site, and that
write sets vector length zero, flush-to-zero and default-NaN. A program that uses short vectors can produce incorrect results without a fault.
Check these modes before extending [native execution](04-native-execution.md) to another title.

## Game images, controls and saved state

The [importer](02-3ds-hardware.md#the-rom-container) accepts supported decrypted `.cci` and `.3ds` card images.
Encrypted files, `.cia` packages and `.cxi` files are outside this interface.
[USA Rev 1, EUR and JPN](01-overview.md#from-the-card-image-to-the-running-game) share a Vulkan pipeline catalogue.
The [D-pad boots hook](04-native-execution.md#the-boots-on-the-d-pad) requires USA Rev 1.

The RG DS Plus has no motion sensor. Keep the [input service](05-hle-kernel-and-services.md#hiduser)
active for the events the game requests. A thread can wait for an event even when the input values stay constant.

An [in-game save](05-hle-kernel-and-services.md#fsuser) consists of the files that the game commits together.
A process interruption during a background write can lose the newest change. The previous complete commit provides a recovery point.
A [savestate](08-boundary-and-app.md#savestates) also depends on the program image, guest implementation and state format.
Formats 3 and 4 lack the previous pose. Format 5 preserves it when one is available.
The first regular picture after a restore can therefore have no preceding pose for interpolation.

## Kernel and sound

- The [scheduler](05-hle-kernel-and-services.md#threads) has room for 16 guest threads, including the main thread.
  A busy loop that makes no calls can prevent all other guest threads from running.
- The [dispatcher](05-hle-kernel-and-services.md#the-dispatcher) knows the names of calls such as `UnmapMemoryBlock` and `Break`.
  Without a handler, reaching one of those calls stops execution. A named service can also lack specific commands or parameter combinations.
- The [mixer](07-audio.md#what-stops) handles effects that the game computes through the auxiliary buses.
  It rejects nonzero DSP effect blocks and ignores the undocumented front bypass bit. The port outputs stereo.

## Renderer gaps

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

## Firmware dependence

A firmware update can change the kernel, system libraries and access policies independently.
Establish that the installed app can start a 32-bit process, reserve the guest addresses, install the guest filter and exchange shared records.
A shell can have different permissions from the app. A launch failure caused by file access or policy needs a different diagnosis from an unsupported executable format.
BananaOS packages use the native guest only.

For each panel, check orientation and ownership from the [device interface](03-rg-ds.md#display-interfaces)
to the [Vulkan submission](12-vulkan.md#follow-one-submission).
A driver may support rendering while lacking a required presentation or synchronization feature.
For input, map the lower touch surface back to the displayed rectangle, including after a surface change.

## Scope of a compatibility claim

Importing an image establishes its identity. Reaching a scene establishes a path into it.
Entering the same scene from gameplay can require inventory, event flags or a return location that a direct entry lacks.
Trace a failure back through the preceding state changes before attributing it to the game or the port.

For device and revision coverage, see the [verification records](../experiments/11-limits-and-risks.md)
and [open points](../open-points.md).
