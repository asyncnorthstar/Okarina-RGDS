# Graphics

The guest records PICA200 commands and sends them across the boundary to the app.
The Linux and Android players use [Vulkan](12-vulkan.md) to render and present both screens.

This chapter covers the shared command stream and the headless Vulkan reference used in host tests.

## How the game talks to the PICA200

The game never writes GPU registers itself. It sends requests to the service `gsp::Gpu` and puts
GPU work into a queue in memory that it shares with that service.

### The GSP shared memory

The game maps a 0x1000-byte block that `gsp::Gpu` shares with it. Three parts of it matter here:

| Offset | Content | Who writes it |
| --- | --- | --- |
| `+0x000` | the interrupt queue: a list of interrupt ids that the service raised | service |
| `+0x200`, `+0x240` | the framebuffer info of the top screen and of the bottom screen, 0x40 bytes each | game |
| `+0x800` | the GX command queue: a 0x20-byte header, then 15 entries of 8 words | game |

The game writes a command into the next free entry of the GX command queue. Then it sends the
service request `TriggerCmdReqQueue`. The service runs the queued commands in order. When a
command is done, the service puts an interrupt id into the interrupt queue and signals the
game's event.

### GX commands

The first byte of entry word 0 selects the command:

| Id | GX command | What it does | Interrupt when done |
| --- | --- | --- | --- |
| 0 | RequestDMA | copies memory, for example from the linear heap into VRAM | DMA |
| 1 | ProcessCommandList | starts a command list (address and size) on the PICA200 | P3D |
| 2 | MemoryFill | fills up to two memory ranges with a value | PSC0, PSC1 |
| 3 | DisplayTransfer | copies a tiled colour buffer into a linear framebuffer, with format change and optional 2x1 downscale | PPF |
| 4 | TextureCopy | copies bytes line by line, with a gap after each line, no format change | PPF |
| 5 | FlushCacheRegions | flushes up to three ranges from the CPU's data cache | none |

The game uses all of these except MemoryFill. The port's `gsp::Gpu` handler stops with a guest
STOP line if MemoryFill ever comes. VBlank reaches the game as the interrupts PDC0 (top screen)
and PDC1 (bottom screen).

### Command lists

A command list is a sequence of PICA200 register writes. Each command is a parameter word, then a
header word, then extra parameters, padded to a multiple of 8 bytes. The header gives:

| Header bits | Meaning |
| --- | --- |
| 0-15 | register id (the PICA200 has 0x300 register ids) |
| 16-19 | byte mask: bit `16 + i` set means byte `i` of the parameter is written |
| 20-27 | number of extra parameters |
| 31 | consecutive mode: the register id goes up by one after each parameter |

Some register writes are triggers. A write to `DRAWELEMENTS` (0x22F) draws, a write to
`FRAMEBUFFER_FLUSH` writes the colour buffer back to memory, and a write to `FINALIZE` ends the
list. Other registers hold state: textures, the vertex shader, the combiner, fog, lighting and
the framebuffer layout. Some registers are transfer ports. The game
uploads the vertex shader's code, its float uniforms, the fog table and the lighting tables
through them, one word after the other.

The command processor handles a complete float32 uniform index and
the following DATA0 command together. Require full masks, the exact
two headers, a complete previous uniform and enough room through c95.
The length check includes the padding word. Leave partial commands
and other modes to the ordinary handlers. Both paths preserve the
last four transfer words even when the FIFO is empty, because the
renderer state saves those words.

The Vulkan player reads adjacent two-word commands in a loop. Only
registers with no side effects use a masked store. Pass triggers,
transfer ports and unknown registers to the ordinary write handler.
Leave a uniform index to the paired path above. After FINALIZE, even
a single trailing word must report the FINALIZE error before checking
the length of another command.

### Memory the GPU reads

The PICA200 reads two memory regions:

| Region | Guest address | Physical address | Size |
| --- | --- | --- | --- |
| VRAM | `0x1F000000` | `0x18000000` | `0x600000` bytes |
| linear heap | from `0x14000000` | FCRAM from `0x20000000` | as the game allocates |

