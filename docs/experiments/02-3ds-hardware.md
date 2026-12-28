# USA Rev 1 image analysis

[Experiment index](index.md) · [Technical reference](../architecture/02-3ds-hardware.md)

These measurements describe the decoded USA Rev 1 image. Use the product code and program hash
to identify the build before comparing offsets, instruction counts or file sizes.
The [card format reference](../architecture/02-3ds-hardware.md#the-rom-container) explains how to locate each structure.

## What the game code needs from the CPU

We counted the instructions that need special care over the whole `.text` of the game image
(USA, Rev 1, measured 2026-11-25):

| Instruction kind | Sites | Why it matters |
| --- | --- | --- |
| `svc N`, the kernel call | 326 (322 unconditional with 23 distinct numbers, 4 conditional) | The kernel of the RG DS reads `svc` differently. |
| `mrc p15, 0, Rt, c13, c0, 3`, the thread-register read | 221 (53 conditional) | The game finds its thread-local block through it. |
| CP15 barriers `mcr p15, 0, Rt, c7, c10, 4` or `5` | 61 (1 conditional) | ARMv6 barriers. Later CPUs trap them. |
| Writes to the floating-point control register `FPSCR` | 1 | It sets flush-to-zero and default-NaN, with vector length zero. |
| `SWP`, Thumb kernel calls | none | |

The single `FPSCR` write is important. VFPv2 has a short-vector mode (`FPSCR.LEN`). ARMv8 CPUs do
not support it. The game never asks for it, so native execution can give the same results.
[Native execution](../architecture/04-native-execution.md) explains what the port does with each kind.

## The kernel calls that the game makes

The scan of USA Rev 1 found 23 distinct kernel call numbers at 326 sites.
The table counts 322 unconditional sites. Four more are conditional, three for `CloseHandle` and one for `ExitProcess`.
A site in the image does not prove that the game reaches the call during play.
[Kernel and services](../architecture/05-hle-kernel-and-services.md#the-kernel-calls-of-the-game) lists the handlers.

| Number | Name | Unconditional sites | What it does |
| --- | --- | --- | --- |
| `0x01` | ControlMemory | 1 | Commits heap or linear-heap pages. |
| `0x03` | ExitProcess | 2 | Ends the process. |
| `0x08` | CreateThread | 1 | Makes a thread with a priority, an entry point, a stack top and a core. |
| `0x09` | ExitThread | 1 | Ends the calling thread. |
| `0x0A` | SleepThread | 14 | Sleeps for a time in nanoseconds. |
| `0x14` | ReleaseMutex | 21 | Releases a mutex. |
| `0x17` | CreateEvent | 1 | Makes an event with a reset type. |
| `0x18` | SignalEvent | 11 | Signals an event. |
| `0x19` | ClearEvent | 8 | Clears an event. |
| `0x1F` | MapMemoryBlock | 1 | Maps a shared memory block. |
| `0x20` | UnmapMemoryBlock | 1 | Unmaps it. |
| `0x21` | CreateAddressArbiter | 1 | Makes an address arbiter. This is the game's first kernel call. |
| `0x22` | ArbitrateAddress | 48 | Waits on, or wakes threads at, an address. |
| `0x23` | CloseHandle | 64 | Closes a handle. |
| `0x25` | WaitSynchronizationN | 1 | Waits for one or all of several handles, with a timeout. |
| `0x27` | DuplicateHandle | 1 | Makes a second handle for an object. |
| `0x28` | GetSystemTick | 36 | Reads the system clock. |
| `0x2D` | ConnectToPort | 1 | Opens a session to a named port. |
| `0x32` | SendSyncRequest | 104 | Sends a service request and waits for the reply. |
| `0x35` | GetProcessId | 1 | Reads a process number. |
| `0x38` | GetResourceLimit | 1 | Gets the resource-limit object of a process. |
| `0x3A` | GetResourceLimitCurrentValues | 1 | Reads current values from it. |
| `0x3C` | Break | 1 | Reports a fatal condition. |

The code has 21 sites for `ReleaseMutex` and none for `CreateMutex`. The handles come from service replies.
The game uses a single `WaitSynchronizationN` site in a shared wrapper. The scan found no `WaitSynchronization1`.

The first eleven calls in the initial host and device runs matched.
`0x21`, `0x38`, `0x3A`, `0x23`, `0x01`, `0x01`, `0x27`, `0x2D`, `0x32`, `0x32`, `0x08`.

The first `CreateThread` used priority `0x18` and processor ID −2.
The scan found 36 sites for `GetSystemTick`.
In our runs the game asked for no other service. `ptm`, `mic`, `ir`, `cam`, `soc`, `ssl`, `cecd`,
`boss`, `news`, `ac` and `am` were never seen.

## The ROM container

The importer accepts decrypted NCSD card images with a `.cci` or `.3ds` extension.
The port never handles keys. The [supported builds](../architecture/01-overview.md#from-the-card-image-to-the-running-game)
have separate product codes and program hashes. The layout, offsets and file counts below describe USA Rev 1.

```
NCSD  card image, 512 MiB (media size 0x100000 units of 0x200 bytes)
 +-- partition 0: NCCH  the game, at file offset 0x4000, 454.6 MiB
 |    +-- NCCH header        0x4000
 |    +-- exheader (0x400)   0x4200     code segments, stack size, flags, access rights
 |    +-- ExeFS              0x4C00     .code (compressed program), banner, icon, logo
 |    +-- RomFS              0x2FC800   451.6 MiB, the file tree of the game
 +-- partition 1: NCCH  the electronic manual, 0.5 MiB
 +-- partition 7: NCCH  a system update, 30.1 MiB
```

### NCSD

The NCSD header starts with a 0x100-byte signature. The magic `NCSD` is therefore at `0x100`, not at
0. The header holds a table of 8 partitions, each an offset and a size in media units of 0x200
bytes. The game is partition 0.

### NCCH

| NCCH offset | Field | Value |
| --- | --- | --- |
| `0x100` | magic | `NCCH` |
| `0x118` | program id | `0004000000033500` |
| `0x150` | product code | `CTR-P-AQEE` |
| `0x160` | sha256 of the exheader | |
| `0x180` | exheader size | `0x400` |
| `0x1A0` | ExeFS offset and size | 6 units, `0x17BE` units |
| `0x1B0` | RomFS offset and size | `0x17C4` units, `0x0E1CB8` units |

The exheader hash is also the import gate. `sha256` of the bytes `0x4200`–`0x45FF` must equal the
32 bytes at header `+0x160`. A dump that is still encrypted fails this test.

### ExeFS

The ExeFS has a 0x200-byte header with 10 entries. Each entry is a name of 8 bytes, then an offset
and a size. The name comes first. A parser that expects the offset first reads every name one slot
off. The file hashes in the header are in reverse order: the hash at `+0x1E0` belongs to the first
file.

| File | Size |
| --- | --- |
| `.code` | 2 784 928 bytes, compressed |
| `banner` | 303 392 bytes |
| `icon` | 14 016 bytes |
| `logo` | 8 192 bytes |

### The compressed `.code`

The `.code` file is compressed with LZrev, a reverse LZSS scheme. The decoder reads it from the end
towards the start. The parameters are in a footer, not a header. Bit 0 of the exheader byte at
`+0x0D` is the documented "compressed `.code`" flag, and it is set in this dump.

`romtool` decodes it in these steps:

1. `romtool decode` reads the flag, undoes the LZrev compression and writes the program image,
   4 567 040 bytes.
2. It checks that this size equals the page-aligned span of the three code segments in the
   exheader. It does, exactly.
3. `romtool payload` checks that the result looks like ARM code. 72.98 % of the words have the
   condition "always", and there are 8881 function prologues. The gate is at least 60 % and at
   least 1000 prologues per MiB.
4. `romtool elf` wraps the image in an ELF32 ARM file, `code.elf`. It has one `PT_LOAD` per
   exheader segment at its real address, and a `PT_GNU_STACK` that carries the stack size,
   0x4000 bytes.

`code.elf` is the game image. The guest process reads nothing else for code.

**The lesson.** For one day we measured the stored `.code` and concluded that it was not ARM code.
Every test ran on the compressed bytes, so every result was true about the wrong object. We read
the field at `+0x008` as a block of bytes and took the compressed flag as clear. The documented
field is the single byte at `+0x0D`, and it said the opposite. Now `romtool payload` refuses to
measure a `.code` that the exheader marks as compressed without decoding it first.

### RomFS

The RomFS holds the game's files: models, textures, sound and text. Its header (`IVFC`) is at
`0x2FC800`. The file tree starts at RomFS `+0x1000`, the level-3 area. The level-3 offset in the
IVFC header does not point there; it describes hash data.

The level-3 area has a header and four tables, then the file data:

| Table | Offset from RomFS `+0x1000` | Size |
| --- | --- | --- |
| Header | `0x0` | `0x28` |
| Directory hash table | `0x28` | `0xD4` |
| Directory metadata | `0xFC` | `0x794` |
| File hash table | `0x890` | `0x1E74` |
| File metadata | `0x2704` | `0x20DE4` |
| File data | `0x234F0` | 469 667 584 bytes |

Names are UTF-16LE with a 32-bit length in bytes. A file entry holds its directory, its next
sibling, a 64-bit data offset at `+0x08` and a 64-bit size at `+0x10`. `romtool tree` walks the tree
from the root: 50 directories, 1944 files, all reachable, no cycles.

An IVFC hash tree with three levels covers the data. `romtool verif` checks all
114 701 + 897 + 8 block hashes. The last block of each level is hashed padded to 4096 bytes, not
cut to its real length.

The top of the tree:

| Path | Content |
| --- | --- |
| `/` | 8 directories and 2 files: `CmbVShader.shbin`, `profile.shbin` |
| `/actor` | 348 files, and `/actor/keep` |
| `/scene` | 830 files, for example `bdan.zar` and `bdan_0_info.zsi` |
| `/menu` | 5 files, 10 language directories, and a map directory per dungeon |
| `/message` | 7 files and `/message/us` |
| `/misc` | 32 files, `/misc/hint` with the hint movies, and per-language text |
| `/sound` | 2 files and `/sound/stream` (`.bcstm` streams) |
| `/kankyo`, `/ending` | 6 files and 1 file |

By file type: 724 `.zsi`, 576 `.ctxb` (one texture each), 461 `.zar` (archives), 136 `.moflex`
(Mobiclip video), and 2 `.shbin`. `romtool romfs-range` prints the byte range of the level-3 area,
`0x2fd800:0x1c00c3f0`. BananaOS passes the range in the original file to `--romfs`.
The Android importer copies the range to `romfs.bin`. See [Boundary and app](../architecture/08-boundary-and-app.md).

## Related material

- [Program layout and import checks](../rom-layout.md)
- [Call traces](../hle-services.md)
- [Instruction rewrite counts](04-native-execution.md)
