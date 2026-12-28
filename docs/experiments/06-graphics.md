# Graphics experiments and reference images

[Experiment index](index.md) · [Graphics architecture](../architecture/06-graphics.md)

These notes describe particular builds and recordings. The recorded frames, the player's game files and the reference images stay outside Git.

## Completeness of the frame record

The original recorder copied only flushed ranges. Some draws read vertices that the game changed without flushing the buffer.
The revised recorder compares the guest's linear heap with a shadow copy before each GX operation that reads memory.

The 32-byte block keeps the records small. The game has many vertex buffers of about 60 bytes. A
whole-page record would carry 4 KiB for each of them. A 32-byte block keeps a 16-byte record
header at a third of the record.

Reserve the header, payload and padding together. On ARM with NEON,
read each complete changed block once and write the bytes to the frame
and to the shadow. A flush can start at any byte. Single vector loads
and stores work at those addresses. In an ARM32 test, the NDK 27.2
compiler generated a 32-byte alignment requirement for the grouped
intrinsics, causing a bus error on the first unaligned transfer.
The tail of a flush uses ordinary byte copies and only the recorded
payload gets padding.

### Write tracking

The live queue can refer to an earlier payload in the same record.
In a fixed-pose verification run, the guest compares each reference with the submitted bytes and stops on a difference.
[Write tracking](../architecture/06-graphics.md#write-tracking) describes how the guest invalidates stale references.

The records are the same bytes as a full compare would give. On the device this tracking is a
large part of the guest process's own cost. A profile from 2026-12-01 put the write faults and
their handler at 23-25 % of the guest process's CPU time in one scene (measurement log).

We checked the result once over frames 0-1000 of the game. A separate decoder listed every
texture, index list and vertex array that each draw reads. It found 187,234 ranges over 2,505 command
lists. Each range, rebuilt from the records, was equal to the guest process's memory at its list. Without
the change records, 1,179 vertex-array ranges were different.

### Sizes

In the original capture of frames 0–1000 the median record was 42 KB. The
largest was 7.2 MB at frame 2, when the first comparison recorded everything
the game had put in the heap. Each of the three slots holds 8 MiB including
a 64-byte slot header. An oversized record stops the guest by name.

## Vertex program translation

The initial design translated all `.shbin` files during import.
The game uses one program for most draws. Reading the uploaded program lets the renderer also process changes made by the game.
The GPU driver could compile a shared call twice when two branches had the same target.
The [vertex translator](../../runtime/pica/vsh.cpp) combines these branches when they have equivalent control flow.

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

## Development on the host first

We built the renderer on the host before it ran on the device. This procedure reproduces a host run.

1. The guest process runs the game under `qemu-arm` with `--capture <dir>`. It writes the frame
   records of the run into `capture.bin` and `index.bin`. This is a frame recording.
2. `pica-replay replay <dir>` draws the recording through the same `runtime/pica` library,
   offscreen on a Vulkan graphics queue. CI runs Mesa Lavapipe.
3. Its last line is `pica: END after <n> frames`, or the STOP line of the first feature without
   an implementation. With a frame number it writes both screens as PNG files.

Use one recording to give both builds the same GPU inputs.
[`tools/replay-same.sh`](../../tools/replay-same.sh) compares a CRC-32
of both screens at every frame. Keep the Vulkan device and internal
resolution fixed for that comparison.

Three limits affect the comparison.

- "No STOP" is not a right picture. The title replayed without a STOP but was still mirrored
  until the axes were settled.
- Drivers can produce different pixels. Each [golden set](../architecture/10-method.md#reference-frames) names its Vulkan device.
- The host does not show the device's costs. The first pictures on the device came at about
  5.6 fps, with a read-back cost that no host run could show.

So a renderer feature counts only when it shows on the device.

### Picture equality

For a speed change, compare both screens against the reference build at
every frame. *Identical* means all CRC-32 values match. For *equivalent*
pictures, [the comparison tool](../../tools/replay-same.py) allows a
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
uses the first half. At 1× the [player's compositor](../../tools/linux/vulkan/compose.frag)
averages adjacent columns in integer RGB before scaling to the panel.

On the RG DS Plus, `--native 1` renders both screens at 1024×768 with
the default layout. With that option, `--render TWxTH:BWxBH` overrides
the internal sizes and keeps the panel placement. See the [resolution
trials](09-performance.md#a-higher-resolution-on-the-rg-ds-plus).

The app recognizes the RG DDS by its two panel sizes (`app/jni/app.cpp`,
`rg_dds`) and selects `native 1`. Its upper panel already fits the 5:3
view. In the 2026-12-17 boss replay, rendering at 6× and averaging each
2×2 block took 1.66 ms of GPU time per guest frame against 0.53 ms at 3×.
Both delivered as many pictures on time. The maintainer played both and
chose 3×. This comparison predates Vulkan presentation on Android.

### The full-panel view

The [HUD correction](../architecture/06-graphics.md#the-full-panel-view) applies to orthographic draws on the upper screen.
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

For the injected failures on the RG DS and RG DS Plus, see [Renderer errors](../open-points-history.md#3-renderer-errors).
