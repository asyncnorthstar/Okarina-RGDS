# ROM layout and image analysis

[Experiment index](experiments/index.md) · [3DS hardware](architecture/02-3ds-hardware.md) · [Supported builds](architecture/README.md#from-the-card-image-to-the-running-game)

| Task | Section |
| --- | --- |
| Identify a dump | [Regions](#regions) and [USA Rev 1 image analysis](#usa-rev-1-image-analysis) |
| Check the decoded program | [CPU instructions](#what-the-game-code-needs-from-the-cpu) and [kernel calls](#the-kernel-calls-that-the-game-makes) |
| Locate a partition or a file | [NCSD](#ncsd), [NCCH](#ncch), [ExeFS](#exefs) and [RomFS](#romfs) |
| Inspect the executable | [Decompression](#the-compressed-code) and [function seeds](#function-seeds-in-the-analysis-elf) |
| Verify or import an image | [Tooling rules](#tooling-rules) |

## USA Rev 1 image analysis

These measurements apply to the following card image unless a comparison names another build.
Check the product code and program hash before comparing offsets, instruction counts or file sizes.

| Field | Value |
| --- | --- |
| Image | `Legend of Zelda, The - Ocarina of Time 3D (USA) (En,Fr,Es) (Rev 1).cci` |
| Size | 536 870 912 bytes (512 MiB, padded to the media size) |
| Image SHA-256 | `a12d30e6c2c2e81618ac595ead12d02abe59b0725e1ef788cf74cf02091554cb` |

### What the game code needs from the CPU

The scan on 2026-11-25 covered the entire decoded `.text` segment.

| Instruction kind | Sites | Why it matters |
| --- | --- | --- |
| `svc N`, the kernel call | 326 (322 unconditional with 23 distinct numbers, 4 conditional) | The kernel of the RG DS reads `svc` differently. |
| `mrc p15, 0, Rt, c13, c0, 3`, the thread-register read | 221 (53 conditional) | The game finds its thread-local block through it. |
| CP15 barriers `mcr p15, 0, Rt, c7, c10, 4` or `5` | 61 (1 conditional) | ARMv6 barriers. Later CPUs trap them. |
| Writes to the floating-point control register `FPSCR` | 1 | It sets flush-to-zero and default-NaN, with vector length zero. |
| `SWP`, Thumb kernel calls | none | |

ARMv8 CPUs lack the VFPv2 short-vector mode. The game leaves `FPSCR.LEN` at zero.
See the [instruction rewrites](architecture/04-native-execution.md#rewritten-instructions)
and [native instruction counts](experiments/04-native-execution.md#native-instruction-counts).

### The kernel calls that the game makes

The [call-site table](hle-services.md#the-kernel-calls-of-the-game) lists the 322 unconditional sites by call number
with register evidence. Three more `CloseHandle` calls and one `ExitProcess` are conditional.
The [handler table](architecture/05-hle-kernel-and-services.md#the-kernel-calls-of-the-game)
describes the implementation of each call. A site in the image does not establish that the game reaches it.

The scan found 21 `ReleaseMutex` sites and no `CreateMutex` site. The game obtains mutex handles
from service replies. It uses a single `WaitSynchronizationN` wrapper and has no `WaitSynchronization1` site.
The first eleven calls matched on the host and the device. The [startup trace](hle-services.md#first-calls-during-startup)
records the sequence and the first thread's priority (`0x18`) and processor ID (−2).
Those runs showed no requests to `ptm`, `mic`, `ir`, `cam`, `soc`, `ssl`, `cecd`,
`boss`, `news`, `ac` or `am`.

## The ROM container

The importer accepts decrypted NCSD card images with a `.cci` or `.3ds` extension.
The port never handles keys. All multi-byte fields are little-endian. NCSD offsets and
sizes use media units of 0x200 bytes. The [format reference](architecture/02-3ds-hardware.md#the-rom-container)
describes how to locate each structure.

### NCSD

The NCSD header starts at file offset `0x000`. The first 0x100 bytes contain the signature.

| Offset | Field | This dump |
| --- | --- | --- |
| 0x100 | magic `NCSD` | ok |
| 0x104 | media size (units) | `0x00100000` -> 512 MiB |
| 0x108 | media id | `0004000000033500` (the little-endian value `romtool verif` prints; the same as the program id below) |
| 0x110 | partition fs type | 0 |
| 0x118 | partition crypt type | 0 |
| 0x120 | partition table, 8 x {offset u32, size u32} | see below |

| Partition | Offset (units) | Size (units) | Bytes | Use |
| --- | --- | --- | --- | --- |
| 0 | `0x20` | `0x0E347C` | 454.6 MiB @ 0x4000 | game NCCH |
| 1 | `0x0E349C` | `0x0410` | 0.5 MiB | manual NCCH |
| 7 | `0x0E38AC` | `0xF0E9` | 30.1 MiB | update partition |

A second card image (Europe, `CTR-P-AQEP`) confirmed the field offsets and media size
`0x00100000`. Its game partition starts at `0x4000` (460.0 MiB), the manual at
`0x1CC0B800` (1.2 MiB) and the update at `0x1CD43800` (33.9 MiB).

### NCCH

The game partition starts at file offset `0x4000`. The exheader starts at `0x4200`
and describes the code segments, stack size, flags and access rights.

| Offset | Field | Value |
| --- | --- | --- |
| 0x100 | magic | `NCCH` |
| 0x104 | content size (units) | `0x0E347C` |
| 0x108 | partition id | `0035030000000400` |
| 0x110 | maker code / version | `01` / `0x0002` |
| 0x114 | reserved (0) | — |
| 0x118 | program id | `0004000000033500` |
| 0x150 | product code | `CTR-P-AQEE` |
| 0x160 | exheader sha256 | — |
| 0x180 | exheader size | `0x400` |
| 0x190 | plain region | off 5 units, size 1 unit |
| 0x1A0 | ExeFS | off 6 units, size `0x17BE`, hash 1 unit |
| 0x1B0 | RomFS | off `0x17C4` units, size `0x0E1CB8` units |
| 0x1C0 | ExeFS superblock hash | — |
| 0x1E0 | RomFS superblock hash | — |

#### Decryption check

The importer compares the SHA-256 digest of bytes `0x4200`–`0x45FF`
with the 32 bytes at NCCH offset `0x160`. The two match in this image. Encrypted images fail this check.

### ExeFS

The header at file offset `0x4C00` has 10 entries of the form
`{ char name[8], offset u32, size u32 }`. Reading the offset first shifts every name
by one slot. File data starts at header offset `0x200`.

| File | Offset in data | Size | Notes |
| --- | --- | --- | --- |
| `.code` | 0x000000 | **2 784 928 B** (2.66 MiB) | SHA-256 `53d792af…`. [LZrev decompression](#the-compressed-code) produces 4 567 040 B. |
| `banner` | 0x2A8000 | 303 392 B | CBMD |
| `icon` | 0x2F2200 | 14 016 B | |
| `logo` | 0x2F5A00 | 8 192 B | |

The ExeFS extent is 6 078 media units = 3 111 936 B, of which the first 0x200 is
the header: the **data area is 3 111 424 B** and the four files above fill
3 110 528 B of it. Nothing else fits in there.

The header also stores a sha256 per file, and GBATEK's ExeFS page fixes the
layout: *"File hashes are stored in reverse order, i.e. the hash at offset 0x1E0
corresponds to the first ExeFS section."* So entry `i` owns `0x200 - 32*(i+1)` —
`.code`'s hash sits at header +0x1E0, i.e. **file offset 0x4DE0**. `romtool verif`
now checks all of them (4/4 match on this dump), which is what makes "the bytes
we extracted are Nintendo's" a fact rather than an assumption.

The decoded program starts with the ARM `.text` segment, followed by `.rodata` and `.data`.
Use the decoded image for analysis.

### The compressed `.code`

The stored `.code` (2 784 928 B) is compressed. ExHeader+`0x0D` bit 0 is the documented
"compressed `.code`" flag and it is set on this dump; the scheme is GBATEK's "LZrev - Reverse
Decompression", a reverse LZSS read from the high end down, whose header is a footer.
`romtool decode` undoes it and `romtool elf` wraps the result. One command shows the numbers:

```
build/romtool payload <rom.cci>
  exheader flag  .code compressed (ExHeader+0x0D bit 0 set) -> LZrev decoded
  .code decoded  4567040 B (4.36 MiB)
  decoded vs exheader page-aligned span 4567040 B: exact match (+0 B)
  ok    words with cond == 0xE             72.98 % (uniform random 6.25 %)
  ok    STMDB sp!,{...,lr} prologues       8881 (2039 per MiB)
VERDICT: .code looks like an ARM program image
```

It exits 1 when the decoded `.code` is not a program image (gate: AL at least 60 %, at least
1000 prologues per MiB), so a dump that is not fine is refused by name.

Before 2026-11-25 we measured the compressed bytes because we had read the field at
`+0x008` as a block and missed the flag at `+0x0D`. The measurements described the stored
payload. `romtool payload` now decodes compressed programs before measuring them.

**Same-build containers agree byte for byte (2026-11-25).** A third container, an
NCSD card image of the EUR build, holds a `.code` identical to the decrypted EUR
`.cia`'s: 2 784 916 B, `fe5830b1b147…`, and `banner`/`logo` identical as well.
The two ExeFS regions differ in 36 bytes, and **none of them are in `.code`**: 32
at `0x1A0` — which is the hash slot of entry 2 under the reverse-order rule, i.e.
the hash of `icon` — and 4 inside `icon` itself, at `icon+0x2018`, the SMDH
region-lockout field. The icon hash slot differs *because* the icon differs; that
is a consistent container, not a spurious difference. The pair also differs in one
exheader bit (`+0x0D`, xor `0x02`, SD application) and in the two derived NCCH
header hashes, so the two are not untouched copies of one dump.

**Do not conclude that a hash slot for a nonexistent entry is free space.** The
ExeFS superblock hash covers bytes `0..0x1FF`, slots included, so rewriting one
without rehashing makes `verif` fail. Compare per-file data and per-file hashes,
never the raw ExeFS blob as a unit.

So the encoding is deterministic and container-independent: the decoder needs no key and no
per-container state.

## Function seeds in the analysis ELF

For this image, `romtool elf` writes an ELF32 ARM file with a `PT_LOAD` header for
each of the three segments at its address in the exheader. The `PT_GNU_STACK` header
carries the 0x4000-byte stack size. The [guest loader](architecture/04-native-execution.md#loading-the-game-image)
reads the program from `code.elf`.

`romtool elf` writes `.symtab` + `.strtab` + `.shstrtab` after the `PT_LOAD`
segments: one `STT_FUNC` symbol per prologue decoded **in the executable
segment's bytes** — one per address. Only that segment is scanned: the exheader's
split says `.rodata` is not executable, so a prologue-shaped word there is data
that happens to decode. A **seed** is an address where a function begins:

* ARM `STMDB sp!, {…, lr}` is `0xE92D4xxx` with register bit 14 (LR) set and bit
  15 (PC) clear; Thumb-1 `PUSH {…, lr}` is `0xB5xx`, i.e. `1011 010M
  register_list` with M=1 (ARM ARM, load/store-multiple and 16-bit encodings).
* `st_size` is **0: a prologue does not tell you where the function ends**. The
  analyser follows the control flow; a length guessed by looking for the next
  prologue is wrong for every function not immediately followed by one.
* The name derives from the address (`sub_<hex>`), never from a ROM string table.
  A Thumb seed sets bit 0 of `st_value`, the Arm ELF ABI's "decode as Thumb";
  without it an analyser reads the bytes as ARM.

The tool uses the image base as the entry point. The exheader gives each segment's
address, page count and size at `+0x010`, `+0x020` and `+0x030`.
We found no separate entry field in the exheader, NCCH header or ExeFS entry table.

`romtool elf` applies the split only when the NCCH header's exheader `sha256`
authenticates the exheader it was read from, because an unverified split is a guess
about which bytes are code. When that check fails, when `--base` disagrees with the
address the exheader gives for `.text`, or when the triples do not fit the image, the
ELF carries one flat RX segment and **no seeds at all** and prints the reason. That
segment and the tool's entry share one value: the exheader's own code address once it
authenticated, `--base` only when no exheader address survived. A `--base` that
disagrees with an authenticated exheader therefore does not move the flat segment; it
only makes the split inapplicable.

A flat segment is executable because the real range is unknown, not because every
byte in it is code: in this path **no byte range is known to be code**, so no
symbol is placed at all — not one per candidate. A prologue-shaped word in it is
therefore an unresolved candidate, and the tool does not guess whether it begins a
function or is a constant wearing that shape.

What is measured about that shape, in bytes known **not** to be code: the 2 KiB
whole-media sweep finds 56 windows reaching AL ≥ 60 %, of which **0** also carry a
prologue density (262 144 windows swept), and this title's stored `.code` — compressed
bytes, so not code as they are stored (the measurement of the misreading, above) — carries
89 `STMDB sp!,{…, lr}` words in 2.66 MiB, 34 per MiB, against the 2039 per MiB of the
decoded image. So a prologue-shaped word is rare in the non-code
bytes this project has measured, at the unit it was measured in. That is a density
in those bytes; it is not an inference about the flat segment, where nothing here
separates the two populations — which is why the seed is refused rather than
filtered.

With the three-segment split Ghidra reported 9 592 procedures, against 9 589 for
the flat RWX layout (+3, +0.03 %). This comparison measures procedure discovery on this image.

## RomFS

The `IVFC` header starts at file offset `0x2FC800`. The 451.6 MiB RomFS holds
models, textures, sounds and text. Names use UTF-16LE with a u32 byte length.
Each node is padded to a multiple of 4 bytes.

The IVFC header's *level-3 offset* (`+0x3C`, `0x389000` here) is **not** where the
tree starts — it describes level-3 hash data. The Level-3 partition begins at
`romfs+0x1000`, and the four tables there must be sequential; that is the test
that identifies the header, and only one candidate satisfies it:

| Field | Value (relative to `romfs+0x1000`) |
| --- | --- |
| header length | `0x28` |
| Directory HashKey table | `0x28` + `0xD4` |
| Directory Metadata table | `0xFC` + `0x794` |
| File HashKey table | `0x890` + `0x1E74` |
| File Metadata table | `0x2704` + `0x20DE4` |
| File data | `0x234F0` (16-byte aligned) |

Directory metadata entry (offsets in bytes, `0xFFFFFFFF` = none):

```
+0x00 parent (self for root)   +0x04 next sibling dir   +0x08 first child dir
+0x0C first file               +0x10 next dir in hash bucket
+0x14 name length (bytes)      +0x18 name, padded to 4
```

File metadata entry — **the field layout this file previously had wrong**:

```
+0x00 containing directory     +0x04 next sibling file
+0x08 data offset (u64, from the start of the file-data region)
+0x10 data size (u64)          +0x18 next file in hash bucket
+0x1C name length (bytes)      +0x20 name, padded to 4
```

The earlier version of this file recorded `+0x04` as the data offset and the
size as a u64 at `+0x10`, which made the "next sibling file" link look
undiscovered and made every second file unreadable. 3dbrew's RomFS page has the
layout; the tell is that `+0x08` holds a small ascending offset for the first
directory's files while `+0x04` chains them.

`romtool tree` traverses from the root directory (offset 0) through `firstChild` and
`nextSibling`, then follows each directory's `firstFile` and `nextSibling` links.
The USA Rev 1 run produced the following results.

```
build/romtool tree <rom.cci>
  ok    level-3 tables sequential          4 tables + 16-byte-aligned file data
  ok    directory metadata                 50 entries, all reachable
  ok    file metadata                      1944 entries, all reachable
  ok    tree walk                          no cycles, no dangling links
  ok    file parent fields                 every file's +0x00 names its containing directory
  ok    data extents                       469654431 of 469667584 B, all inside
```

The root counts as one of the 50 directories. Independent checks found no inconsistent
parent fields, duplicate names (case-insensitive) or overlapping extents. Every data offset
was 16-byte aligned. Sample paths include `/sound/stream/STRM_QUEEN_ROLL.bcstm`,
`/scene/bdan.zar` and `/CmbVShader.shbin`.
Composition by extension: 724 `.zsi`, 576 `.ctxb`, 461 `.zar`, 136 `.moflex`,
15 `.qly`, 8 `.qan`, 8 `.qsp`, 2 `.shbin`.

`romtool get <rom.cci> <path> --out FILE` extracts one file from that tree; the
two `.shbin` shaders came out with a `DVLB` header, confirming they are PICA200
shader binaries rather than data files.

**What the RomFS is *not*:** "four tables then file data" is too simple a model,
and assuming it mis-locates the end of the container. In this dump:

| Region | Size | Note |
| --- | --- | --- |
| header + 4 tables | `0x1028`–`0x234E8` | contiguous, zero gaps; tables are 4-aligned |
| gap to file data | 8 B | file data is 16-byte aligned |
| file data | 469 667 584 B | *derived*: IVFC level-3 size (`+0x44` = 469 812 208) minus `fileDataOff`; not a stored field |
| ↳ actually used by files | 469 654 431 B | the remaining 13 153 B is inter-file 16-byte alignment |
| IVFC hash tree after the level-3 area | 3 709 968 B | level-2 array 3 670 432 B, level-1 array 28 704 B, 3 680 B spare |

The level-3 area ends exactly where the last file ends; the hash tree lives
*beyond* it.

**The hash tree verifies.** `romtool verif` walks all three levels and reports
`RomFS merkle chain  114701 + 897 + 8 hashes, all match` in about 1.7 s on the
451 MiB payload, so "this is the user's own dump, byte for byte" is now a command
rather than a claim. The layout it uses, all three determined by verification
rather than by the field names:

```
master hash array      at 0x60, one sha256 per level-1 block
level 3 data           at 0x1000, size = IVFC +0x44
level 1 array          at align(0x1000 + level 3 size)
level 2 array          at align(level 1 array offset + level 1 size)
block size             1 << IVFC +0x4C (0x1000 here), same for all three levels
hashing                each block zero-padded to the full block size, tail included
```

That last line is the one that costs an afternoon: the final short block of each
level is hashed *padded to 4096 bytes*, not truncated to its real length. With
truncation every level reports exactly one mismatch — its last block — which
looks like corruption rather than a padding mistake.

The real tree (50 directories, walked — the previous "124 subdirectories,
10 files" was a heuristic artifact of the name scan, not a measurement):

```
/                     8 dirs + 2 files (CmbVShader.shbin, profile.shbin)
/actor    348 files   + /actor/keep
/ending   1 file
/kankyo   6 files
/menu     5 files + 10 language dirs (00_JP_JAPANESE … 08_EU_ITALIAN)
         + /menu/map/{bdan,Bmori,DDAN,fm,fm_l,hakadan,hakadan_ch,HIDAN,ice,jyasinzou,MIZUsin,YDAN},
           each with an interior variant (_i / ddan_i / hidan_i / mizusin_i / ydan_i …)
/message  7 files + /message/us
/misc     32 files + /misc/hint (and /misc/hint/movie) + /misc/us/{english,french,spanish}
/scene    830 files (bdan.zar, bdan_0_info.zsi, …)
/sound    2 files + /sound/stream (bcstm streams)
```

### Asset formats

* `*.zar` — 461 Zelda archives. For example, `dk_board.zar` has a `ZAR1` header.
* `*.shbin` — two PICA200 vertex shader files, `CmbVShader.shbin` (3144 B) and
  `profile.shbin` (664 B). Both start with `DVLB`. The [renderer](architecture/06-graphics.md#vertex-shaders-translated-at-run-time)
  translates the programs that the game uploads at run time.
* `*.ctxb` — one PICA texture each, all 576 of them HUD, menu, map-screen, message and
  title textures (`/menu`, `/menu/map`, `/misc`, `/message`, `/ending`; the menu atlases once per
  language under `/menu/NN_LANG/`). Header and format map: `tools/ctxb-decode.cpp`. Formats on
  this dump: RGBA4 354, ETC1A4 155, ETC1 30, RGBA8 14, RGB565 14, RGBA5551 6, IA8 3.
  `python3 tools/extract-ui-assets.py <rom.cci>` writes them as PNGs to `build/assets/ui/`
  (one language by default, `--all-langs` for all) with a `manifest.json` (path, sha256, size,
  format) — the starting point for upscaled HUD textures.
* `*.moflex` — 136 Mobiclip videos under `/misc/hint/movie`. The exheader also
  contains the strings `Mobiclip Debocker/Dec/Demuxer`.

## Regions

The importer accepts three builds.

| Region | Product code (NCCH +0x150) | Program id (NCCH +0x118) |
| --- | --- | --- |
| US Rev 1 | `CTR-P-AQEE` | `0004000000033500` |
| Europe | `CTR-P-AQEP` | `0004000000033600` |
| Japan | `CTR-P-AQEJ` | `0004000000033400` |

* The three builds share one segment layout (`.text`, `.rodata`, `.data` and the stack have the
  same addresses and sizes in the exheader), the same RomFS structure, and the same data
  addresses. Groups of instructions move by a few dozen bytes to about 1.2 KiB between builds.
  [The title table](../runtime/guest/title.cpp) gives each build's patch addresses.
* The card's title version is 16 in the US and European dumps and 0 in a converted Japanese
  `.3ds`, and the program id does not tell two revisions of one region apart. A build is
  therefore named by the SHA-256 of its ExeFS `.code`. `romtool` and the builder hold
  those hashes as identifiers, never content.
* The importer refuses `.cia` and `.cxi` files by name.
* Language: the guest answers cfg:u's language block from the build's row and the language the
  app passes (US en/fr/es, Europe en/fr/de/it/es, Japan Japanese; otherwise English): the
  in-game menu's choice, else the builder's, else the device's (`docs/builder.md`).

## Tooling rules

* `romtool verif` checks the exheader hash, the ExeFS/RomFS superblock hashes
  (each a sha256 over the first 0x200 bytes of its region — confirmed on this
  dump, and what authenticates the ExeFS entry table `.code` is read through)
  and the ExeFS/RomFS extents before anything else runs.
* `romtool payload` decodes `.code` when the exheader says it is compressed, decides whether
  the result is a program image, and exits 1 when it is not. Nothing downstream may treat the payload as ARM code unless this
  passes; the gate is in `tests/romtool/run.sh` in both directions.
* `romtool romfs-range <rom.cci>` prints one line, `<file>:0x<offset>:0x<size>`: the RomFS
  level-3 image (`romfs+0x1000`, IVFC `+0x44` bytes), which is what the game opens as archive
  `0x3` with an all-zero binary file path (`docs/reference/Filesystem services - 3dbrew.html`,
  RomFS). It prints only after the RomFS superblock hash and the whole IVFC chain verify; on
  this dump the range is `0x2fd800:0x1c00c3f0` (469 812 208 B). The line is the guest's
  `--romfs` argument on BananaOS. The Android importer copies the same range to
  `romfs.bin`. See [Boundary and app](architecture/08-boundary-and-app.md).
* `romtool decode <rom.cci> --out DIR` writes the decoded program image (`code.image`);
  `romtool elf` wraps it as `code.elf`, which is what the guest and the analysis read.
* `romtool check <rom.cci>` and `romtool import <rom.cci> --out DIR` handle imports.
  `check` prints `CHECK: <kind> …` and refuses anything but a decrypted, intact dump
  of the accepted title. `import` writes `romfs.bin` and `code.elf`. The app uses the
  [same import code](../romtool/src/romcore.h).
* `romtool selftest` checks the sha256 against FIPS 180-4's examples.
* `romtool raw <blob> [--scan]` measures a file that has no container at all —
  a memory dump, an extracted region — and, with `--scan`, reports the longest
  contiguous run of code-like 2 KiB windows and where it starts. This is the tool
  that turns "we need a known decoded image" into a measurement: point it at a
  dump and it either finds a program image in it or says how many windows it
  found (zero is reported as a number, never as silence). It exits 0 whenever it
  produced numbers, because it is a measurement, not a verdict — `payload` owns
  the verdict.
* Every extraction writes a `manifest.json` with `path -> sha256, size`, and CI
  re-runs the pipeline twice to prove determinism.
* Nothing extracted from the ROM is ever written outside `build/`.
