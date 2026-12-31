# Choosing an execution model

[Experiment index](index.md) · [Technical reference](../architecture/01-overview.md)

These notes record the initial decision to run the game directly on the RG DS.
The instruction counts apply to the decoded USA Rev 1 image. The build references describe the code at the time of each observation.

## History: from a recompiler to native execution

We first planned a static recompiler. It was to translate the ARM11 code into C and compile the C
for ARM64. The first phase built instruction decoders, a block-recovery tool (`romtool cfg`) and
an oracle harness. Its gate asked for 10 000 generated blocks that match QEMU. When we stopped,
it had generated none.

On 2026-11-25 a spike asked a cheaper question: can the device run the code as it is? The kernel
configuration showed `CONFIG_COMPAT=y`. A 16 KiB test program in hand-written assembly, loaded at
`0x00100000`, gave results identical to `qemu-arm -cpu arm11mpcore` on every CPU word. That spike
also showed that all 3DS regions map at their own addresses, and that a `svc` can be caught.

The test ran from a root shell. A second spike, on the same day, started the same program from an
installed, unprivileged app. It also exchanged 2000 requests with the app through a shared file.
Both spikes ended with "keep".

These tests established that the RG DS could run the game code directly.
The static recompiler and `romtool cfg` left the tree on 2026-12-13. Commit `5a2bb03` contains the old tools.
The current [64-bit guest](04-native-execution.md#the-64-bit-guest-translated-code) translates code at run time on the RG DDS.

The [shared memory trial](08-boundary-and-app.md#what-a-crossing-costs) measured about 65 µs per one-way handover on 2026-11-26.
The [Android process checks](08-boundary-and-app.md#starting-the-guest-process) explain why the empty 32-bit ABI lists on 2026-12-17 could not identify which device could run the native guest.

## How much of the game code we change

On 2026-11-25 the USA Rev 1 code segment (`.text`) measured `0x3C99A8` bytes, or 992,874 ARM words.
The native loader found 608 words for the three instruction rewrites.

| Instruction | Words | Reason for the change |
| --- | --- | --- |
| Kernel call `svc N` | 326, including 4 conditional | Linux would use the call number in `r7`. A stub sends the request to the 3DS handler. |
| Thread-register read | 221, including 53 conditional | A stub supplies the game's thread-local address. The host C library owns the hardware register. |
| CP15 barrier | 61, including 1 conditional | The CPU can execute `DSB` or `DMB` directly. The old instruction would trap into the kernel. |

The loader leaves 1,261 words that resemble a conditional `svc 0` unchanged. They include floating-point constants.
[Native execution](../architecture/04-native-execution.md) describes the tests and the stubs at `0x01000000`.

Title patches are a separate step. The early count of 612 includes the 608 rewrites, one yield in the movie loop and three camera words.
The total depends on the build and settings. The 64-bit translator handles the three instruction classes during translation.
Both guests apply the relevant title patches.

## Versions and measurements

Okarina RGDS v0.1.0 is the first public release. The v0.0.x tags in the test records identify internal builds.
The v0.0.6 test packages used Vulkan. The default frame rate was 60 FPS.
The source tree at `9ea6fe0` also included
[BananaOS update checks](08-boundary-and-app.md#bananaos-launcher-updates) and a
[fix for the circular door wipe](04-native-execution.md#picture-in-between-lever).

The dated tests identify the build, route and settings where available.
Some build identifiers in the original logs have no matching commit in this repository.
Use the linked measurements to identify those runs.

## Related investigations

- [Firmware, native execution and process startup](03-rg-ds.md)
- [Image layout and call sites](02-3ds-hardware.md)
- [Instruction rewrites and the translated guest](04-native-execution.md)