GPU registers hold physical addresses. The game maps VRAM read-only and never writes it. Only
RequestDMA writes VRAM. The colour and depth buffers live in VRAM. Textures, vertex arrays and
index lists live in both regions.

Each screen shows a linear RGB8 framebuffer in the linear heap. The game draws into a tiled RGBA8
colour buffer in VRAM. A DisplayTransfer then converts it into the screen's framebuffer. The 3DS
screens are mounted turned by 90 degrees, so every colour buffer is 240 pixels wide along its
first axis. The top screen's buffer is 240x400 in its own axes, the bottom screen's 240x320.

The game draws the top screen at twice its size along the 240 axis: a 480x400 colour buffer.
A DisplayTransfer with the 2x1 downscale then halves it. This is the game's own supersampling.

## Two processes: the guest process records, the app process draws

The Mali GPU driver of the RG DS exists only as a 64-bit library. The game code runs in a 32-bit
process (see [Native execution](04-native-execution.md)). So the guest process does not issue Vulkan commands.
We split the work:

```
guest process (32-bit)                           app process (64-bit)
  game code  --GX queue-->  gsp::Gpu handler       render thread
                             |                       |
                             v                       v
                          frame record  --boundary-->  renderer (runtime/pica)
                          (deltas)       3 slots        Vulkan on the device
```

### The frame record

At the end of each frame the guest process builds one frame record. It holds the records below,
in the order the events happened (`docs/pica-capture.md`):

| Record | Content | Written when |
| --- | --- | --- |
| `GX` | the 8 words of a GX command, as the game wrote them | before the command runs |
| `LIST` | the words of a command list | after the `GX` record of ProcessCommandList |
| `MEMORY` | an address, a size and the bytes the GPU sees there from now on | at a DMA, a flush, or a change found by write tracking |
| `FBINFO` | the 0x80 bytes of both screens' framebuffer info | after DisplayTransfer and TextureCopy, and at the end of every frame |

The guest process does not decode one PICA200 register for this. It only knows which memory the
GPU can read. The renderer starts from VRAM and the linear heap filled with zeros. It applies
every `MEMORY` record in order. When it reaches a `LIST` record, its memory equals the guest process's memory at the moment the game submitted that list.

### Why flushes are not enough

The first form of the recorder wrote only the ranges that the game flushed. A review found vertex
buffers that the game rewrites for every use without a flush. So the recorder now keeps its own
copy of the linear heap, as a replay sees it. Before every GX command that reads memory, it
compares the heap with that copy and writes one `MEMORY` record per run of changed 32-byte
blocks.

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

For a linear range of at least one page, check the page containing
each end and every page in between. If all have already been compared,
remain guarded and have no dirty bit, their shadow already holds the
right bytes. Skip that copy. The `MEMORY` record still contains the
full flush, including when a GPU write has changed the renderer's copy.

### Write tracking

