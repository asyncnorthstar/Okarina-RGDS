# Graphics on the RG DS and RG DS Plus

[Porting wiki](README.md) · [Graphics experiments](../pica-capture.md#completeness-of-the-frame-record)

The 3DS game submits drawing commands to a PICA200. The RG DS and RG DS Plus have a Mali GPU with a different instruction set and memory layout.
The port preserves the command order, register state and memory that each draw sees.
The [Vulkan renderer](12-vulkan.md) translates this state into operations for the Mali GPU.

| Question | Section |
| --- | --- |
| What does the game submit? | [GSP and GX](#how-the-game-talks-to-the-pica200) |
| How can another process draw the same scene? | [Frame records](#the-frame-record) and [write tracking](#write-tracking) |
| Which parts of the PICA200 need translation? | [Vertex processing](#vertex-fetch-and-draws), [fragment processing](#combiner-and-texture-units) and [transfers](#transfers) |
| How do the 3DS screens fit two 4:3 panels? | [Screens and panels](#screens-and-panels) |
| What happens when a draw uses unsupported state? | [Draw failures](#effects-the-renderer-does-not-have) |

## How the game talks to the PICA200

Two different command formats reach the renderer. A GX command requests a transfer or submits a command list.
A PICA200 command inside that list updates one or more GPU registers.
Keeping these levels separate lets the [graphics service](../../runtime/hle/ipc_gsp.cpp)
answer the game before the app finishes drawing.

### The GSP shared memory

The game maps a 0x1000-byte block that `gsp::Gpu` shares with it. The service uses three areas of this block.

| Offset | Content | Who writes it |
| --- | --- | --- |
| `+0x000` | Interrupt queue with the IDs raised by the service | service |
| `+0x200`, `+0x240` | Framebuffer information for the top and bottom screens, 0x40 bytes each | game |
| `+0x800` | GX queue with a 0x20-byte header and 15 entries of 8 words each | game |

The game puts entries in the GX queue and calls `TriggerCmdReqQueue`.
The service processes them in order. It signals the game's event when it adds an interrupt to the interrupt queue.
This block belongs to the guest. The app receives a separate stream of [frame records](#the-frame-record).

### GX commands

The low byte of entry word 0 selects the command. The table gives the 3DS interrupt for each operation.

| ID | GX command | What it does | Interrupt when done |
| --- | --- | --- | --- |
| 0 | RequestDMA | copies memory, for example from the linear heap into VRAM | DMA |
| 1 | ProcessCommandList | starts a command list (address and size) on the PICA200 | P3D |
| 2 | MemoryFill | fills up to two memory ranges with a value | PSC0, PSC1 |
| 3 | DisplayTransfer | copies a tiled colour buffer into a linear framebuffer, with format change and optional 2×1 downscale | PPF |
| 4 | TextureCopy | copies bytes line by line, with a gap after each line, no format change | PPF |
| 5 | FlushCacheRegions | flushes up to three ranges from the CPU's data cache | none |

The port's `gsp::Gpu` handler stops by name on MemoryFill. For TextureCopy it requires bit 3 in the flags word.
Bit 2 enables line gaps. Each line width and gap uses units of 16 bytes. Source and destination ranges must be disjoint.
The service raises P3D immediately and queues DMA and PPF completions.
It reports VBlank through PDC0 for the top screen and PDC1 for the bottom screen.
The app tracks [Vulkan completion and display timing](12-vulkan.md#follow-one-submission) independently.

### Command lists

A command list is a sequence of PICA200 register writes. Each command is a parameter word, then a
header word, then extra parameters, padded to a multiple of 8 bytes. The [command processor](../../runtime/pica/pica.cpp) uses these fields.

| Header bits | Meaning |
| --- | --- |
| 0-15 | Register ID in the range 0 to `0x2FF` |
| 16-19 | Byte mask. Set bit `16 + i` to write byte `i` of the parameter. |
| 20-27 | number of extra parameters |
| 31 | Consecutive mode. The register ID increases by one after each parameter. |

Some register writes are triggers. A write to `DRAWELEMENTS` (0x22F) draws,
`FRAMEBUFFER_FLUSH` makes the rendered buffers available to later readers,
and `FINALIZE` ends the list. Other registers hold textures, the vertex
shader, the combiner, fog, lighting and the framebuffer layout. Some
registers are transfer ports. The game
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

The PICA200 reads two memory regions. GPU registers use physical addresses after decoding the address fields.

| Region | Guest address | Physical address | Size |
| --- | --- | --- | --- |
| VRAM | `0x1F000000` | `0x18000000` | `0x600000` bytes |
| linear heap | from `0x14000000` | FCRAM from `0x20000000` | as the game allocates |

Translate a physical address by subtracting the physical base and adding the guest base.
Check the entire byte range before access. For example, a linear allocation at guest address
`0x14002000` starts at physical address `0x20002000`.

The game maps VRAM read-only. The guest
service performs RequestDMA and records the bytes at the destination. The app
maintains its own view of VRAM, including the colour and depth buffers that the
GPU writes. Textures, vertex arrays and index lists live in both regions.

Each screen shows a linear RGB8 framebuffer in the linear heap. The game draws
into a tiled RGBA8 colour buffer in VRAM. A DisplayTransfer converts it into the
screen's framebuffer. The 3DS screens are turned by 90 degrees, so the top
framebuffer is 240×400 in its own axes and the bottom one is 240×320.

The game draws the top screen at twice its size along the 240-pixel axis, in a 480×400 colour buffer.
A DisplayTransfer with the 2×1 downscale then halves it. This is the game's own supersampling.

## Two processes

The [native guest](04-native-execution.md) executes the game's 32-bit ARM instructions.
The 64-bit app loads the graphics driver. A pointer in the guest cannot identify the contents of a buffer in the app.
The guest therefore publishes the command and its input bytes together.

```text
32-bit guest                                      64-bit app
Game → GX queue → GSP service                     Renderer
                       │                              ↑
                       └─ command words and bytes ────┘
                          shared frame queue
```

### The frame record

The guest builds one [frame record](../pica-capture.md) as the events happen
and publishes it at the frame boundary.

| Record | Content | Written when |
| --- | --- | --- |
| `GX` | the 8 words of a GX command, as the game wrote them | before the command runs |
| `LIST` | the words of a command list | after the `GX` record of ProcessCommandList |
| Live list reference | the guest address and size of an earlier `MEMORY` payload in this frame | replaces a full `LIST` only on the [live queue](08-boundary-and-app.md#the-frame-queue) when the bytes are still valid |
| `MEMORY` | an address, a size and the bytes the GPU sees there from now on | at a DMA, a flush, or a change found by write tracking |
| `FBINFO` | the 0x80 bytes of both screens' framebuffer info | after DisplayTransfer and TextureCopy, and at the end of every frame |

The guest records the command words without decoding PICA200 registers. On a
fresh boot the renderer starts with zeroed VRAM and linear memory. It applies
each `MEMORY` record in order so the draw sees the submitted input bytes.
Rendering and transfers can also change the renderer's copy between lists.

### Why flushes are not enough

The game can rewrite a vertex buffer between draws without a cache flush.
If a renderer reads that buffer only at the end of the frame, both draws can get the second version.
The [recorder](../../runtime/hle/capture.cpp) keeps a shadow copy of the linear heap.
Before a GX command reads memory, it emits a `MEMORY` record for each run of changed 32-byte blocks.

```text
Game                      Frame record                 Renderer input
Write vertices A
Submit first list         MEMORY A, GX, LIST                     Draw with A
Overwrite with B
Submit second list        MEMORY B, GX, LIST                     Draw with B
```

Reserve space for the record header, payload and padding together.
The ARM guest can load each changed block once and write the bytes to the record and shadow.
A flush can start at any byte. Use vector operations that allow unaligned addresses and copy the tail as bytes.
Only the recorded payload has padding.

A flush must still publish the full requested range. A draw might have changed the renderer's copy.
For ranges of at least one page, the recorder can skip the shadow update when every page is already current.
That requires a previous comparison, active write protection and a clear dirty bit on each page, including both ends.

### Write tracking

The recorder uses page protection to limit comparisons to memory that could have changed.

1. Compare a newly allocated page with the shadow. Protect writable pages with `mprotect`.
2. On the first write, the fault handler marks the page dirty and restores write access.
3. Before the next GPU read, compare the dirty pages. Emit changes and update the shadow.
4. Restore protection on each clean page. Forward unrelated faults to the normal fault handler.

If two successive comparisons find their first difference on the same page, the recorder can leave it writable.
It keeps the page marked for comparison before each subsequent command, even across a frame boundary.
When the first difference moves elsewhere, the recorder protects the page again.
A state load clears this hint.

A full command list can already exist inside a `MEMORY` payload in the current record.
The [live queue](08-boundary-and-app.md#the-frame-queue) can refer to those bytes when both processes enable this format.
An overlapping change invalidates or replaces the candidate. Before GX 1, check each page again after recording the changes.
If any page is unseen, writable or dirty, emit a full `LIST`. File recordings always contain complete lists.

### Sizes

Each of the three slots in the [boundary](../../runtime/shared/boundary.h) holds 8 MiB including a 64-byte slot header.
An oversized record stops the guest by name.

At 30 FPS a record between game steps can contain only `FBINFO`.
At 60 FPS the same interval can include a draw for an [intermediate pose](04-native-execution.md#picture-in-between-lever).
The app applies every record in order, even when it keeps the previous picture on a panel.

## The renderer

[The session](../../runtime/pica/replay/replay.cpp) owns the register file, VRAM and linear memory across records.
When the command processor reaches a draw, it resolves the state and memory at that point in the list.

```text
indices and attributes → vertex shader → triangles → rasterization
                                                           ↓
textures and samplers ──→ combiner ← fragment lighting and interpolated values
                             ↓
                  fog and alpha test
                             ↓
                  depth test and blending → colour and depth writes
```

### The parts

| Responsibility | Code | Result |
| --- | --- | --- |
| Commands | [Command processor](../../runtime/pica/pica.cpp), [draw decoder](../../runtime/pica/draw.cpp) | Register writes, draw validation and vertex inputs |
| Stages | [Vertex program](../../runtime/pica/vsh.cpp), [combiner](../../runtime/pica/combiner.cpp), [texture units](../../runtime/pica/texunit.cpp), [lighting](../../runtime/pica/lighting.cpp), [fog](../../runtime/pica/fog.h) | Vertex and fragment equations with CPU evaluators for comparison |
| Shader interface | [play-glsl.h](../../tools/linux/vulkan/play-glsl.h) | GLSL 450 with explicit locations and descriptor bindings |
| Host draws | [reference.cpp](../../runtime/pica/replay/reference.cpp) | Offscreen colour and depth attachments, shader modules and graphics pipelines |
| Player draws | [replay-native.cpp](../../tools/linux/vulkan/replay-native.cpp) | Live draws, scaled attachments and [presentation](12-vulkan.md#follow-one-submission) |

### Register state and STOP lines

An ordinary register write changes only the bytes selected by the mask.
The draw checks the state it actually uses. The command processor also
checks writes with side effects as they arrive. For example, a float
uniform transfer needs a full mask, even if no draw uses that uniform.
An invalid register ID, an invalid transfer or a malformed list can
therefore stop before the first draw. A STOP identifies the affected feature and frame.
[Player mode](#effects-the-renderer-does-not-have) handles a limited class of draw errors.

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

The game uploads its vertex shader program through the shader registers.
The renderer accepts up to 512 instruction words, 128 operand descriptors and 96 float uniforms. The renderer translates the program from
this uploaded memory into GLSL 450. It keys the result by a hash of the code and the
descriptors, plus the configuration the source depends on.

Translating the uploaded program also covers changes that the game makes after it reads a file.
The shader key must describe the program as submitted. The same file can supply more than one program.

The translator supports 16 opcodes. These are `ADD`, `DP3`, `DP4`, `MUL`,
`MAX`, `RCP`, `RSQ`, `MOVA`, `MOV`, `NOP`, `END`, `MAD`, `CALL`, `IFU`, `IFC` and `CMP`. Every
other opcode stops by name. Some float uniforms come in a 24-bit format with a sign bit, 7 exponent bits
with bias 63 and 16 mantissa bits. The renderer converts them to 32-bit floats at upload.

The [vertex translator](../../runtime/pica/vsh.cpp) tracks values that can become infinite after `RCP` or `RSQ`.
A PICA multiplication of zero by infinity gives zero. An ordinary floating-point multiply can produce NaN in that case.
The translator emits a check only where an operand can be infinite. Writing a finite value clears that possibility for the register.

The translator can also merge branches with the same body.
For example, `if (a) X else { if (b) X else Y }` becomes `if (a || b) X else Y`.
This avoids translating the same call twice.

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
unit that is off reads the same. These are the rules in the [combiner implementation](../../runtime/pica/combiner.cpp).

### Fragment lighting

The [lighting stage](../../runtime/pica/lighting.cpp) produces the primary and secondary fragment colours for the combiner.
These equations describe the subset that the port implements.

1. Normalize the interpolated four-component quaternion. Rotate the local normal `(0, 0, 1)` by this quaternion.
   A normal map can supply a different local normal. The shader can reconstruct its z component from x and y.
   Moving the normalization step after the rotation would change the result.
2. For the primary colour, add global ambient light and the ambient term of each light.
   Add the diffuse term of each directional light multiplied by `max(L·N, 0)`. Clamp the sum once.
3. For the secondary colour, multiply specular term 0 by the D0 table value and add specular term 1.
   Each term can have the geometric factor `min(d / |H|², 1)`. Highlight clamping suppresses specular light when `d = 0`.

`N` is the normal, `L` the direction towards the light and `V` the normalized view direction.
The geometric factor uses `d = max(L·N, 0)` and the unnormalized sum `H = V + L`.
When `H` is zero, the geometric factor is zero.

The D0 table has 256 entries. Its input is `N·Ĥ`, `V·Ĥ`, `N·V` or `L·N`, signed or absolute.
Here `Ĥ` is the normalized half vector, or zero when `H` is zero. Each entry supplies a value and a delta for interpolation.
The output scale ranges from 0.25× to 8×.

The renderer rejects positional lights with diffuse colour, spot lights, distance attenuation, other lookup tables,
Fresnel, shadows, tangent maps and two-sided diffuse lighting.
For a zero direction vector it assumes no diffuse contribution. This is a rule of the port.
The [clean-room method](10-method.md) separates the arithmetic described by
the oracle team from the code that implements it. The lighting source cites
the team's behaviour note. That note stays in the private working repository.

### Fog, alpha test, depth, blend

| Feature | What the renderer has | What stops |
| --- | --- | --- |
| fog | mode 5 with a 128-entry table read at the fragment's depth, the fog colour, Z flip | linear fog, gas (mode 7) |
| alpha test | all eight functions, the 8-bit reference | |
| depth | test with all functions, depth write, the depth map `depth = scale × z / w + offset` | W-buffer mode, a depth test without depth read enabled |
| blend | add, subtract and reverse subtract with the 14 documented factors and blend colour, plus min and max with factors One and One | other equations and factors, logic operations |
| colour write mask | per channel | |
| stencil, scissor, clip plane, early depth | disabled | any draw that turns one on |

The renderer uses the mapped depth for the fog table and the depth test.
The colour mask controls which channels change in the destination.

### Textures decoded on the CPU

The host reference decodes guest textures to RGBA8 and uploads their mip levels.
A hit requires matching format, dimensions, mip and sampler settings, and encoded
source bytes. A write to the same address can therefore change the sampled image.
The player can request [compact uploads](12-vulkan.md#compact-texture-uploads)
for formats supported by the device.

On arm64 the [texture decoder](../../runtime/pica/texture.h) widens RGBA4 eight pixels at a time
and A4 in 8×4 rectangles. For ETC1 and ETC1A4, validate the three
differential colour channels together before writing anything, then
walk the four blocks of each tile in memory order. The arm64 path also
widens all three colour channels together.

The decoder selects the ETC1 or ETC1A4 loop at the start of each mip level.

### Framebuffers as a cache of VRAM

The [headless reference](../../runtime/pica/replay/reference.cpp) keeps RGBA8
colour and D24S8 depth/stencil attachments across draws. A flush copies
modified attachments to a staging buffer. The reference writes the tiled
bytes back to its VRAM copy when a reader needs them, the target changes
or the session saves or ends. If a draw changes a flushed buffer again,
a read of that range before the next flush stops by name. A save also
requires all changed attachments to have been flushed.

The player keeps scaled colour images across records and clears depth
at the start of each pass. [Savestates](../savestate.md#vulkan-panels-on-linux)
preserve the images, their guest addresses and pending colour writes.

### Transfers

DisplayTransfer selects what the guest wants to show. The player can retain
the colour attachment and apply the crop, rotation and scaling when composing
a panel. A [TextureCopy](12-vulkan.md#gx-texturecopy-in-free-play) can read the colour buffer before the panel shows it.
In that case the renderer must make the original guest bytes available first.

## Shader preparation

The [Vulkan converter](../../tools/linux/vulkan/play-glsl.h) prepares GLSL 450 for SPIR-V compilation.
A pipeline depends on the shader pair, vertex layout and fixed draw state.
The player prepares a [material catalogue](12-vulkan.md#build-a-catalogue) and keeps [device caches](12-vulkan.md#separate-the-caches).
A change to the shader interface can invalidate a stored snapshot.

## Development on the host first

The [headless reference](../../runtime/pica/replay/reference.cpp) accepts two sources of the same record format.
`pica-replay` reads a recording. `pica-live` receives records across the boundary.
Both paths use `glslangValidator` to compile generated stages. They reuse shader modules and pipelines within a Vulkan context.
This arrangement isolates translation and memory handling from panel rotation, input and display timing.

## Screens and panels

The 3DS has a 400×240 top screen and a 320×240 bottom screen. The renderer
first draws each game image at its internal resolution. A [Vulkan pass](12-vulkan.md#follow-one-submission)
then rotates and scales it, adds overlays and sends it to the corresponding panel.

| Device | Default internal size, upper / lower | Panel size, upper / lower | Default upper view |
| --- | --- | --- | --- |
| RG DS | 800×480 / 640×480 (2×) | 640×480 / 640×480 | 4:3 |
| RG DS Plus | 800×480 / 640×480 (2×) | 1024×768 / 1024×768 | 4:3 |

### Internal resolution

Keep the guest's memory layout, the size of the Vulkan attachments and the physical panel size separate.
The table gives upright image dimensions. [The viewport code](../../tools/linux/vulkan/panel-size.h) operates in guest orientation.
It rounds both endpoints of each interval. Two viewports that touch at one edge still share that edge after scaling.

At 2× the renderer retains both samples of a 2×1 transfer. A crop can select half the attachment.
At 1× the game image measures 400×240 or 320×240, but the attachment still has room for 480 guest columns.
For a 2×1 transfer at this resolution the [compositor](../../tools/linux/vulkan/compose.frag) averages adjacent columns in integer RGB before panel scaling.
A readback into guest memory samples at guest pixel centres. Saved panel images have their own dimensions.

### The full-panel view

The top screen is 5:3. A uniform scale of 1.6× gives a 640×384 image on the RG DS, leaving 48 rows above and below.
The default layout fills the 4:3 panel. Its vertical scale is 1.25 times the horizontal scale.

- The [camera patch](04-native-execution.md#full-panel-lever) multiplies the vertical projection scale by 0.8.
  The scene covers 25% more height. The final stretch restores the shape of the objects.
- The [HUD correction](../../runtime/pica/replay/hud.cpp) applies the inverse stretch to 2D elements.
  The game uses an orthographic projection with `c3 = (0, 0, 0, 1)` for these upper-screen draws.

The CPU runs the vertex shader to find the bounds of each element.
A full-screen fade or background still fills the panel.
An element in one half remains anchored at the corresponding edge. An element across the middle scales about the centre.

The CPU interpreter records which float uniforms it reads, including
the resolved addresses for relative operands. Reuse an earlier HUD
vertex's clip x and w only with the same code, descriptors, entry,
Boolean uniforms, output mapping, input registers and values for all
the float uniforms read. The mesh address and count only narrow the
search. Fitting and checking the box still use the current vertices.

[The app](../../app/jni/app.cpp) combines the camera bit (8) and the HUD bit (16) for the full-panel layout.
The guest applies the camera change. The renderer applies the HUD bit only with the camera change.
Interpolation controls the number of pictures independently of the layout.

### Upscaling

At 2× on the RG DS the upper image has 800 columns for 640 panel pixels.
The app reduces it with a box filter. For enlargement the default is
nearest sampling. Each panel pixel shows the image pixel under its centre.

At 2× on the RG DS Plus the upper image grows by 1.28× horizontally and
1.6× vertically. The lower image grows by 1.6× on both axes. With nearest
sampling, adjacent image pixels can cover different numbers of panel
pixels. The Linux diagnostic option `--smooth 1` selects an area average
when both axes grow. It is off by default and absent from the in-game
menu.

## Effects the renderer does not have

The build flag `OOT3D_PLAYER_MODE` controls how the app handles an
unsupported draw. The [session interface](../../runtime/pica/replay/replay.h)
defines which errors qualify.

| Build | Unsupported state on a valid draw | Other renderer or guest STOP |
| --- | --- | --- |
| developer build (`app/build.sh <out>`), `pica-replay`, the test tools | ends the run with the STOP line | ends the run |
| every release build, every game APK that the builder makes, and `okarina-linux` (`tools/linux/build.sh`) | omits that draw and continues | ends the run |

The exception applies to a `DRAWELEMENTS` trigger with value 1 and a full
mask. If the draw decoder or renderer cannot handle the state, player mode
leaves the pixels unchanged and keeps the register writes. The next draw
checks that state again. The app reports the first 32 distinct causes per
session, ignoring the frame number when comparing STOP lines. It counts
further omissions without adding new messages.

The app logs the first occurrence of each reported cause and shows `Part of the picture is missing.` on the upper panel for 2.5 seconds.
Android also shows a longer notice. On BananaOS the game directory contains the `logs/` folder.
Android uses `Okarina-RGDS/logs/`.

A missing draw can affect a later picture. For example, [TextureCopy](12-vulkan.md#gx-texturecopy-in-free-play)
can reuse a colour buffer as input. Record the first STOP even if the
visible error appears later. A malformed trigger, list or transfer, a
Vulkan failure or a guest STOP still ends the run.

## Sources

- [GSP service](../../runtime/hle/ipc_gsp.cpp), [frame recorder](../../runtime/hle/capture.cpp) and [record format](../pica-capture.md)
- [Register file](../../runtime/pica/pica.h), [transfer operations](../../runtime/pica/transfer.h) and [shader catalogue](../../runtime/pica/replay/shaderlist.cpp)
- [Screen placement](../../app/jni/blit.h), [target scaling](../../runtime/pica/replay/targets.h) and [Vulkan composition](../../tools/linux/vulkan/compose.inc)
