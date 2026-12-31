# Vulkan on Linux and Android

[Porting wiki](README.md) · [Vulkan experiments](../experiments/12-vulkan.md)

The RG DS and RG DS Plus use one Vulkan renderer for both game screens.
The [PICA200 decoder](06-graphics.md#the-renderer) turns guest commands into
draws. The renderer keeps the resulting images on the GPU. A final pass
rotates and scales each image for its panel and adds the menu and notifications.

| Target | Driver selection | Who owns the final image during display |
| --- | --- | --- |
| RG DS and RG DS Plus on BananaOS | The [launcher](../../tools/linux/vulkan/launch.sh) sets `LD_LIBRARY_PATH` and `VK_DRIVER_FILES` for the packaged PanVK driver. | The kernel display subsystem scans out a shared image on each panel. |
| RG DS on Android | The app loads Vulkan through the system. | Android presents a swapchain image for each window. |

Start with [one submission](#follow-one-submission) to follow an image from
the guest to a panel. For CPU and GPU resource lifetimes see [draw reuse](#reuse-work-at-the-correct-lifetime).
For the work done before play see [the caches](#separate-the-caches) and
[the pipeline catalogue](#build-a-catalogue).
For the relationship between [display timing and sound](09-performance.md#queue-depth-and-latency),
see the queue limits and the [measurements for both producers](../experiments/12-vulkan.md#pace-the-producers).

## Bring up one pass

Keep game rendering separate from presentation. An offscreen pass needs
the same depth precision, clip coordinates, texture sampling and blending
as a frame sent to the panels. The [headless renderer](06-graphics.md#development-on-the-host-first)
can consume the same guest records without a window or display controller.

### Check capabilities before replaying a scene

Query the device for the intended usage of each resource. A format can
support sampling and still lack filtering or vertex fetch support.

| Resource | Required behaviour |
| --- | --- |
| Attachments | Use RGBA8 colour and D24S8 depth/stencil. Depth precision affects which fragments survive. |
| Vertex input | Use scaled integer formats only when the device can fetch every required format. Otherwise expand the attributes to floats. |
| Dynamic uniforms | The player supports a minimum offset alignment of at most 256 bytes. Check the maximum binding range separately for [grouped draws](#adjacent-draws-in-free-play). |
| Linux panel images | Check the [external memory extensions](../../tools/linux/vulkan/dmabuf.h), export support for the exact usage and modifier, and DRM PRIME import for the same format, pitch and offset. |
| Linux synchronization | The Vulkan queue must export a semaphore as a sync file descriptor. The display thread must be able to wait on it. |

Report a missing requirement by name when the player has no supported fallback.

## Follow one submission

The guest produces ordered changes to GPU state and memory. The app can
choose which completed picture to show. It must still apply every record,
including those that contain no draw. A record can change which address
the screen displays. See [Graphics](06-graphics.md) for the input format.

```text
guest command lists and changed bytes
             |
       boundary slots ----> PICA register state and memory
                                      |
                    decode draws, resolve textures and meshes
                                      |
                     Vulkan graphics queue, both screens
                                      |
                        panel images indexed by address
                                      |
                    Vulkan rotation, scale and overlays
                              /                \
                     Linux DRM/KMS        Android WSI
```

1. **Resolve the destination.** For supported 2× transfers, the
   destination address selects a Vulkan colour image. Draw directly into it
   where a later blit can apply the row reversal and opaque alpha. Preserve
   depth per screen and crop per address. The title screen can show half a
   wide attachment. The last image written and the image selected by the
   guest's framebuffer information (FBINFO) can differ.
2. **Protect the inputs.** Alternate two uniform banks and protect geometry
   still in use by the GPU. Age them by submissions. Counting idle records as
   completed GPU work can release a mesh too early. When recording ahead, a
   miss can reset only a command buffer that the queue is no longer using.
3. **Submit in order.** The first ready screen can run while the CPU decodes
   the second. Give each disjoint input ranges. The final submission on the
   same queue carries the fence covering both. The player checks pending
   writes against both displayed addresses even on an idle record.
4. **Compose each panel.** [Vulkan composition](../../tools/linux/vulkan/compose.inc)
   samples the selected image, applies the crop, rotation and scale, and draws
   overlays. Game images stay on the Vulkan device.
5. **Present and measure.** Each platform tracks the two displays independently.

[Linux](../../tools/linux/vulkan/scanout-linux.inc) exports only the final
linear images, four per panel, as DMA-BUFs. DRM PRIME imports each for KMS
with its actual pitch and offset. The display code waits for the Vulkan
release sync FD before flipping. A slot becomes reusable after the replacement
flip event. Count these events for displayed FPS.

[Android](../../tools/linux/vulkan/scanout-android.inc) uses one FIFO swapchain
per `ANativeWindow`. The present lock serializes acquisition, presentation and
teardown on pause. Acquisition waits at most two 60 Hz refresh periods per
attempt so a surface callback can run. A lost surface or an out-of-date
swapchain triggers recreation. A suboptimal swapchain can still present a
valid image on a rotated panel.

With `VK_GOOGLE_display_timing`, presentation IDs link frames to actual
display timestamps. The counter falls back to submissions if timing is
unavailable, the query fails or timestamps fall behind the retained
history. A submitted image can still be waiting for display.

### Dialogue at display resolution

The live player reads the 16×16 QBF from the selected RomFS at startup,
including on a shader cache hit. The [font reader](../../runtime/pica/replay/dialog-font.h)
matches every occupied cell of a single-level 256×256 A4 texture against
the original masks. One unknown cell keeps the whole texture on the normal
path. Blank cells stay blank. Codes with the same mask share a shape.

The [atlas](../../runtime/pica/replay/dialog-atlas.h) replaces the 16×16
cells with 64×64 cells and uses linear sampling. The original UVs, advances,
colours and shadows still come from the game. The [Latin lettering](../../runtime/pica/replay/lettering.h)
covers all 199 codes in the US and European dialogue font. For additional
Japanese shapes, the player interpolates the original mask in both directions
and clamps each sample to its neighbours. The glyph cache holds at most
256 masks. A texture cache entry retains the cell codes and sampler so that
the CPU can reuse the decoded pixels immediately after staging the upload.

The [pass selection](../../tools/linux/vulkan/dialogue.h) walks backwards
from DisplayTransfer to the last draw that tests or writes depth. From the
first dialogue draw after that point, all draws move together to a second
attachment at the displayed picture size. The first draw there copies the
background with the usual crop, pair average and filter. The final panel
pass rotates the result once. If a depth dependency prevents the split, the
larger glyphs still render in the original pass. A picture already at display
resolution needs no extra pass.

The guest address retains the selected image until replaced. GX reads and
panel saves reduce the result to the original attachment size on demand.
Restoring a saved panel switches back to that size until the next draw.
See the [RG DS Plus comparison](../experiments/12-vulkan.md#dialogue-at-display-resolution).

### HUD at display resolution

The Linux player uses the dialogue pass for HUD lettering and minimaps. The
[texture matcher](../../tools/linux/vulkan/play-hud.h) checks source
dimensions, PICA format, sampler and a 64-bit FNV-1a fingerprint of each
fixed sheet. The game controls placement, animation, tint and fades.
Unknown textures and draw layouts keep the original sampling path.

The [host generator](../../tools/linux/vulkan/hud-art.cpp) draws letters,
digits, punctuation and the two minimap arrows. It requires no game files.
Action words, counters, fractions and separate key legends use 4× artwork.
[Menu lettering](../../tools/linux/vulkan/hud-menu.h) includes the
inventory headings, dungeon names, floor numbers and world map labels.
The [ocarina keys](../../tools/linux/vulkan/hud-ocarina.h) use separate
letter sprites for the five playing keys. The staff, clef, twelve song
keys and instrument come from the game.

Some controls contain both text and artwork in one sprite. The
[atlas builder](../../tools/linux/vulkan/hud-atlas.h) replaces the old
ink in a bounded part of the decoded sprite. It samples the surrounding
background underneath the new lettering. Separate bounds preserve the
arrow and ring around B on the BACK key. The 3× grid places every
original texel centre on an output texel centre. A one-texel gutter
retains linear sampling at the edges.

On the lower screen, the game draws dark shapes behind the buttons.
The [HUD pass](../../tools/linux/vulkan/play-hud.h) sets the vertex
alpha of these shapes to zero before it remaps the texture coordinates.
It checks both the source rectangle and the position on the screen.
The heart bar uses the same texture strip as the tabs and keeps its
original opacity. The button faces, lettering and icons keep their fades.

The four [name entry layouts](../../tools/linux/vulkan/hud-keyboard.h)
use one quad per keyboard. Per-key bounds leave arrows, punctuation
keys and currency symbols unchanged. The [file times](../../tools/linux/vulkan/hud-time.h)
use a dynamic 256×256 IA4 texture. The player recognises each 8×16
glyph in tiled order and preserves the slot layout. An unrecognised
glyph leaves the entire texture unchanged.

The [title matcher](../../tools/linux/vulkan/hud-title.h) recognises
57 distinct English area labels (256×32 IA8) and ten boss introductions
(256×64 IA8) in US Rev 1. The [host renderer](../../tools/linux/vulkan/hud-serif.h)
draws the serif lettering from vector paths. Area labels use shared
advances and pair spacing. Each [boss layout](../../tools/linux/vulkan/hud-boss-layout.h)
gives the position and width of each letter in the name and subtitle.
Ganon has one line. The renderer draws the dark outlines before filling
the letters to preserve overlapping serifs and leaves a transparent margin.

The host stores the 1024×128 and 1024×256 images as runs of equal
intensity and alpha. On first use the player expands just the requested
image into the texture upload buffer and caches it. The upper screen
uses a four-vertex strip for title fades. The map also draws the same
area name as two triangles on the parchment. The game controls position
and fade. Unrecognised images keep their original art. See the
[serif lettering replays](../experiments/12-vulkan.md#serif-lettering).

On mixed sheets the player keeps the original image with an edge
border. The [UV transform](../../tools/linux/vulkan/hud-atlas.h)
selects the original image or one text cell for each expanded triangle.
Mesh reuse requires the same atlas layout. The number and time pages
use the original UVs.

The player recognises [field and room minimaps](../../tools/linux/vulkan/hud-minimap.h)
on the upper display. On first use the [map renderer](../../runtime/pica/replay/hud-map.h)
traces the player's decoded texture. It follows cell boundaries for fills
and centre lines for narrow strokes. Field maps use a single opacity.
The field sheet selects a palette so that a light green road on one map
can be a solid building on another. Where a fill meets a line, the
renderer moves the fill edge under the stroke to avoid dark seams.
On the Kokiri Forest map and both Lake Hylia maps, the texture fingerprint
also selects a local correction. The renderer samples the original palette
before replacing the tree outline, stepped house and pier with paths.
On field map 17, the renderer samples the dark and light greens separately
and fills the closed regions up to the traced outline.
Room maps retain the translucent frame. Where a wall and its glow share
an opacity, the green channel separates them. The renderer preserves
short rectangular steps along straight walls. The player uploads the
result at 512×512 and keeps the original UVs. The [red and yellow
arrows](../../tools/linux/vulkan/hud-buttons.h) each occupy a separate
64×64 cell on the action sheet. The game controls their position,
rotation and opacity.
See the [minimap comparisons](../experiments/12-vulkan.md#vector-minimaps).

The player uses the original menu maps, floor plans, clouds, leather,
selection frames, hearts, carrots and item icons. All 112 inventory
icons use the game's 512×512 sheet directly. The player no longer
preloads or filters HUD images from RomFS before the first frame.
See the [text-only replay comparison](../experiments/12-vulkan.md#text-only-hud).

The derived images share the GPU cache budget with ordinary textures.
Only the source page needs a retained decoded copy for comparison. An
upload copies the temporary bytes to staging before the next decode.
Texture eviction discards the original and derived IDs together.

On the normal lower screen the player draws the entire cleared UI pass at
display size. On the upper screen the 3D scene keeps its internal size.
For nearest sampling at 2× on the Plus, the HUD classifier also supplies
the right edge of each draw in attachment coordinates. If all remaining
draws fit, the player draws only a strip along the bottom of the display.
Complementary scissors use the same full viewport for both images.
Readback reduces only the strip over the retained scene. A later draw
that covers the screen requires the full pass. Other sizes and transfer
filters keep the full backdrop. See the [device comparison](../experiments/12-vulkan.md#hud-at-display-resolution).

### Menu canvas allocations

The [menu painter](08-boundary-and-app.md#the-menu) draws at the resolution
of each panel. The upload buffer and RGBA8 image have the same dimensions as the panel.
During play, notifications use half the width and height of the top panel.
They use the same Vulkan resources as the menu on this panel.
When the menu closes, the app frees the CPU drawing buffers.
Vulkan keeps its upload buffers and images.
When the canvas dimensions change, the renderer drains the graphics queue.
It then replaces the image and updates its descriptor.
Other display slots can sample the image after the upload fence signals.

### Lower screen composition after a framebuffer switch

A [screen serial](../../runtime/pica/replay/replay.cpp) counts writes and
changes of the displayed address. At 60 FPS the app skips a
panel with an unchanged serial. A new serial can still show the same
picture. Follow the slot selected by FBINFO, even on an idle record.

On Linux with threaded flips, compare consecutive fully cleared lower
passes in [ordinary CPU memory](../../tools/linux/vulkan/lower-picture.h).
Keep at most 64 KiB of ordered inputs. Compare immutable material and
texture bindings, viewport, blend, vertex layout, indices, source bytes,
packing, live uniforms including the white-texture adjustment, and crop.
Tag the destination slot with the preceding ID only on exact equality.
Treat initial uploads and overflow as unknown. Reject lit, fogged,
indexed or instanced draws. Clear slot IDs on restore and material
eviction.

Process every draw and guest transfer. When the upper pass has already
been submitted and the lower pass has no crop, compare the new ID with
the previous ID in the destination slot. If they match and are nonzero,
keep that slot's rendered image and skip recording the same commands.
The guest's colour ranges still refer to the slot for later reads and
state saves. A match in a different slot cannot skip rendering.

Separately, omit lower composition and flip only if the selected ID
matches the last successful submission and its KMS event has arrived.
A paired lower present can also submit a waiting upper flip, so exclude
that mode. Compose again on a new surface, after restore or menu exit,
and for captures.

### Share the allocation and define both directions of ownership

A Vulkan fence marks GPU completion. The panel can still be reading that
allocation. Keep the two handoffs separate.

```text
available → Vulkan writes → release sync FD signals → KMS flips to this image
    ↑                                                       │
    └── KMS reports the flip to a replacement image ─────────┘
```

An independent ownership question concerns the guest's VRAM. A draw can
leave the latest colour bytes in a Vulkan image while a later guest command
expects to read them at a VRAM address. Track the outstanding ranges until a
reader needs the bytes or a writer replaces them.

Both players use [renderer state version 2](../savestate.md#vulkan-panels-on-linux)
to save full images, transfer modes and outstanding colour ranges.
A load requires the same attachment dimensions and 1× mode. Each new
pass clears depth.

### GX TextureCopy in free play

GX 4 can arrive before DisplayTransfer identifies the output slot. In
that case the [live renderer](../../tools/linux/vulkan/replay-native.cpp) has an ordered list of draws, including the current
uniform bank and immutable texture bindings. On an overlapping source
read, [`read_prefix`](../../tools/linux/vulkan/play-resources.h) draws just that list from its normal clear into the
private colour and depth framebuffer. It flushes texture uploads before
borrowing their command buffer. The first read allocates a host-cached
return buffer. A colour-write to transfer-read barrier, an image copy,
a transfer-write to host-read barrier, queue completion and invalidation
of the mapped range make the bytes available to the CPU. The
next pass clears from undefined layout. The prefix never acquires an
exported image or resets a presentation fence. The final pass draws the
entire list again so later draws have the original colour and depth.

After DisplayTransfer, the direct output retains the original RGBA bytes.
Finish recorded work, including any early submission, before reading its
colour image. Keep disjoint ranges of outstanding VRAM writes.
A CPU overwrite retires just its interval. A new draw pass replaces its
own range. A recycled output with surviving bytes stops on a later GX
read. Unknown alpha and copies into a pending target also stop.

A STOP may interrupt the frame after recording a pass but before
the final queue submission. On a subsequent load, discard both
recorded commands. If the first pass already went to the queue,
wait for it before resetting the descriptor pool or freeing images.
The final fence does not exist for that submission.

Both paths take the same [centre samples](../../tools/linux/vulkan/readback.h) as the original colour write-back,
reverse the rows and store ABGR bytes in 8×8 Morton tiles. A panel crop
does not crop VRAM. The existing byte copier handles line gaps and
invalidates the destination. Source write-back also invalidates cached
geometry and textures. Repeated reads without intervening draws reuse
the bytes. Ordinary passes add no GPU wait. This path covers GX 4 colour
sources. Depth reads and arbitrary sampling of live targets remain outside its scope.

## Record a draw

A command buffer refers to descriptor sets, buffers and images that can
outlive the CPU work that chose them. A cache entry is safe while its key
still identifies every resource and each reference stays valid.

### Reuse work at the correct lifetime

- **Decode.** Fast register stores are safe only for pure stores after mask
  and length checks. Preserve trigger and transfer side effects. The
  [state table](../../tools/linux/vulkan/play-draw-state.h) uses sampled registers to choose a set and checks the
  full relevant state, program and active fog table. Refresh live floats,
  texture contents, mesh selection and HUD transforms on every draw.
- **Textures.** Mark pages covering every mip. On a write, an unmarked range
  can skip the texture scan. For marked pages test exact byte overlap.
  Vertex invalidation still runs. This avoids scanning every texture for
  unrelated writes. The upload path has separate staging space and command
  recording. Wait for the upload fence before reusing either resource.
  Later draws on the same queue use a transfer-to-fragment barrier.
- **Commands.** Cache the ordered draw list with offsets, material slots,
  packing, counts, index and uniform locations, viewport and blend constants.
  Include screen, destination and ownership acquisition. Reuse still submits
  every draw. Bytes can change behind the same binding once that bank is
  safe to write.
- **Eviction.** At a record boundary drain outstanding work before recycling
  textures or meshes. Invalidate commands referencing old descriptor sets
  before resetting the pool. Independent pipeline handles survive texture
  eviction.

### Live vertex uniforms on draw cache hits

The [decoder](../../tools/linux/vulkan/replay-native.cpp) copies current
vertex constants from `gpu.vsh_floats()` into the mapped bank on each
draw. A cached shader can refer to a different camera or object position
on each use. Inspect the live projection row and refresh the interpreter's
constants when a [HUD adjustment](06-graphics.md#the-full-panel-view) needs them.

### Reusing draw configuration across viewport changes

Keep the scissor mode in the fragment configuration key. Resolve the
viewport, geometry and render target separately on each draw. A viewport
change can reuse the decoded shader and texture setup. It still changes
the dynamic viewport command and can prevent command buffer reuse.

### Expanding packed vertices

On a mesh miss, the renderer finds the smallest and largest index
before gathering the vertices. Use the same range to check each array
once and set its source pointer and stride. The entire draw uses one
layout. Fixed inputs must still equal the exact default, including the
sign of zero. Drivers without scaled integer fetch keep the float path.

The [vertex converter](../../tools/linux/vulkan/play-vertices.h) uses
scaled integer formats to preserve the numeric values of integer attributes.
A normalized fetch would map the integer range to a unit interval.

### Adjacent draws in free play

The [grouping code](../../tools/linux/vulkan/play-groups.h) can combine
up to 15 adjacent triangle draws with RGB blend factors `SRC_ALPHA` and
`ONE`. Each vertex needs its own draw's constants. The fragment shader
can use the first record only if the fragment state stays the same.
A binding holds 15 × 4,352 bytes, so devices with a uniform binding limit
below 65,280 bytes keep the single-draw path.

Require the same decoded state as the preceding draw. Exclude lit draws
and compare active fog tables. Check material slot, current textures,
vertex layout, index offset, vertex count, consecutive uniform offsets,
viewport and blend constants. Mesh offsets must follow one of the two
patterns below. Stop at a pass boundary.
Include fragment-state continuity in the command cache key because new
uniform contents can split an otherwise identical group.

The [vertex shader](../../tools/linux/vulkan/play-glsl.h) selects
the record in one of two ways.

| Geometry | Vulkan draw | Record index |
| --- | --- | --- |
| Same mesh and index range | One instance per original draw | `gl_InstanceIndex` from 0 to 14 |
| Consecutive non-indexed lists of 12 vertices each | One longer list with `firstInstance = 15` | `gl_VertexIndex / 12` |

Both paths preserve draw order. End the group if the addressing mode changes.

### Texture uploads at scene changes

Create each image and view immediately so the material can reference it.
Batch the transitions of up to 64 distinct new images and copy all mips of
each in one command. A full batch records the commands. Only flushing the
staging area submits them. A separate fence protects both staging bytes
and command buffer 2, including when a readback borrows that buffer.
Eviction and shutdown still drain work before freeing images.

### Compact texture uploads

The live player can store PICA A4 and A8 masks as R8 UNORM. The image
view supplies zero for RGB and red for alpha. It can also keep PICA
RGBA4 in R4G4B4A4 UNORM PACK16, with red in bits 15–12. Untile and
reverse the rows in both paths. Each format independently needs optimal
tiling support for transfer destination, sampling and linear filtering.
Use RGBA8 for a missing capability. The decoded image key includes
bytes per texel, which also sets the staging size and every mip offset.

### Constant colour through smoke

A transparent texel can still affect depth and destination alpha. Keep
the fragment and simplify only the work whose result is known.

The [intensity check](../../tools/linux/vulkan/play-intensity.h) requires
an IA8 texture with white RGB at every texel of every mip. The combiner
must multiply texture 0 by a constant, double and clamp RGB, subtract
another constant and then copy the result through four stages. Lighting,
fog, a nontrivial alpha test and additional inputs disqualify the draw.

For each channel, let `a` and `b` be the two constants. The CPU supplies
`max(0, min(1, 2 × a) - b)`. The fragment shader still samples alpha and
performs both alpha multiplications. Blending and depth writes stay in
place. The proof belongs to the decoded image. A new texture at the same
address needs a new check. The [white IA8 comparison](../experiments/12-vulkan.md#constant-colour-through-smoke) covers the alternative shader paths.

### Sampler bias in live materials

The PICA texture LOD bias is a signed 13-bit field with eight fractional
bits ([texture unit](../../runtime/pica/texunit.cpp)). Use the [Vulkan sampler](../../tools/linux/vulkan/play-samplers.h) when the physical device supports
the full range (`maxSamplerLodBias >= 16`) and has room for three samplers
per retained material plus the screen sampler
(`maxSamplerAllocationCount > 3 * MaxMaterials`). Match all three biases when
looking up a material. The fragment converter removes the matching
third argument of the generated texture call. Smaller limits retain
the dynamic shader operand and zero sampler bias. The uniform layout
is unchanged. Specialization is part of the stored shader source.
Reject a snapshot whose fragment stages select a different sampler mode
before accepting any of its stages or learned jobs.

Keep the bias out of the decoded image key. Two materials can sample
different mip levels of one image. Share a sampler only when the filter,
wrap mode, level limits and bias match. Release the sampler after the
last use of the descriptor sets that refer to it.

## Separate the caches

Building a pipeline can involve translating PICA state, generating GLSL,
compiling SPIR-V and invoking the device driver. Each step has its own key.
A warm driver cache can still require shader compilation and a new handle.

| Unit | Identity and lifetime in this renderer | What a hit saves |
| --- | --- | --- |
| Shader stage | Stage type and exact original source, with the converter and compiler fixed for the build | GLSL conversion and SPIR-V generation |
| Shader pair | Vertex and fragment stage indices local to this process | Duplicate pair registration |
| Pipeline variant | Source pair, fixed state and vertex layout within one compatible pipeline layout and render pass | A resident handle avoids a driver creation call |
| Material binding | Draw state and current sampled images and samplers | Descriptor setup while resources stay valid |
| Driver data | Private Mesa cache on Linux, [driver-specific pipeline cache](#preparation-on-android) on Android | May reduce the cost of a new pipeline creation |
| Learned recipe | Stage references, fixed state and packing saved on normal exit | Allows the next start to prepare a variant discovered in play |

**A portable recipe describes how to rebuild the object.** Store all inputs
that distinguish pipelines in your engine. The player uses the following key.

```text
vertex source, fragment source,
topology, cull, depth comparison, depth write, blend enable,
source/destination RGB factors, source/destination alpha factors,
RGB equation, alpha equation, colour mask, packed layout bit
```

For example, the same source pair with depth writes enabled and disabled
needs two variants. Supporting both vertex layouts for both states gives
four. A different texture alone changes the binding. A different viewport or
blend constant changes the recorded dynamic command. A changed uniform value
can use the same commands and a fresh bank. If another engine varies sample
count, target formats, specialization constants or layout compatibility, add
those distinctions. Never persist a process-local program number as identity.

The shared [converter][converter] prepares GLSL 450 for SPIR-V compilation.
Regenerate Vulkan snapshots when changing the generated source or bindings.
It assigns varying locations and three combined image samplers at bindings
0–2. Binding 3 is a dynamic std140 block shared by the stages.

The vertex shader negates `z`. Vulkan then clips at the PICA limits
`−w ≤ z ≤ 0` in guest coordinates. After division by `w`, the viewport
maps depth from `offset` to `offset − scale` in either direction.

If either endpoint is outside [0, 1] or their difference loses precision,
the viewport passes `−z/w` to the fragment shader. The shader applies the
scale and offset before it limits the result to [0, 1] for D24.
Fog uses the same depth. The USA title capture at frame 50 uses this
path with a scale of −1 and an offset of −1/32768.

Keep offline conversion and live misses on the same code path.

### Persistence and memory

Count allocated space separately from the bytes used in one draw. The
[player limits](../../tools/linux/vulkan/scene.h) allow 1,536 draws per
record. The two uniform banks alone reserve 2 × 1,536 × 4,352 bytes, or
12.75 MiB. Increasing the draw limit also grows the descriptor pools
and several arrays. The [geometry arena](../../tools/linux/vulkan/geometry.h)
reserves another 24 MiB. The [upload buffer][queue] reserves 8 MiB.
Leave room for textures, attachments, driver allocations and the guest.

The [local snapshot][cache] is private to a trusted build. The [Linux
launcher](../../tools/linux/vulkan/launch.sh) hashes the player, guest,
game executable and PanVK library. A changed
identity or damaged snapshot starts fresh. Check the size, CRC, source and
word lengths, stage indices and learned count before publishing any entries.
On normal shutdown write a temporary file, flush, sync and rename. An
interrupted session may lose newly learned states. The CRC detects accidental
damage. The file holds at most 16 MiB and 256 learned recipes.

## Build a catalogue

The player can predict pipelines from the imported game before starting
the guest. This keeps compilation out of the interval between a game
step and its next audio block. A prediction describes a possible draw.
It cannot prove which path the game will take.

1. Read materials **before** deduplicating shader source. Preserve the
   mesh attributes, pass overrides and fixed state at each use. Include
   material templates created by game code.
2. Match each mesh to compatible vertex layouts. Generate a recipe for
   each supported combination of shader pair, fixed state and layout.
   Keep the origins of shared shaders so ranking can consider all uses.
3. Rank likely first uses. Keep a bounded set of pipeline handles and
   build the rest to populate the driver cache. Release transient handles.
4. For an unseen supported draw, build the missing pipeline synchronously
   and learn its recipe for the next start. Unsupported PICA state follows
   the [draw error rules](06-graphics.md#effects-the-renderer-does-not-have).

### Preparation in the Linux package

The launcher passes the imported RomFS byte range and the directory that
contains `code.elf` and the caches. The [device catalogue](../../tools/linux/vulkan/live-catalog.cpp)
uses the same material decoder as the [host exporter](../../runtime/pica/replay/shaderlist.cpp).
It also reads mesh attributes and executable templates. The player displays
progress as it reads materials, compiles stages and creates pipelines.

The material walk uses 1,024 temporary slots for successful translations.
A hit compares every register and value in order, then applies the result
to the current material row. A collision, a failed translation or a missing
allocation falls back to decoding. Code templates use a separate path.

### Schedule the work

The shared [preparation queue][queue] separates the order of resource
allocation from the order of compilation.

- Assign shader pairs and pipeline slots on the render thread in catalogue
  order. Keep the first 768 ranked recipes when available. Each state slot
  can also retain the other vertex layout. Add the white-texture variants
  after the ranking step so they do not displace a ranked entry.
- Promote a queued transient job if a learned recipe requests the same
  state and layout. Each variant needs only one compilation.
- In parallel mode, give workers the first job for each shader pair before
  repeat uses of that pair. This lets several workers prepare different
  materials while the driver builds its cache.

### Preparation on Android

The RG DS app prepares pipelines before play when it has the game
executable and RomFS. Without both inputs it compiles on demand and can
still reuse a compatible driver cache.

The [Android adapter](../../app/jni/vulkan_android.cpp) supplies the game paths
and renderer options for one run. The app builds the catalogue directly from
the APK range or local files and compiles GLSL with the NDK's shaderc. The
activity polls progress until the render thread can start the guest. The
private SPIR-V snapshot is keyed by the app library and game executable.
The separate `vulkan-driver.bin` contains a CRC and up to 64 MiB from
`VkPipelineCache`. Its version, GPU vendor, device and pipeline cache UUID
must match before import. Each file is replaced atomically.

On Android with a Mali-G52, the boot workers expand the register reset
loop into constant stores and run shaderc's performance optimizer on the
shared vertex stages. The compiler can then remove calculations for unused
outputs. When stages need compilation, the pipeline queue moves the first
use of each shared vertex module to the front of the material order.
This reduces concurrent driver work on the same vertex module.
Slot allocation and learned jobs keep their original order. Fragment
shaders and synchronous misses during play keep the default compiler
options. The driver cache uses a different CRC seed for optimized
vertices to keep the previous pipelines out of the new cache. Other
drivers keep the original seed. See the [RG DS timings](../experiments/12-vulkan.md#rg-ds-vertex-compilation).

## Pace the producers

A fast GPU cannot produce a missing guest pose or refill the audio device.
The game steps at 30 Hz. Optional intermediate poses target 60 Hz on the
upper panel while the lower panel normally receives 30 pictures per second.
Track guest steps, optional poses, published records, submissions and flips
separately. A fast average can hide a burst of missed poses.

A free boundary slot allows direct recording. If it is busy, the guest
records locally and copies the result at publication. Publish only after
writing the header and payload. The [Linux launcher](../../tools/linux/vulkan/launch.sh)
balances queue depth against audio continuity.

- The [audio device](../../app/linux/audio_alsa.cpp) waits for the initial
  fill once. The wait ends at most 750 ms after the first block arrives,
  or earlier on pause or shutdown. Playback never waits for a refill.
  Each source block holds 160 stereo samples at 32,728 Hz, about 4.89 ms.
  Output runs at 48 kHz.
- With at least 14 unread source blocks, limit publication to two outstanding
  records to reduce input delay. Below that reserve allow all three slots
  so the guest can reach its next audio write.
- With a 22-block target the player normally requires 16 unread blocks for
  an optional pose. It can accept one step at 15 after two ready steps with
  time to spare. Other configurations use eleven.

A slow driver call can block the renderer, fill the queue and stop the
guest before its next audio write. A slow guest can also leave the GPU
idle. See [performance](09-performance.md) for the timing relationships.

## Sources

| Work to adapt | Implementation in this repository |
| --- | --- |
| Display and timing | [Composition](../../tools/linux/vulkan/compose.inc), [Linux KMS](../../app/linux/kms.cpp), [Android WSI](../../tools/linux/vulkan/scanout-android.inc), [ALSA](../../app/linux/audio_alsa.cpp), [guest capture](../../runtime/hle/capture.cpp) |
| Translation and draws | [Live decoder](../../tools/linux/vulkan/replay-native.cpp), [GLSL conversion][converter], [stage compiler](../../tools/linux/vulkan/play-shader.cpp), [draw layout](../../tools/linux/vulkan/scene.h) |
| Submission and lifetime | [Queue and recordings](../../tools/linux/vulkan/boss-vk.c), [game loop](../../tools/linux/vulkan/game.inc), [DMA-BUF](../../tools/linux/vulkan/dmabuf.h), [geometry](../../tools/linux/vulkan/geometry.h) |
| Preparation | [Material exporter](../../runtime/pica/replay/shaderlist.cpp), [device catalogue](../../tools/linux/vulkan/live-catalog.cpp), [host catalogue](../../tools/linux/vulkan/rom-recipes.py), [worker queue][queue], [snapshot][cache] |

[converter]: ../../tools/linux/vulkan/play-glsl.h
[cache]: ../../tools/linux/vulkan/play-cache.h
[queue]: ../../tools/linux/vulkan/play-resources.h
