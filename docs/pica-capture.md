# PICA frame recordings and graphics tests

[Graphics architecture](architecture/06-graphics.md) · [Experiment index](experiments/index.md)

Use `--capture DIR` to record GPU commands and memory for each guest frame.
Keep recordings under `build/` and out of Git. They contain data from the game.

| Task | Section |
| --- | --- |
| Read a version 1 recording | [Files and index](#the-directory), [frame header](#frame-record) and [record types](#records) |
| Check the memory available to a draw | [Write tracking](#write-tracking) and [completeness check](#completeness-of-the-frame-record) |
| Compare a replay with a reference | [Host replay](#development-on-the-host-first) and [picture equality](#picture-equality) |
| Check the output on a device | [Screens and panels](#screens-and-panels) and [omitted draws](#omitted-draw-notification) |
| Compare renderer changes | [Vertex programs](#vertex-program-translation) and [texture decoder timings](#texture-decoder-timings) |

The [guest recorder](../runtime/hle/capture.cpp) writes complete command lists using record types 1–4.
Capture disables [live list references](architecture/08-boundary-and-app.md#the-frame-queue) for simultaneous output to the boundary.
The [capture checker](../tests/capture-check.py) reads the files and verifies the format.

## Conventions

- All numbers are little-endian.
- Sizes are in bytes. Every record starts on a 4-byte boundary and its size is a multiple of 4.
- Addresses are guest virtual addresses as the game uses them: VRAM at `0x1F000000`
  (`0x600000` bytes), the linear heap from `0x14000000` (`docs/reference/Memory layout -
  3dbrew.html`). The GPU's own registers hold physical addresses; turning one into a virtual
  address is the reader's job (same page: VRAM is physical `0x18000000`, the linear heap is
  FCRAM from physical `0x20000000`).
- **Frame `n`** starts after the `n`th VBlank pair and ends at the next pair.
  Frame 0 contains all work before the first pair. In the original 30 FPS run,
  every second frame contained only framebuffer information.

## The directory

| File | Content |
| --- | --- |
| `capture.bin` | a 16-byte header, then one frame record per frame, frames 0, 1, 2, … in order |
| `index.bin` | a 16-byte header, then one 16-byte entry per frame record, in the same order |

Both are created (or truncated) when the game starts; the directory is made if it is missing
(one level). A frame record and then its index entry are written, and both files flushed, when
the frame ends: at the next VBlank pair, or when the process exits (`ExitProcess`, a `STOP`,
`END`). A run that is killed (the runner's time limit) leaves whole frames only in the index;
bytes in `capture.bin` after the last indexed frame are an incomplete frame and are ignored.

### `capture.bin` header

| Offset | Type | Value |
| --- | --- | --- |
| `0x0` | 8 bytes | `"PICACAP\0"` |
| `0x8` | u32 | format version: `1` |
| `0xC` | u32 | offset of the first frame record: `16` |

### `index.bin` header and entries

| Offset | Type | Value |
| --- | --- | --- |
| `0x0` | 8 bytes | `"PICAIDX\0"` |
| `0x8` | u32 | format version: `1` |
| `0xC` | u32 | bytes per entry: `16` |

Entry `k` (at `16 + 16 * k`): u32 frame number (`k`), u32 size of the frame record, u64 offset
of the frame record in `capture.bin`. A reader seeks to frame `k` through entry `k`; the frames
are contiguous, so the offset of entry `k + 1` is entry `k`'s offset plus its size.

A recording made by a guest loaded from a [savestate](savestate.md) starts at
the state's frame `N`: entry `k` names frame `N + k`, and its frame records are those of the run
that was never stopped from frame `N` on, byte for byte. Nothing before frame `N` is in it, so a
replay must start from the renderer's part of that state (`pica-replay digest <dir> --load
<renderer.bin>`); `pica-replay replay` and `tests/capture-check.py` read recordings from frame 0
only and refuse one that starts later (entry 0 names another frame).

## Frame record

| Offset | Type | Value |
| --- | --- | --- |
| `0x0` | u32 | `0x4D415246` (`"FRAM"`) |
| `0x4` | u32 | frame number |
| `0x8` | u32 | size of the whole frame record, this header included |
| `0xC` | u32 | number of records that follow |

Then the records, in the order the events happened. The **last record is always an `FBINFO`**:
the framebuffer info as it was when the frame ended.

## Records

Every record starts with u32 type and u32 size (the whole record, this 8-byte header
included). A reader must refuse a type it does not know.

| Type | Name | Payload after the 8-byte header | Written when |
| --- | --- | --- | --- |
| 1 | `GX` | the 8 u32 words of the GX command queue entry, exactly as the game wrote them (32 bytes) | gsp::Gpu `TriggerCmdReqQueue` is about to run the command: every accepted GX command, in the order they run |
| 2 | `LIST` | u32 address, u32 size, then `size` bytes: the command list | `ProcessCommandList` (GX 1), directly after its `GX` record |
| 3 | `MEMORY` | u32 address, u32 size, then `size` bytes, then zero bytes up to a multiple of 4 | memory the GPU sees from now on (below) |
| 4 | `FBINFO` | `0x80` bytes: client 0's framebuffer info at GSP shared memory `+0x200` (top screen, `0x40` bytes) and `+0x240` (bottom screen, `0x40` bytes), as raw bytes | after each `DisplayTransfer` (GX 3) and `TextureCopy` (GX 4), and as the last record of every frame; all zero while the game has not mapped GSP's shared memory |

A `GX` record is followed by the records it causes, before any other:

| GX command (`word 0 & 0xFF`, `docs/reference/GSP Shared Memory - 3dbrew.html`) | Followed by |
| --- | --- |
| 0 RequestDMA | one `MEMORY`: the destination address and the bytes that were copied there |
| 1 ProcessCommandList | one `LIST`: word 1 the address, word 2 the size, and the words of the list at that moment |
| 3 DisplayTransfer | one `FBINFO`: what GSP loads "once the GPU finishes processing GX commands 3 or 4" (GSP Shared Memory, Framebuffer Info) |
| 4 TextureCopy | one `FBINFO`, as for 3 |
| 5 FlushCacheRegions | one `MEMORY` per buffer, in order, up to the first size of 0 |

Before the `GX` record of every command except FlushCacheRegions (5) — the commands that read
memory — come the `MEMORY` records of the linear-heap bytes that changed since they were last
recorded (below), so the `GX` record of a RequestDMA, ProcessCommandList, DisplayTransfer or TextureCopy may
be preceded by `MEMORY` records that no command causes. A reader that applies every `MEMORY`
record in order needs nothing else from this; the record and its layout are those of the table.

[The guest](../runtime/hle/ipc_gsp.cpp) stops on `MemoryFill` (2).
Change the format version if a new command could make an older reader misinterpret a recording.
For example, `TextureCopy` needed no version change because older readers stopped at GX 4.
Outside the GX queue, `gsp::Gpu` `FlushDataCache` writes one `MEMORY` record for its buffer.

What the GX words mean is not repeated here: the reader takes them from the saved GSP Shared
Memory page, as the guest does. The `LIST` words are the PICA200 command stream
(`docs/reference/GPU_Internal Registers - 3dbrew.html`); the guest does not parse them.

## Write tracking

A replay from frame 0 starts with zero-filled VRAM and a zero-filled linear heap.
The reader applies all `MEMORY` records in order. At each `LIST`, the resulting image
contains the data available to the guest when it submitted the command.

- The game maps VRAM read-only. Each `RequestDMA` records the bytes it writes there.
- The guest records the linear heap ranges that `FlushDataCache` and `FlushCacheRegions` flush.
  Both use `svcFlushProcessDataCache` (`GSPGPU_FlushDataCache` and `GSP Shared Memory` in the saved references).
- The game also rewrites buffers without a flush. For example, it flushed two vertex buffers
  at frame 214 and then rewrote them for each use.

The recorder keeps a shadow copy of the linear heap (A111). Each heap `MEMORY` record updates it.
Before each GX command that reads memory, the recorder compares the changed pages with this copy.
It skips freed pages. It emits one `MEMORY` record per run of changed 32-byte blocks in address order.
A 16-byte header takes one third of a single-block record.
Copying a full 4 KiB page for each 60-byte vertex buffer would increase the recording size.

The recorder normally protects writable pages after each comparison.
The first write marks the page for the next comparison.
If two successive comparisons find their first change on the same page, the recorder can leave it writable.
It keeps that page marked for comparison until the first change moves to another page.
See the [write tracking rules](architecture/06-graphics.md#write-tracking) for the effect of a state load.

This produces the same records as a full comparison. In one scene on 2026-12-01,
write faults and the handler used 23–25% of the guest CPU time.
The replay uses the newest submitted bytes. It does not model when the 3DS data cache writes them back.

Reserve the header, payload and padding together. On ARM with NEON,
read each complete changed block once and write the bytes to the frame
and to the shadow. A flush can start at any byte. Single vector loads
and stores work at those addresses. In an ARM32 test, the NDK 27.2
compiler generated a 32-byte alignment requirement for the grouped
intrinsics, causing a bus error on the first unaligned transfer.
The tail of a flush uses ordinary byte copies and only the recorded
payload gets padding.

The live queue can refer to an earlier payload in the same record.
In a fixed-pose verification run, the guest compares each reference with the submitted bytes and stops on a difference.
[Write tracking](architecture/06-graphics.md#write-tracking) describes how the guest invalidates stale references.

## Completeness of the frame record

For frames 0–1000 a separate decoder used `GPU_Internal Registers` and GBATEK to list
the ranges read by 35,026 draws in 2,505 command lists. The check included all texture mip levels
and cube faces, and all vertices from the lowest to the highest index of each draw.
All recorded memory ranges were in VRAM or the linear heap.

| Ranges | Linear heap | VRAM |
| --- | ---: | ---: |
| Textures | 5,161 | 22,723 |
| Index lists | 4,523 | 30,441 |
| Vertex arrays | 9,265 | 115,121 |

At each list, CRC-32 values matched the guest memory for all 187,234 list and range pairs.
All 251 full VRAM checks, one every tenth list, also matched.
Without the change records, 1,179 vertex ranges differed across 393 lists.
The recorder retains both the flushed list bytes and the `LIST` payload because other games can use different flush patterns.

### Sizes

The same 1,001 frames used 156 MB for 124,000 records.

| Record | Total |
| --- | ---: |
| `LIST` | 62.2 MB |
| `MEMORY` | 93.6 MB |
| `GX` | 0.26 MB |
| `FBINFO` | 0.27 MB |

Of the `MEMORY` total, 62.1 MB came from flushed lists and 26.4 MB from 107,622 records of changes without a flush.
`RequestDMA` and `FlushDataCache` accounted for the rest, mostly in frames 10–22.
The median frame size was 42 KB. The 95th percentile was 373 KB.
The largest record used 7.2 MB at frame 2, when the first comparison included all heap data.
Each of the three [boundary slots](../runtime/shared/boundary.h) holds 8 MiB including the 64-byte header.
The guest stops if a record exceeds this limit.

In the original host test, 1,000 frames under QEMU took 1.8–2.0 s without `--capture` and 49–50 s with it.
That version compared the full heap (`0x1B00000` bytes) before each of 4,070 GX commands.

## Development on the host first

We built the renderer on the host before it ran on the device. This procedure reproduces a host run.

1. The guest process runs the game under `qemu-arm` with `--capture <dir>`. It writes the frame
   records of the run into `capture.bin` and `index.bin`. This is a frame recording.
2. `pica-replay replay <dir>` draws the recording through the same `runtime/pica` library,
   offscreen on a Vulkan graphics queue. CI runs Mesa Lavapipe.
3. Its last line is `pica: END after <n> frames`, or the STOP line of the first feature without
   an implementation. With a frame number it writes both screens as PNG files.

Use one recording to give both builds the same GPU inputs.
[`tools/replay-same.sh`](../tools/replay-same.sh) compares a CRC-32
of both screens at every frame. Keep the Vulkan device and internal
resolution fixed for that comparison.

Three limits affect the comparison.

- "No STOP" is not a right picture. The title replayed without a STOP but was still mirrored
  until the axes were settled.
- Drivers can produce different pixels. Each [golden set](architecture/10-method.md#reference-frames) names its Vulkan device.
- The host does not show the device's costs. The first pictures on the device came at about
  5.6 fps, with a read-back cost that no host run could show.

So a renderer feature counts only when it shows on the device.

### Picture equality

For a speed change, compare both screens against the reference build at
every frame. *Identical* means all CRC-32 values match. For *equivalent*
pictures, [the comparison tool](../tools/replay-same.py) allows a
maximum difference of eight per channel and a mean absolute difference
of at most 2.0 across the four channels of each 8×8 block. The maintainer
reviews the differing frames side by side.

For example, reordering opaque draws at equal depth changed 37 of 15,451 frames
in an earlier Ganondorf recording. The maintainer examined and accepted those
differences. Generate fresh reference pictures when changing renderers.

## Screens and panels

### Internal resolution

| Setting on RG DS | Upper image | Lower image |
| --- | --- | --- |
| 2×, the default (`native 2`) | 800×480 | 640×480 |
| Panel size (`native 1`) | 640×384 | 640×480 |
| 1× (`native 0`) | 400×240 | 320×240 |

The player and the host reference scale the viewports to the selected attachment
size. The reference defaults to 1×. Set `PICA_REPLAY_NATIVE=1` (panel) or `2`
(double) to rasterize screen-sized targets at the sizes above. In either
scaled mode, the game's 2×1 transfer uses the whole rendered image. A crop
uses the first half. At 1× the [player's compositor](../tools/linux/vulkan/compose.frag)
averages adjacent columns in integer RGB before scaling to the panel.

On the RG DS Plus, `--native 1` renders both screens at 1024×768 with
the default layout. With that option, `--render TWxTH:BWxBH` overrides
the internal sizes and keeps the panel placement. See the [resolution
trials](experiments/09-performance.md#a-higher-resolution-on-the-rg-ds-plus).

The app recognizes the RG DDS by its two panel sizes (`app/jni/app.cpp`,
`rg_dds`) and selects `native 1`. Its upper panel already fits the 5:3
view. In the 2026-12-17 boss replay, rendering at 6× and averaging each
2×2 block took 1.66 ms of GPU time per guest frame against 0.53 ms at 3×.
Both delivered as many pictures on time. The maintainer played both and
chose 3×. This comparison predates Vulkan presentation on Android.

### The full-panel view

The [HUD correction](architecture/06-graphics.md#the-full-panel-view) applies to orthographic draws on the upper screen.
An initial host check found no torn element in 31,766 such draws.
The next comparison measured reuse of vertex shader results during classification.

On the host on 2026-12-27, seven scenes with 7,373 HUD draws needed
51,112 interpreter runs without reuse and 4,659 with it. All classes
and box limits matched. Holding 13 probes for each of 16 recent draws
gave the same hits as 16 probes (`short27/cpu12`). Fixed attributes
are already in the draw key. Storing only v0–v3 per probe and running
the interpreter for arrays outside those registers reduced the extra
space from 94 to 46.4 KiB on the host without losing a hit. The Plus
tested the larger table in A B B A order. At Hyrule 7651–7829, mean render
CPU for 160 matched records fell from 5.96 / 6.13 to 5.79 / 5.78 ms
(`hudH`). At `020004` 13251–13504 the 218 matches took 7.70 / 7.78
and 7.59 / 7.65 ms (`hudP`). The upper FPS ranges overlapped.

### Upscaling

`okarina-linux --shot N` writes each panel's picture once, from guest frame N on, as the panel
gets it. Compare `shot-top.ppm` and `shot-bottom.ppm` from the run folders to check each scaling variant.

## Omitted draw notification

On the Plus, a long notification extended beyond the right edge of the upper panel in a replay on 2026-12-14.
The shorter text reads `Part of the picture is missing.`

`okarina-linux --pica-stop-frame N` (and the app's `--ei pica_stop_frame N`) makes the first draw
at or after frame N stop, to see the mode on the device with a replay.

For the injected failures on the RG DS and RG DS Plus, see [Renderer errors](open-points-history.md#3-renderer-errors).

## Vertex program translation

The initial design translated all `.shbin` files during import.
The game uses one program for most draws. Reading the uploaded program lets the renderer also process changes made by the game.
The GPU driver could compile a shared call twice when two branches had the same target.
The [vertex translator](../runtime/pica/vsh.cpp) combines these branches when they have equivalent control flow.

## Texture decoder timings

On arm64 the shared decoder now widens RGBA4 eight pixels at a time
and A4 in 8×4 rectangles. For ETC1 and ETC1A4, validate the three
differential colour channels together before writing anything, then
walk the four blocks of each tile in memory order. The arm64 path also
widens all three colour channels together.

On the Plus on 2026-12-27 the Vulkan Kokiri replay through record 1050
decoded the same mip chains in 67.66 and 34.88 ms total, respectively
before and after the change (`short27/deA2`, `deB2`). RGBA4 fell from
18.54 to 6.03 ms for 995,328 texels and A4 from 26.79 to 8.22 ms for
1,835,008. ETC1 and ETC1A4 together fell from 15.47 to 13.84 ms.
At record 50, two pairs gave 10.32 / 10.61 versus 7.70 / 7.57 ms for
the whole burst. These are decode timings. An interleaved diagnostic
line in `deA2` prevents using its full display trace for a rate comparison.

Select the ETC1 or ETC1A4 loop at the start of the mip level. On
the Plus on 2026-12-27, compare dispatch inside the loop (A), two
loops with a packed modifier table (S) and two loops alone (T) in
A S T T S A order. From Kokiri 2690 through 3010 (`short27/etcW`)
decoding took 15.77 / 15.61 ms with A, 15.94 / 16.31 with S and
14.72 / 14.88 with T. Render CPU at 2948 fell from 37.03 / 36.42
to 35.79 / 35.27 ms with T. Keep T. The ranges overlapped at boot
and in the boss room. None of the 18 runs inserted silence.

Splitting the larger mips between two threads instead (`short27/tfW`)
took 14.35 / 14.95 ms against 17.48 / 16.86 in the same binary.
The helper had access to all four cores when created before pinning
the render thread and just one when created afterwards. All four
trials still had eleven upper intervals above 25 ms. Leave it out.
