# Nintendo 3DS hardware and program format

[Porting wiki](README.md) · [Game image analysis](../rom-layout.md#usa-rev-1-image-analysis)

The game runs on the ARM11 application processor and communicates with the rest of the 3DS through kernel calls,
service requests and shared memory. The port must reproduce the parts of each interface that the game uses.

| 3DS interface | What crosses it | Implementation in the port |
| --- | --- | --- |
| [CPU](#the-cpu) and [memory](#the-user-address-space) | Instructions and pointers | [Native guest](04-native-execution.md) |
| [Kernel](#the-kernel) and [services](#services) | Call numbers, registers, handles and messages | [High-level emulation](05-hle-kernel-and-services.md) |
| [PICA200](#the-pica200-gpu) | Commands and referenced buffers | [Graphics](06-graphics.md) |
| [DSP](#the-dsp) | Voice settings, samples and events | [Sound](07-audio.md) |
| [Card image](#the-rom-container) | Program segments and files | [Importer](../../romtool/src/romtool.cpp) and [file service](05-hle-kernel-and-services.md#fsuser) |

## The CPU

The 3DS application processor is an ARM11 MPCore. The original 3DS has two cores at about
268 MHz, each with a VFPv2 floating-point unit. The instruction set is ARMv6K. The console also
has an ARM9 at about 134 MHz. The game code runs only on the ARM11, so the port has no ARM9 part.

| Item | Value | Source |
| --- | --- | --- |
| Cores (original 3DS) | 2x ARM11 MPCore, 2x VFPv2 | `Hardware - 3dbrew` |
| Clock | 268 111 856 Hz, exactly twice the ARM9 clock | `Hardware - 3dbrew` |
| Instruction set | ARMv6K, ARM and Thumb | [Native execution](04-native-execution.md) |
| Byte order | little-endian | [Native execution](04-native-execution.md) |
| Main memory (FCRAM) | 2x 64 MB on the original 3DS | `Hardware - 3dbrew` |

### Application core and system core

Core 0 is the application core. Core 1 is the system core: the operating system uses it, and an
application gets only a share of its time. A thread is placed on a core by the `processorid`
argument of `CreateThread`. The value -2 means "the default core of the process", which is core 0
for an application.

The game creates most threads with -2. It also creates one thread on core 1 (its sound thread) and
one on core 0 (a helper). On a 3DS, the core-1 thread runs in parallel with the others. The port
runs all game threads under one guest lock, so it has exactly one guest core.
[Kernel and services](05-hle-kernel-and-services.md) explains this choice and its limit.

### What the game code needs from the CPU

| Instruction or mode | Compatibility requirement |
| --- | --- |
| `svc N` | Dispatch a 3DS call using the immediate operand. Linux uses another calling convention. |
| `mrc p15, 0, Rt, c13, c0, 3` | Supply the address of the current thread's 3DS local storage. |
| CP15 barriers | Preserve ordering when replacing an ARM11 barrier with an ARMv7 barrier. |
| `FPSCR` | Preserve floating-point flags and modes. The Cortex-A55 lacks VFPv2 short-vector mode. |

The ARM11 can execute ARM and Thumb code. Okarina's native loader scans ARM words.
The [instruction rewrites](04-native-execution.md#rewritten-instructions) depend on the target program's instruction set.

## The user address space

The 3DS uses fixed virtual addresses for system regions. The program header supplies the segment sizes and stack size.
The table shows how Okarina maps these regions. The image and stack ranges use USA Rev 1 as an example.
Each range excludes its upper endpoint. The stack occupies the top of the heap address range.

| Range | What | Notes |
| --- | --- | --- |
| `0x00100000`–`0x005C8000` | The game image: `.text` (read, execute), `.rodata` (read), `.data` and bss (read, write) | `.text` is 0x3C99A8 bytes, bss is 0x6C3E8 bytes. |
| `0x08000000`–`0x10000000` | Heap, committed by the game with `ControlMemory` | Read-only or read-write, as the game asks. |
| `0x0FFFC000`–`0x10000000` | Main-thread stack, 0x4000 bytes | It ends at `0x10000000`. The size comes from the exheader. |
| `0x10000000`–`0x14000000` | Shared memory blocks | GSP's block (0x1000 bytes) and HID's block (0x1000 bytes, read-only for the game). |
| `0x14000000`–`0x1C000000` | Linear heap | Committed with `ControlMemory` and the linear flag. The GPU reads it. |
| `0x1F000000`–`0x1F600000` | VRAM, 0x600000 bytes (6 MB) | Read-only for the game. The guest writes VRAM through GSP. |
| `0x1FF00000`–`0x1FF80000` | DSP memory, 0x80000 bytes | Shared between the game and the DSP. |
| `0x1FF80000` | Configuration memory, one page, read-only | Kernel and system values. |
| `0x1FF81000` | Shared page, one page, read-only | The date and time (`DATETIME_0` at `+0x20`), and more. |
| `0x1FF82000` | Thread-local blocks, 0x200 bytes per thread | Eight blocks per page. The service-request buffer is at `+0x80`. |

The game image must load at `0x00100000`. The documentation says that this is the rule for a
program whose exheader does not set the "special memory" flag. The entry point is also
`0x00100000`, the start of `.text`.

The following fields reside in each thread-local block.

| Offset | Size | Content |
| --- | --- | --- |
| `0x00` | `0x40` | Free for the application |
| `0x40` | `0x0C` | Exception handler fields |
| `0x80` | `0x100` | The service request and its reply |
| `0x180` | `0x80` | 16 static buffer descriptors and pointers |

## The kernel

The 3DS kernel is a small real-time kernel. An application talks to it only through the `svc`
instruction. The number `N` in `svc N` selects the kernel call. The arguments are in `r0` to `r5`.
For calls that return a result code, `r0` holds that code. Zero means success. A set bit 31 means failure.
Some calls return data directly. For example, `GetSystemTick` returns a 64-bit tick count in `r0` and `r1`.

### Handles

The game names each kernel object with a 32-bit handle. The objects are threads, events, mutexes,
semaphores, address arbiters, sessions, memory blocks and resource limits. Two values are aliases that the
kernel understands. `0xFFFF8001` is the current process, and `0xFFFF8000` is the current thread.
The game passes exactly these two values to `GetResourceLimit` and `DuplicateHandle`. The result
code for a closed handle, or a handle of the wrong kind, is `0xD8E007F7`.

### The kernel calls that the game makes

Kernel calls create objects, allocate memory, coordinate threads and send service requests.
A call's register layout depends on its number. [The handler table](05-hle-kernel-and-services.md#the-kernel-calls-of-the-game)
gives the inputs, outputs and limits for this game.

### Threads and the scheduler

The scheduler of the application core follows one rule. The thread that runs is always the
highest-priority thread that can run. A thread stops running only when it waits, or when a
higher-priority thread wakes up. There is no time slicing: a thread in an endless loop blocks
every thread of equal or lower priority on the same core.

| Item | Value |
| --- | --- |
| Priority range for applications | `0x18` to `0x3F`. A lower number is a higher priority. |
| Main thread priority | `0x30` (the documentation says "seems to be") |
| Ways to yield | wait on an event, mutex or arbiter, sleep, or wait for a service reply |

Okarina serializes the guest threads. A thread can yield in a handler or give way to a thread with higher priority.
This removes the original overlap with processor 1.
[Kernel and services](05-hle-kernel-and-services.md) describes the thread model.

### The address arbiter

`ArbitrateAddress` is the base of the game's own locks. It works on a word in the game's memory.
The type argument selects what it does:

| Type | Action |
| --- | --- |
| 0 | Signal: wake up to `value` threads that wait on the address, highest priority first. A negative value wakes all. |
| 1 | Wait while the word is less than `value`. |
| 2 | Decrement the word, then wait while it is less than `value`. |
| 3, 4 | As 1 and 2, with a timeout. |

## Services

Most of the 3DS operating system is not in the kernel. It is in system programs called services.
The game reaches a service in three steps:

1. Call `ConnectToPort("srv:")` to get a session to the service manager.
2. Send the service manager a `GetServiceHandle` request with the service name. The reply holds a
   session handle for that service.
3. Write each request into the thread-local block at `+0x80`, then call `SendSyncRequest` with the
   session handle.

The reply overwrites the request in the same buffer before `SendSyncRequest` returns. By
convention, the second word of the reply is the result code.

Each request starts with a header word:

| Bits | Content |
| --- | --- |
| 16–31 | Command number |
| 6–11 | Number of normal parameters (whole words) |
| 0–5 | Size in words of the translate parameters (handles and buffers the kernel moves) |

For example, `0x00010040` to `APT:U` is command 1 with one normal parameter.

### The services that the game uses

| Service | What the game uses it for |
| --- | --- |
| `srv:` | The service manager: register the client, get service handles, enable notifications. |
| `APT:U` | The application's life: start-up, a lock handle, HOME button, sleep, parameters between applets. |
| `fs:USER` | Files: read the RomFS, open the save data archive, read, write, delete and commit save files. |
| `gsp::Gpu` | The GPU: rights, the interrupt relay queue, the GX command queue, cache flushes, VRAM saves for HOME. |
| `dsp::DSP` | Sound: load the DSP component, pipes, semaphores, the event that the DSP signals. |
| `cfg:u` | Console settings: three configuration blocks and the region. |
| `hid:USER` | Input: buttons, circle pad, touch, accelerometer and gyroscope, through a shared memory block. |
| `ndm:u` | The game sends one request, `SuspendScheduler`, and nothing else. |
| `y2r:u` | YUV to RGB conversion: used for the movie at a Sheikah stone and on the wake-up from HOME. |
| `err:f` | A port, not a service: the game connects to it only to report a fatal error. |

Some services use shared memory as a second channel. `gsp::Gpu` and `hid:USER` each give the game
a memory block of 0x1000 bytes. The game maps it with `MapMemoryBlock` into the range
`0x10000000`–`0x14000000`. A service request then only says "look at the block".

## The PICA200 GPU

The PICA200 is the GPU of the 3DS. It runs at 268 MHz and has 6 MB of VRAM inside the system chip.
It can also read main memory, for example the linear heap.
This section is an overview. [Graphics](06-graphics.md) has the detail.

### Command lists and GX commands

The game does not write GPU registers directly. It builds a command list: a list of PICA200
register writes in memory. It then asks the `gsp::Gpu` service to run it.

The request goes through the GX command queue in GSP's shared block. The queue is at
`+0x800 + clientID * 0x200`, with a header and up to 15 commands of 8 words each. After the game
adds a command, it sends the request `TriggerCmdReqQueue`.

| GX command | Name | What it does |
| --- | --- | --- |
| 0 | RequestDMA | Copies memory, for example from the linear heap into VRAM. |
| 1 | ProcessCommandList | Runs a command list. |
| 2 | MemoryFill | Fills one or two buffers with a value. |
| 3 | DisplayTransfer | Copies a rendered buffer, with format change and scaling, for example to a screen buffer. |
| 4 | TextureCopy | Copies memory with gaps, for textures. |
| 5 | FlushCacheRegions | Flushes CPU cache lines so the GPU sees the data. |

When the GPU finishes work, GSP writes an interrupt number into the interrupt queue in its shared
block. GSP then signals the event that the game registered with `RegisterInterruptRelayQueue`.

| Interrupt | Name | Cause |
| --- | --- | --- |
| 0, 1 | PSC0, PSC1 | The two memory-fill units finished. |
| 2, 3 | PDC0, PDC1 | VBlank of the top screen and of the bottom screen. |
| 4 | PPF | The memory-copy unit (DisplayTransfer, TextureCopy) finished. |
| 5 | P3D | The end of a command list. |
| 6 | DMA | A DMA copy finished. |

### What the GPU does

| Stage | Short description |
| --- | --- |
| Vertex fetch | Reads vertex attributes from memory in fixed-point and float formats. |
| Vertex shader | A programmable unit. Its programs are PICA200 shader binaries (`.shbin`, `DVLB` header). |
| Geometry shader | A second programmable unit. A geometry shader can process the output of the vertex stage. |
| Texture units | Three units for images, in many formats, ETC1 and ETC1A4 among them. A fourth unit makes procedural textures. |
| Fragment lighting | Per-pixel lighting with lookup tables. |
| Combiner | Six stages that mix colours from textures, lighting and vertex colour. |
| Per-fragment tests | Fog, alpha test, stencil, depth and blending. |

The game uploads its vertex shader programs at run time. The renderer translates the uploaded
program, not the files in the RomFS.

### The screens

| Screen | Size used by the game | Notes |
| --- | --- | --- |
| Top screen | 400x240 | The panel is 800x240: 400 pixels per eye for the stereoscopic view. |
| Bottom screen | 320x240 | It has a resistive touch layer. |

A refresh starts with a VBlank, 60 times a second.

## The DSP

The DSP is a CEVA TeakLite at 134 MHz. It mixes 24 channels at 32 728 samples per second. The DSP
runs its own firmware, which the game loads through `dsp::DSP` with `LoadComponent`.

The game talks to the DSP through DSP memory at `0x1FF00000` and through pipes. The game's own
sound library writes voice settings and sample buffer addresses into structures there. The DSP
reads them, mixes one audio frame of 160 samples, and writes its status back. It then signals the
event that the game registered.

| Item | Value |
| --- | --- |
| Sample rate | 32 728 Hz |
| Audio frame | 160 samples, so 204.55 audio frames per second |
| Audio frame in ticks | About 1,310,740 ticks of the system clock |
| Channels | 24 |
| DSP memory | `0x1FF00000`, 0x80000 bytes |

The port never runs the DSP firmware. [Sound](07-audio.md) explains how our code does its work.

## Time

The system clock counts ticks at the CPU clock rate: 268 111 856 ticks in one second.
`GetSystemTick` returns the tick count as a 64-bit value in `r0` and `r1`, with no result code.

`SleepThread` and the timeouts of the wait calls take nanoseconds. The port converts nanoseconds
to ticks with the same rate (`runtime/hle/threads.cpp`, `kTicksPerSecond`).

The shared page at `0x1FF81000` holds the date and time. `DATETIME_0` contains milliseconds since
1 January 1900 and the tick count at its last update.

## The ROM container

The import path starts with a decrypted `.cci` or `.3ds` card image.
Okarina uses the application partition. The electronic manual and system update partitions are separate.

```text
NCSD card image
└── NCCH application partition
    ├── Extended header   → segment addresses, sizes, stack and compression flag
    ├── ExeFS             → .code → decoded ARM program → code.elf
    └── RomFS             → directories and file data → fs:USER
```

### NCSD

The NCSD header has a 0x100-byte signature followed by the `NCSD` identifier.
Each of the eight partition entries gives an offset and a length in media units.
For the supported card images one media unit is 0x200 bytes. Locate partition 0 from that table.
Check that the partition fits inside the file before reading any of its contents.

### NCCH

Read the partition header relative to the start of the partition. The following offsets are in bytes.

| Header offset | Field |
| --- | --- |
| `0x100` | `NCCH` identifier |
| `0x118` | Program ID |
| `0x150` | Product code |
| `0x160` | SHA-256 digest of the extended header |
| `0x180` | Extended header size |
| `0x1A0` | ExeFS offset and size in media units |
| `0x1B0` | RomFS offset and size in media units |

Check the digest of the extended header before using its fields.
Identify the [game build](README.md#from-the-card-image-to-the-running-game) before applying any title-specific address.
The importer requires decrypted input.

### ExeFS

The ExeFS header occupies 0x200 bytes. Each of its ten entries starts with an eight-byte name, then an offset and a length.
File offsets are relative to the area after the header. The hash entries run in reverse order.
For example, the digest at header offset `0x1E0` belongs to the first file.

### The compressed `.code`

Bit 0 of the extended header byte at `+0x0D` indicates compression.
For a compressed program, the LZrev decoder reads its parameters from the footer and works backwards.
Interpret instructions only after decompression.

The extended header supplies the addresses and page counts for code, read-only data and writable data.
Check the decoded size against the page-aligned segment layout.
The importer creates an ARM ELF32 image with a `PT_LOAD` header per segment.
The `PT_GNU_STACK` header carries the stack size. [The loader](04-native-execution.md#loading-the-game-image)
uses these headers to set up the guest process.

### RomFS

RomFS contains the models, textures, sounds and text. Its IVFC header describes the integrity tree.
For the supported images the level-3 file system begins at RomFS offset `0x1000`.
Use the level-3 directory and file tables to resolve a path.

A name has a length in bytes followed by UTF-16LE data.
A file entry includes its parent directory and sibling link. Two 64-bit fields at `+0x08` and `+0x10` give the file data offset and size.
Check the complete range before reading it. Keep directory offsets, offsets within file data and absolute card offsets distinct.

BananaOS passes the original file range to the guest. The standalone Android importer copies the range to `romfs.bin`.
Both supply the same file system to the game. [The file service](05-hle-kernel-and-services.md#fsuser)
reads individual ranges on demand.

## Sources

- 3dbrew [Hardware](https://www.3dbrew.org/wiki/Hardware): ARM11 cores, clock 268 111 856 Hz, VFPv2, VRAM 6 MB, screen sizes, DSP clock and 32728 Hz
- 3dbrew [Memory layout](https://www.3dbrew.org/wiki/Memory_layout): the user regions, the load address `0x00100000`, the stack at `0x10000000`
- 3dbrew [Thread Local Storage](https://www.3dbrew.org/wiki/Thread_Local_Storage): the thread-local block layout, the request buffer at `+0x80`
- 3dbrew [Multi-threading](https://www.3dbrew.org/wiki/Multi-threading): scheduler rule, priorities, `processorid`, arbiter types, core use
- 3dbrew [SVC](https://www.3dbrew.org/wiki/SVC): kernel call names, handle aliases, `GetSystemTick`
- 3dbrew [IPC](https://www.3dbrew.org/wiki/IPC), 3dbrew [Services](https://www.3dbrew.org/wiki/Services): ports, `srv:`, `GetServiceHandle`, header word bits
- 3dbrew [GSP Shared Memory](https://www.3dbrew.org/wiki/GSP_Shared_Memory): interrupt queue, GX command queue, GX commands
- GBATEK "3DS GPU" ([problemkaputt.de/gbatek.htm](https://problemkaputt.de/gbatek.htm)): PICA200 memory map, combiner stages, shader units
- 3dbrew [DSP Services](https://www.3dbrew.org/wiki/DSP_Services): `dsp::DSP` commands
- 3dbrew [Configuration Memory](https://www.3dbrew.org/wiki/Configuration_Memory): `DATETIME_0` in the shared page

- [Saved public documentation](../reference/SOURCES.md)
- [Memory layout constants](../../runtime/guest/guest.h), [guest clock](../../runtime/hle/threads.cpp) and [ROM format notes](../rom-layout.md)