The same guard check lets the [live queue](08-boundary-and-app.md#the-frame-queue)
refer to a command list already recorded in this frame. At a flush, the
recorded bytes and shadow agree. Any subsequent change to those shadow
bytes emits an overlapping MEMORY and invalidates or replaces the candidate.
Check every page again after recording the changes before GX 1. If any page
is unseen, unguarded or dirty, write the full LIST. In a fixed-pose proof
run the guest also compares each referenced payload with the submitted
bytes and stops on a difference.

Comparing the whole heap before each command costs too much. The recorder compares pages
that might differ from its copy of the heap.

1. After comparing a writable page, the recorder normally makes it read-only with `mprotect`.
2. The game's first write to it causes a fault.
3. The fault handler marks the page as written and makes it writable again.
4. Before the next GX command that reads memory, the recorder compares only the marked pages.

When two consecutive comparisons find their first difference on the
same page, keep that page marked and writable. Compare it again at the
next command, even across a frame boundary. Protect it again as soon as
it stops being the first changed page. No page with a pending comparison
can be included in a gap between protected pages. A restored state
starts without this hint and still compares every new page.

The records are the same bytes as a full compare would give. On the device this tracking is a
large part of the guest process's own cost. A profile from 2026-12-01 put the write faults and
their handler at 23-25 % of the guest process's CPU time in one scene (measurement log).

We checked the result once over frames 0-1000 of the game. A separate decoder listed every
texture, index list and vertex array that each draw reads: 187,234 ranges over 2505 command
lists. Each range, rebuilt from the records, was equal to the guest process's memory at its list. Without
the change records, 1,179 vertex-array ranges were different.

### Sizes

A frame record is 42 KB at the median and 7.2 MB at the most, in frames 0-1000 of the game. The
largest one is frame 2, where the first compare records everything the game put into the heap.
A slot of the boundary holds 8 MiB. A larger record stops the guest process by name. It is never
split. The game submits GPU work on every second frame, so every other frame record holds only
its `FBINFO`.

The boundary has three slots. The guest process waits while all three are full. The app replays
every frame record, because each one is a delta on the ones before it. It shows only the newest
picture that is ready. [Boundary and app](08-boundary-and-app.md) explains the slots and their
wake-up.

## The renderer

The players and the host tool `pica-replay` decode the same PICA200 register stream.
The guest sees its own addresses and formats throughout. Only the renderer translates
draw state into Vulkan pipelines and descriptors.

### The parts

| Responsibility | Code | Result |
| --- | --- | --- |
| Commands | `runtime/pica/pica.cpp`, `draw.cpp` | Register writes, draw validation and vertex inputs |
| Stages | `vsh.cpp`, `combiner.cpp`, `texunit.cpp`, `lighting.cpp`, `fog.h` | Vertex and fragment equations with CPU evaluators for comparison |
| Shader interface | [play-glsl.h](../../tools/linux/vulkan/play-glsl.h) | GLSL 450 with explicit locations and descriptor bindings |
| Host draws | [reference.cpp](../../runtime/pica/replay/reference.cpp) | Offscreen colour and depth attachments, shader modules and graphics pipelines |
| Player draws | [replay-native.cpp](../../tools/linux/vulkan/replay-native.cpp) | Live draws, scaled attachments and [presentation](12-vulkan.md#follow-one-submission) |


### Register state and STOP lines

The renderer stores every register write, with its byte mask, in a register file. A write by
itself never stops the renderer. The game writes about 300 registers per frame, many for features
that no draw turns on. Writes with a mask of 0 change nothing.

The renderer stops at a trigger. A draw, a flush or a transfer checks the state it uses. If that state turns on a feature that we did not make, the renderer writes a STOP
line. The line names the register that turns the feature on:

```
pica: STOP DRAWELEMENTS (0x22F) frame 3
pica: STOP vertex shader IFC (0x28) at word 2 frame 3
pica: STOP list without FINALIZE frame 3
```

The renderer never draws with a default value in place of a missing feature. A wrong colour has
no trail. A named stop tells us the next work. The section
[Effects the renderer does not have](#effects-the-renderer-does-not-have) tells what the player's
app does with a STOP.

### Vertex fetch and draws

The game uses `DRAWELEMENTS` with 16-bit indices, triangle lists and triangle strips. Up to 12
vertex attributes come from vertex arrays (byte, unsigned byte, short or float, 1-4 components)
or as a fixed value. Other primitive modes, 8-bit indices, immediate mode and the geometry stage
stop by name.

The reference batches draws. Each outstanding draw has a descriptor set and its
own geometry and constant buffers. The queue must finish using them before the
host reuses that storage. The player can also [combine adjacent draws](12-vulkan.md#adjacent-draws-in-free-play)
when the instance data preserves their order and state.

### Vertex shaders, translated at run time

The game uploads its vertex shader program through the shader registers: up to 512 instruction
words, 128 operand descriptors and 96 float uniforms. The renderer translates the program from
this uploaded memory into GLSL 450. It keys the result by a hash of the code and the
descriptors, plus the configuration the source depends on.

The first plan translated every `.shbin` file of the RomFS at import time. We dropped that. The
uploaded program is the one that the game runs, and nothing needs translating at import. The game
uses one vertex program for nearly everything.

The translator supports the 16 opcodes that the game's program uses: `ADD`, `DP3`, `DP4`, `MUL`,
`MAX`, `RCP`, `RSQ`, `MOVA`, `MOV`, `NOP`, `END`, `MAD`, `CALL`, `IFU`, `IFC` and `CMP`. Every
other opcode stops by name. Some float uniforms come in a 24-bit float format: 1 sign bit, 7 exponent bits
with bias 63, 16 mantissa bits. The renderer converts them to 32-bit floats at upload.

The vertex translator in `runtime/pica/vsh.cpp` handles two arithmetic and control-flow details.

- The PICA's product of 0 and an infinity is 0, not NaN. The test for it wraps a product only
  where a factor can be infinite at that point of the program. The translator follows the
  program's paths for that: only `RCP` and `RSQ` make an infinity, and a register written from
  finite values is finite again.
- Where only one factor can be infinite, the test looks at that factor alone.
- `if (a) X else { if (b) X else Y }` is written as `if (a || b) X else Y`. The game's program
  calls its main function from both places, and the driver compiled it twice.


### Combiner and texture units

The combiner has six stages. Each stage has an RGB half and an alpha half. Each half takes three
sources with an operand each, a combine mode and a scale of 1, 2 or 4. The sources are the primary colour, textures 0-2, the stage's constant colour, the previous stage
and the previous buffer. Two more sources are the fragment primary and secondary colours from
fragment lighting.

The renderer generates one fragment shader per combiner configuration. The texture units add
their sampling functions to it, and fog and the alpha test follow the combiner. The generated
text identifies the stage for reuse.

The texture units 0-2 support the wrap modes clamp to edge, repeat and mirrored repeat, linear or
nearest filtering, and mipmaps with a level bias. Clamp to border, texture unit 3, procedural
textures, cube maps, shadow textures and projected textures stop by name.

When lighting is off, sources 1 and 2 read (0, 0, 0, 0), alpha included. A texture source of a
unit that is off reads the same (oracle note).

### Fragment lighting

The title screen uses no fragment lighting, but the game itself does. The renderer has the
subset that the game's scenes use:

- The normal comes from a quaternion that the vertex shader outputs per vertex. The fragment
  shader normalizes the interpolated quaternion as a 4-vector first, then rotates the local
  normal (0, 0, 1) with it. Normalizing the rotated normal afterwards gives a different result
  (oracle note).
- A normal map can replace the local normal. Its z can be computed again from x and y.
- Primary colour: the global ambient colour, plus each light's ambient colour, plus each
  directional light's diffuse colour times `max(L·N, 0)`. The sum is clamped once, not per light
  (oracle note).
- Secondary colour: per directional light, specular 0 times the D0 table, plus specular 1. Each
  term can have its geometric factor `min(L·N / |H|², 1)`. Here `H` is the unnormalized sum of
  the unit view and light vectors (oracle note). "Clamp highlights" sets a light's specular to 0
  where `L·N` is 0.
- The D0 table has 256 entries. Its input is one of `N·H`, `V·H`, `N·V` or `L·N`, signed or
  absolute. Each entry holds a value and a delta to the next entry, and the output has a scale
  of 0.25x to 8x.

These parts stop by name: positional lights with a diffuse colour, spot lights and distance
attenuation. The other lookup tables, Fresnel, shadows, tangent maps and two-sided diffuse stop
too.

Fragment lighting has no saved public description of its arithmetic. Here the oracle team wrote
a behaviour note in its own words. The renderer's code cites that note. The notes stay in the
private working repository. [Method](10-method.md) explains the two teams.

### Fog, alpha test, depth, blend

| Feature | What the renderer has | What stops |
| --- | --- | --- |
| fog | fog mode 5: a 128-entry table read at the fragment's depth, the fog colour, Z flip | linear fog, gas (mode 7) |
| alpha test | all eight functions, the 8-bit reference | |
| depth | test with all functions, depth write, the depth map `depth = scale × z / w + offset` | W-buffer mode, a depth test without depth read enabled |
| blend | equations add, subtract, reverse subtract; min and max with factors One and One; the 14 documented factors; the blend colour | other equations and factors, logic operations |
| colour write mask | per channel | |
| stencil, scissor, clip plane, early depth | none: the game does not turn them on | any draw that turns one on |

The fog table read is on neither saved page. The renderer reads it at `gl_FragCoord.z`, which
holds the PICA200's depth.

### Textures: decoded on the CPU

The host reference decodes guest textures to RGBA8 and uploads their mip levels.
A hit requires matching format, dimensions, mip and sampler settings, and encoded
source bytes. A write to the same address can therefore change the sampled image.
The player can request [compact uploads](12-vulkan.md#compact-texture-uploads)
for formats supported by the device.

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

### Framebuffers as a cache of VRAM

The headless reference keeps RGBA8 colour and D24S8 depth/stencil attachments
across draws. At a flush it finishes outstanding work before reading the results
into guest memory. A new target can then be initialized from the guest bytes.
The player keeps its scaled colour images across records. [Savestates](../savestate.md#vulkan-panels-on-linux)
preserve those images and their guest addresses.

### Transfers

DisplayTransfer selects what the guest wants to show. The player can retain
the colour attachment and apply the crop, rotation and scaling when composing
a panel. A TextureCopy can instead feed a later draw. The [sepia ending](12-vulkan.md#gx-texturecopy-in-free-play)
needs the guest's colour bytes even when no panel has displayed that image yet.

## Shader preparation

Both `pica-replay` (recorded frames) and `pica-live` (the guest boundary) use
the headless Vulkan reference. It compiles generated GLSL 450 into SPIR-V with `glslangValidator`.
It reuses modules and graphics pipelines within the reference context. A pipeline
depends on fixed draw state as well as the shader pair. The players prepare a
[material catalogue](12-vulkan.md#build-a-catalogue) and keep their own
[device caches](12-vulkan.md#separate-the-caches). Regenerate snapshots after
changing generated shader text or the interface.

## Development on the host first

We built the renderer on the host before it ran on the device:

1. The guest process runs the game under `qemu-arm` with `--capture <dir>`. It writes the frame
   records of the run into `capture.bin` and `index.bin`. This is a frame recording.
2. `pica-replay replay <dir>` draws the recording through the same `runtime/pica` library,
   offscreen on a Vulkan graphics queue. CI runs Mesa Lavapipe.
3. Its last line is `pica: END after <n> frames`, or the STOP line of the first feature without
   an implementation. With a frame number it writes both screens as PNG files.

A run of the game is deterministic on the host, so a recording replays the same way every time.
Every renderer change is tested without the device. `tools/replay-same.sh` replays a recording
with two builds and compares a CRC-32 of both screens at every frame.

We learned three limits of this method:

- "No STOP" is not a right picture. The title replayed without a STOP but was still mirrored
  until the axes were settled.
- Drivers can produce different pixels. Each [golden set](10-method.md#reference-frames) names its Vulkan device.
- The host does not show the device's costs. The first pictures on the device came at about
  5.6 fps, with a read-back cost that no host run could show.

So a renderer feature counts only when it shows on the device.

### Picture equality

A speed change in the renderer must keep the pictures. There are two tiers. *Identical* means the
replay gives the same CRC-32 values as main at every frame. *Equivalent* means some frames differ,
each under a threshold. An equivalent change needs the maintainer's look at the differing frames side
by side.

For example, reordering opaque draws at equal depth changed 37 of 15,451 frames
in an earlier Ganondorf recording. The maintainer examined and accepted those
differences. Generate fresh reference pictures when changing renderers.


## Screens and panels

The 3DS has a 400x240 top screen and a 320x240 bottom screen. The RG DS has two 640x480 panels.
The top screen goes to the upper panel, the bottom screen to the lower panel.

### Internal resolution

| Setting on RG DS | Upper image | Lower image |
| --- | --- | --- |
| 2x, the default (`native 2`) | 800x480 | 640x480 |
| the panels' own size (`native 1`) | 640x384 | 640x480 |
| 1x (`native 0`) | 400x240 | 320x240 |

The player and the host reference scale the viewports to the selected attachment
size. The reference defaults to 1x. Set `PICA_REPLAY_NATIVE=1` (panel) or `2`
(double) to rasterize screen-sized targets at the sizes above. A 480-column
target already fits the destination after rasterization, so its 2x1 transfer
uses all the rendered samples. A crop uses the first half.

The reference keeps the full-resolution samples by guest address from a flush
through DisplayTransfer and FBINFO selection. Overlapping writes invalidate
them. Guest memory and savestates retain the original layout, with the nearest
sample at each guest pixel centre. Checksums can therefore change with the
rasterization resolution. Screens supplied only as guest bytes use nearest
sampling for PNG output.

On the RG DS Plus (two 1024x768 panels) `--native 1` renders each screen at its place on its
panel: 1024x768 for both with the default levers. `--render TWxTH:BWxBH` gives other sizes, which
the app then draws on the same places. Neither is the default there: see
[Performance](09-performance.md), "A higher resolution on the RG DS Plus".

The RG DDS has larger panels, where the screens stand at 1200x720 and 960x720, exactly 3x. The app
knows it by these two sizes (`app/jni/app.cpp`, `rg_dds`). Its default there is `native 1`, and its
default lever is 0, because the top panel has the 3DS screen's own shape and leaves no bars. Twice
that size, each panel pixel the mean of 2x2, was tried on 2026-12-17: it cost 1.66 instead of
0.53 ms of GPU time a guest frame in the boss replay, with as many pictures on time, but the
maintainer played it and chose 3x.

At 2x the top screen's 800 columns do not fit the panel's 640. The app reduces them with a box
filter: each panel pixel shows the mean of the image pixels under it, weighted by area.

### The full-panel view

The top screen is 5:3. The upper panel is 4:3. A 1.6x scale fits the width and leaves 48-pixel
bars above and below. The default fills the whole panel instead, with two levers:

1. **Panel lever** (lever bit 3): a title patch changes three words of the game's camera code. The
   game's view then covers 1.25 times more height and squashes it into its 400x240. The app
   stretches the top screen onto the whole panel. The scene keeps its shape and shows 25 % more
   above and below.
2. **HUD lever** (lever bit 4): the game's 2D layer (HUD, text boxes, menus) keeps its 400x240
   layout, so the stretch makes it 1.25 times too tall. The renderer finds these draws and
   squashes them back to 1:1 in the vertex shader, anchored at their own edge.

A 2D draw is a draw into the top colour buffer whose projection is orthographic: its uniform `c3`
is (0, 0, 0, 1). Its box comes from running the vertex shader on its vertices on the CPU. A box
across the whole screen (fades, black backgrounds, the title logo) stays stretched. A box in one
half is anchored at that half's edge. A box across the middle is squashed about the centre. On the
host, a spike found no torn element in 31,766 2D draws.

The CPU interpreter records which float uniforms it reads, including
the resolved addresses for relative operands. Reuse an earlier HUD
vertex's clip x and w only with the same code, descriptors, entry,
Boolean uniforms, output mapping, input registers and values for all
the float uniforms read. The mesh address and count only narrow the
search. Fitting and checking the box still use the current vertices.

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

Both levers together are the app's default value `lever 24`. `lever 0` gives the letterboxed top
screen at 1.6x. `lever 8` gives the full panel with a stretched HUD.

### Upscaling

Upscaling is nearest only. Each panel pixel shows the image pixel that its centre falls in. At
2.0x this is exact pixel doubling. There is no filter setting. A spike found that sharp sampling
of the 2D layer's linear textures gives 5-17 % more edge sharpness. It is not in the renderer
today.

The RG DS Plus scales by 1.28 x 1.6 and 1.6, so nearest gives image pixels of unequal width
there. `okarina-linux --smooth 1` draws each panel pixel as the mean of the image pixels under it,
weighted by area: a panel pixel inside one image pixel is unchanged, one across a border is a
blend. It is off, and since 2026-12-14 only this option turns it on (the in-game menu's entry is
gone); [Performance](09-performance.md) and [Audio](07-audio.md) have its cost.

`okarina-linux --shot N` writes each panel's picture once, from guest frame N on, as the panel
gets it: `shot-top.ppm` and `shot-bottom.ppm` in the run's folder. It is for comparing the scaling's
variants by eye in a replay.

## Effects the renderer does not have

The app has two modes, and the build selects the mode:

| Build | A renderer STOP | A guest STOP |
| --- | --- | --- |
| developer build (`app/build.sh <out>`), `pica-replay`, the test tools | ends the run with the STOP line | ends the run |
| every release build, every game APK that the builder makes, and `okarina-linux` (`tools/linux/build.sh`) | leaves out that one draw; the game plays on | ends the run |

In the player's mode, a draw that would stop is left out, and the renderer goes on with the next
command. The first time a kind of STOP comes, the app does four things:

1. It writes the STOP line to logcat, with "(player mode: the draw is left out, the game plays
   on)".
2. It writes a log file into `Okarina-RGDS/logs/` on Android, into the game folder's `logs/` on
   the Plus.
3. It shows a short note on the screen for a few seconds: "Part of the picture is missing: the
   renderer cannot draw it yet; the game goes on." (Android only.)
4. It draws a line over the top screen for 2.5 seconds, as after a save: "Part of the picture is
   missing." On the Plus this line is the only sign. A longer line was cut off at the top
   panel's right edge (replay on the Plus, 2026-12-14).

`okarina-linux --pica-stop-frame N` (and the app's `--ei pica_stop_frame N`) makes the first draw
at or after frame N stop, to see the mode on the device with a replay.

A kind is the STOP line without its frame number, so each kind is told once. Only draws are left
out. Every other renderer STOP, and every Vulkan failure, still ends the run.

A missing draw is a gap in the picture that the game never learns of. The game does not read its
pictures back, so its state and its save are not at risk. A guest STOP is different: the only way
on would be a made-up reply to the game, with effects nobody can predict. So a guest STOP stays a
hard stop in both modes.

## Sources

- `docs/pica-capture.md`: frame record format, write tracking, completeness check, sizes
- `docs/hle-services.md`: the game's `gsp::Gpu` requests and GX commands
- `runtime/hle/ipc_gsp.cpp`: GSP shared memory layout, GX queue, MemoryFill status
- `runtime/hle/capture.cpp`: recorder and boundary publish
- `runtime/pica/pica.h`, `pica.cpp`: command header, register file, STOP lines, Renderer interface
- `runtime/pica/draw.cpp`: draw and depth decoding, what stops
- `runtime/pica/vsh.h`, `vsh.cpp`: vertex shader translation, supported opcodes
- `runtime/pica/combiner.h`, `combiner.cpp`: combiner, fragment operations, blend
- `runtime/pica/texunit.h`, `texture.h`: texture units and decoders
- `runtime/pica/lighting.h`, `lighting.cpp`: what of fragment lighting is built and what stops
- `runtime/pica/fog.h`, `transfer.h`: fog, DisplayTransfer, TextureCopy
- `runtime/pica/replay/replay.cpp`: frame replay, memory and session state
- `runtime/pica/replay/reference.cpp`: Vulkan reference draws and readback
- `runtime/pica/replay/shaderlist.cpp`: material export
- `runtime/pica/replay/hud.h`: the 2D rule under the panel lever
- `runtime/pica/replay/main.cpp`: `pica-replay` commands
- `app/jni/blit.h`: panel placement
- `app/jni/app.cpp`: player's mode note and log
- `runtime/hle/ipc.h`: guest levers (panel)
