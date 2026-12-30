# Vulkan experiments and measurements

[Experiment index](index.md) · [Vulkan architecture](../architecture/12-vulkan.md)

These results describe the recorded builds, drivers and workloads. Some controls
use renderers and options from earlier builds. The [porting wiki](../architecture/12-vulkan.md)
describes the paths in the player.

A renderer can finish a replay in 20 ms per frame and still lose sound for seconds
when somebody starts a new game. We saw both on the same Mali-G52. The replay
already had every pipeline it needed. The player had to discover them while the
guest and audio device were running.

The first RG DS Plus trials below used the prototype at `9d26d56` on
2026-12-21 and 2026-12-22. The regular Linux package added Vulkan for
USA on 2026-12-23. Those trials predate Vulkan-only presentation.
The [experiment log][log] has the individual controls, build
options and raw counts.

| If you are working on… | Start here |
| --- | --- |
| Device results and gaps for the recorded builds | [Presentation checks](#presentation-checks) |
| A first Vulkan prototype | [Bring up one pass](#bring-up-one-pass) |
| Missing images, corruption or stale frames | [Follow one submission](#follow-one-submission) |
| Expensive draw calls or CPU stalls | [Measure the work per draw](#measure-the-work-per-draw) |
| Hitches on the first visit | [Separate the caches](#separate-the-caches) |
| Preparation from a different game's assets | [Build a catalogue](#build-a-catalogue) |
| Audio dropouts or a misleading FPS counter | [Pace the producers](#pace-the-producers) |
| A comparison on another device | [Run a controlled comparison](#run-a-controlled-comparison) |
| A specific regression | [Diagnose a regression](#diagnose-a-regression) |

## Bring up one pass

Keep the existing renderer as a reference. Start with a synthetic image and
a predictable operation such as rotating, scaling and setting alpha. Compare
every pixel against a CPU implementation. Add one recorded draw stream, a
sequence with changing data, both screens, then the live producer and audio.
Each step exposes a different cost.

| Experiment on the Plus | What the measurement includes | What it leaves open |
| --- | --- | --- |
| [Panel pair][panel] | Two textured draws, submission through completion. Vulkan graphics 1.776 ms. The storage-buffer compute version took 4.791 ms in a separate series. | Changing inputs, synchronization with the game, actual display rate |
| [Two-screen replay][two] | Both screens and transfers, early submission, about 19.95 ms per warmed record in the lightning window | Guest, sound, first use, final blit, scanout |
| [Fixed encounter][fixed] | Guest, audio and KMS, with a known resource set. Two trials reached 59.89 and 59.88 upper FPS. The slowest seconds had 54 and 52 pictures. | New materials, other scenes and a long session |
| [Free play][final] | Boot, arbitrary supported draws, learned state, both panels and ALSA. The full Boss Rush replay reached 58.787 upper FPS. | Untested effects, full-game correctness and performance on other devices |

### Establish which driver is running

BananaOS 0.7.0 on the RK3568 Plus had no system Vulkan loader or ICD.
The experiment used a private loader and PanVK 26.1.6. PanVK warned about
non-conformance. The launcher scopes `LD_LIBRARY_PATH` and `VK_DRIVER_FILES`
to that process. Check the Vulkan device name inside the player to catch
unintended software rendering.

The shell and game launcher also gave different clock profiles. Direct SSH
trials at 200 MHz GPU would have distorted a comparison with shelf launches
at 800 MHz. Record clock limits, cooling state, temperature, power source
and available memory during play. Alternate controls and candidates in both
orders. Recheck after the device heats up.

To try the synthetic test from the repository root, use a Linux compiler,
glslangValidator, Vulkan headers and the loader. Set `CC`
for the target when cross-compiling. Run the binaries on the target with
the intended drivers. The Vulkan binary defaults to the compute path.

```sh
sh tools/linux/vulkan/build.sh
build/vk/panel-vk draw
build/vk/panel-vk
```

### Check capabilities before replaying a scene

| Check on the target | What the Plus implementation assumes |
| --- | --- |
| Attachment formats | RGBA8 and D24S8. In the [three-frame control][draw], changing to D16 changed all three outputs. Establish a matching reference before timing. |
| Vertex and uniform inputs | Check every packed format for vertex-buffer support. The player requires dynamic uniform offset alignment of at most 256 bytes. Recompute the stride if your device needs more. |
| External images | [dmabuf.h][external] lists the explicitly enabled dependencies for this Vulkan 1.0 driver. Check exportability for the actual image usage and modifier, then test DRM PRIME import for KMS. |
| Synchronization | Probe the Vulkan fence path first. Test semaphore FD export and the Linux flip thread’s wait separately. |

Fail a capability check with the missing feature's name or select a
separately verified backend. Forcing a version string did not establish
support in our driver tests.

## Follow one submission

The [submission sequence](../architecture/12-vulkan.md#follow-one-submission)
defines which guest images should appear and which events count as completed
presentations. Use the same event source for each side of a comparison.

### Presentation checks

On 2026-12-28 the [packaged Linux player](../../tools/linux/vulkan/README.md#vulkan-only-presentation-on-the-plus)
replayed the first 6,000 Kokiri frames on the RG DS Plus with USA Rev 1,
2×, adaptive 60 FPS and warm caches. Both the control and the Vulkan
presentation path reached 59.047 upper and 29.829 lower FPS. The longest
upper gap grew from 116.673 to 133.345 ms at startup. The Vulkan run
delivered all 20,451 audio blocks without logged loss or timeouts.
Neither timed run took screenshots.

The package also loaded a diagnostic state at frame 3,250 and reached
3,700. At 3,600 both panels matched the run that continued after the
save byte for byte. The lower image was black. The synchronous save
exceeded the normal 5 s timeout. A diagnostic build saved with a 30 s
timeout and 6.47 s of inserted silence. This test leaves asynchronous
saves during play untested.

In a separate 700-frame run with `--shot 500`, waits around file selection
coincided with 4.33 s of inserted silence. A repeat produced identical
images without silence. The cause remains [open](../open-points.md#linux-bananaos).
Other resolutions, regions and longer routes still need checks on this
presentation path.

The [host display test](../../tests/tools/vulkan-display.sh) exercises Vulkan
composition. The Android swapchains still need [hardware checks](../open-points.md)
on the RG DS and RG DDS for orientation, menu overlays, pause, resume and
frame pacing. The earlier Android measurements below used a different final pass.

### Dialogue at display resolution

On 2026-12-29 the RG DS Plus replayed the USA Rev 1 Kokiri recording from
a state at guest frame 5201 through 6200. Each variant used the same guest,
state, input script, save copy, private driver, 2× renderer, lever 1048
and sound. BananaOS launched the players from an isolated replay folder.
Each player first took a screenshot in a separate run. The two timed runs
used warm shader caches, adaptive 60 FPS and no screenshots.

The control was `18f8f69`. The [dialogue pass](../architecture/12-vulkan.md#dialogue-at-display-resolution)
used 64×64 cells and a 1024×768 picture. The table uses the completion
times of upper KMS flips after two seconds of warm-up. CPU is mean renderer
thread time per record over the same guest frames 5400–6200. RSS is the
app process at the end of the measurement window. It excludes some GPU
memory. Available memory is the lowest system sample taken once per second.

| Player | Upper FPS | Longest gap (ms) | CPU (ms) | App RSS (KiB) | Available (KiB) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Control 1 | 59.930 | 33.349 | 2.071 | 67,716 | 526,348 |
| Control 2 | 59.930 | 33.338 | 2.099 | 67,804 | 525,544 |
| Dialogue 1 | 59.930 | 33.343 | 2.183 | 68,368 | 507,816 |
| Dialogue 2 | 59.930 | 33.339 | 2.183 | 68,328 | 510,880 |

- Each run had one interval over 20 ms, at the same upper flip. The lower
  picture stopped changing after the first 0.32 s. All four runs delivered
  all 3,405 audio blocks with no silence, underruns, xruns or timeouts.
- Each dialogue run uploaded eight pages and used the extra pass 496 times
  on the upper screen. At frame 5332 the first page cost 8.27 and 8.31 ms
  of total renderer CPU time, compared with 3.11 and 3.06 ms. During the
  dialogue at 5937–6004 the mean rose from 2.21 to 2.38 ms per record.
- An intermediate build kept all eight decoded pages on the CPU and ended
  at 75,536 and 75,524 KiB RSS. Reusing the scratch space after upload
  produced the same screenshot byte for byte.
- At frame 6000, 17,804 upper pixels differed from the control, all within
  x = 141–775 and y = 619–693, the two lines of dialogue. The lower picture
  matched exactly. The runs tested English text in this scene. The host
  also matched the masks of all 199 US and European codes and all 3,757
  Japanese codes against the corresponding imported fonts.

### HUD at display resolution

On 2026-12-29 the RG DS Plus (RK3568, BananaOS, PanVK) replayed two
sections of the USA Rev 1 Hyrule Field recording from 2026-12-13. The
control included the 64×64 dialogue font. The [HUD player](../architecture/12-vulkan.md#hud-at-display-resolution)
also drew hearts, action buttons, the bow, counters and the field minimap
at 1024×768. The Linux player SHA-256 prefixes were `a7250cb61c68` and
`f6dfcb471a0b` respectively. Both used guest `8f612502ba18`, the same
driver, sound, recorded input and a fresh copy of the saved data for
each restore in a private replay folder.

The first restore ran from guest frame 4021 through 4720, on foot and
mounting. The second ran from 7401 through 8000, riding. Each player
ran each section twice with warm caches, adaptive 60 FPS,
`--lever 1048 --native 2` and no capture. The rates and longest upper gap use completed
KMS flips after two seconds of warm-up on each panel. CPU is the mean
renderer thread time per record over 4160–4720 and 7540–8000 respectively.
RSS is the app measurement at the end of the interval. It excludes some
GPU allocations.

| Scene | Player | Upper FPS | Lower FPS | Upper gap (ms) | CPU (ms) | RSS (KiB) |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| On foot | Control 1 | 59.999 | 29.999 | 16.760 | 4.185 | 71,600 |
| On foot | Control 2 | 59.999 | 29.999 | 16.752 | 4.122 | 71,604 |
| On foot | HUD 1 | 59.999 | 29.999 | 16.752 | 4.441 | 76,372 |
| On foot | HUD 2 | 59.999 | 29.999 | 16.736 | 4.511 | 76,112 |
| Riding | Control 1 | 58.862 | 29.936 | 33.338 | 4.686 | 71,608 |
| Riding | Control 2 | 58.735 | 29.936 | 33.346 | 4.684 | 71,588 |
| Riding | HUD 1 | 58.862 | 29.936 | 33.352 | 5.168 | 76,020 |
| Riding | HUD 2 | 57.978 | 29.873 | 33.374 | 5.048 | 75,852 |

- Each HUD run uploaded six pages once. Mean app RSS increased by
  4.5 MiB on foot and 4.2 MiB while riding. The lowest available
  memory sample in the HUD runs was 449,232 KiB.
  All eight runs delivered all audio blocks (2,383 or 2,042 per run)
  without underruns, inserted silence, xruns, drops or timeouts.
- During riding, full backdrops on both displays gave 52.294 and 52.167
  upper FPS. Drawing directly into the cleared lower display gave 53.430
  twice. Limiting the upper pass to the 224 rows occupied by the HUD
  gave 56.209 twice. Specializing the two composition shaders gave
  58.483 and 58.736 with the same pixels on both displays. The table
  includes the final artwork for all 23 English action labels.
- Separate fixed-pose captures at 4034 and 7413 matched outside the
  minimap and button corners on the upper display. The first control
  capture on foot recorded a guest timeout and 24,311 frames of silence.
  The HUD capture on foot recorded 2,711 frames of silence.
  These short runs include startup and readback and were excluded
  from the timing comparison.

The [Kokiri dialogue replay](#dialogue-at-display-resolution) exposed a
separate cost. Player `d4adcf24f623` drew the lower screen 500 times
while the lower picture stayed still. Upper throughput fell to 56.369
and 55.410 FPS. Reusing the image on an exact match in the same slot
reduced the lower passes to two. The final player reached 59.930 FPS
twice, matching the dialogue control. The longest upper gaps were
33.342 and 33.336 ms. Renderer CPU time over 5400–6200 averaged
2.140 and 2.162 ms per record. Both runs delivered all 3,405 audio
blocks without loss or timeouts. Both panels at frame 6000 matched the
dialogue control byte for byte.

#### Soft item filter

The Plus timings above predate the [soft item filter](#soft-item-filter).
On 2026-12-29 a host Vulkan replay substituted each of the 112 occupied
item rectangles in turn for one lower-screen icon. All 112 crops of
178×178 pixels matched the soft preview byte for byte. At frames 4034
and 7413 the normal draws matched the previous player outside the
item regions on both panels.

Three host runs of frames 4021–4260 switched between 32 item slots
while mounting. The first used the normal cache. The second forced
texture eviction at 4089, 4161 and 4217. All 720 crops in each run
matched a control that rebuilt textures every frame.

For the two fixed poses, the Items page grew from 528×688 to 864×688
and the Health page from 528×384 to 528×496. This adds 1,161,216 bytes
of RGBA pixels before driver alignment. Each new item transfers 170×170
pixels including its border. The upload buffer remains 8 MiB. Additional
pages depend on the sequence of equipment changes.

#### Lower screen buttons and world map

On 2026-12-29 the RG DS Plus replayed the same two Hyrule Field sections
with the soft item player `fa3cdb92c256` and the [lower HUD](../architecture/12-vulkan.md#hud-at-display-resolution)
player `8cb5d86fc718`. Both used guest `8f612502ba18`, warm caches,
the same input and fresh copies of the saved data. Each row is one run
without capture. The KMS and CPU windows match the HUD trials above.
Start is the time from invoking the launch script to the first upper
flip. RSS is the app measurement at the end of the interval.

| Scene | Player | Upper FPS | Lower FPS | Upper gap (ms) | CPU (ms) | Start (s) | RSS (KiB) |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| On foot | Soft items | 59.999 | 29.999 | 16.724 | 4.669 | 4.827 | 76,276 |
| On foot | Lower HUD | 59.999 | 29.947 | 16.754 | 4.477 | 4.676 | 84,976 |
| Riding | Soft items | 58.736 | 29.936 | 33.341 | 5.125 | 3.730 | 76,112 |
| Riding | Lower HUD | 58.735 | 29.999 | 33.347 | 5.092 | 4.697 | 86,196 |

All four runs delivered every audio block without underruns or timeouts.
The new player uploaded all nine HUD pages once per run. Compared with
the six old pages, the enlarged and additional images cost 7,849,984
bytes before driver alignment. The 45 filtered rectangles occupied
5,458,176 bytes on the CPU. The smallest available memory sample in
the two new runs was 471,964 KiB.

Filtering the six source files in isolation took 2.724 and 2.698 s
on one thread and 0.880 and 0.871 s on four threads. Both produced
identical pixels. In the new player the same preparation took 892 ms
on foot and 915 ms riding before the guest started. Shader preparation
also varies. On foot it took 3.12 s for the control and 2.18 s for the
new player. The riding runs both took 2.17 s for shaders.

Separate captures at frames 4034 and 7413 matched the control byte for
byte on the upper screen. The lower screen showed the nine button
faces, the map and its markers, and the active and spent carrots when
riding. The control capture on foot recorded 289 frames of silence.
The other three captures had no underruns. On the host, both screens
matched the corresponding preview exactly in both poses. For all six
filtered sheets, preloading, filtering on first upload and uploading
again from the in-memory cache gave identical pixels. Changing one byte
in each encoded sheet prevented a match.

#### Transparent button edges

The stone faces left dark rectangles and rings around the controls.
Isolating the Health sprites in the same host replays identified three
separate backings. The corner buttons use the strip at (120, 0), X and
Y use the disc at (472, 136), and the tabs use the strip at (64, 56).
Making the entire last strip transparent also changed the background
behind hearts and carrots. The fix selects triangles by source rectangle
and lower panel position before remapping their UVs.

On the RG DS Plus, player `57dfd5286e19` changed 40,148 lower pixels
relative to `8cb5d86fc718` at each of frames 4034 and 7413. All changes
were confined to the button backings. The upper images matched byte
for byte. The mean brightness along the left edge of View rose from
16.7 to 62.5 on a scale of 0–255 (columns 0–4, rows 35–139). Neither
capture recorded an audio underrun or timeout.

#### Transparent status bar

The same Hyrule Field replays showed that the hearts and carrots share
one backing. The lower Health mesh stretches a 1×38 strip at (70, 56)
over a 192×38 rectangle at (64, 0) in the game's 320×240 coordinates.

On the RG DS Plus, clearing that backing in player `97ce25b0c267` changed
41,896 pixels on foot at frame 4034 and 60,555 riding at frame 7413
compared with `57dfd5286e19`. All changes were within columns 205–818
and rows 0–121 of the lower 1024×768 panel. The magic meter on foot
and both upper captures matched byte for byte. Neither run logged an
audio underrun or timeout.

#### Area titles and inventory tabs

The US Rev 1 scene archives contained 77 English title entries and 57
distinct 256×32 IA8 images. The host test checked all 77 fingerprints,
decoded and enlarged every distinct image, then changed one encoded
byte in each and confirmed that the matcher rejected the altered images.

The Linux Vulkan host replay compared the previous transparent status
bar build with the new player at 1024×768. Hyrule Field at records 2709,
2753 and 2789 covered the fade in, full title and fade out. Temple of Time
at 994 and Market at 5317 used the same filter. All five lower images
matched byte for byte. At Market a full-screen effect follows the title
and moves into the display pass with it. Outside the caption, channel
values changed by at most 3 on a scale of 0–255. A control that kept
the new pass and cleared only the title texture differed from the new
image only within columns 412–610 and rows 612–670.

The host replay opened Items, Map and Gear in Hyrule Field and the dungeon
map in the Deku Tree. At records 2859, 2989, 3119 and 2049 respectively,
the lower panel changed only in columns 205–818 and rows 634–767.
The upper captures matched byte for byte. Both panels in the normal
Hyrule Field replays on foot and riding also matched the previous build.

On the RG DS Plus, player `a91794c3d64e` restored frame 2741 for the
Hyrule Field title and frame 2801 for the Items screen. Both panels
matched byte for byte between the first and second device captures at
frames 2754 and 2860. With an empty replay cache, shader preparation
took 117.40 s. The first field run recorded one guest timeout, one app
timeout and 50,028 frames of silence. The repeat with the prepared cache
took 2.00 s for shaders and had no timeout or underrun.

The two inventory captures recorded 12,897 and 11,937 frames of silence.
With the same state and input, a third run without capture recorded
12,897 frames of silence at 48 kHz (269 ms). None of the three runs
timed out. The test did not compare the previous player on this route,
so it cannot attribute the gap to the tabs.

The first title filter rounded the stroke ends. A second host comparison
replaced it with the dialogue lettering. All 77 scene entries matched
their names. Each of the 57 distinct labels had a transparent margin,
including the longest names. Changing one byte in each source made the
matcher reject it. At the same five title records, changes on the upper
panel stayed inside the caption. At record 2753 in Hyrule Field the
changed pixels occupied columns 348–673 and rows 612–682. All five
lower images matched the first filter byte for byte. Both panels also
matched on foot, on horseback and in Items at records 4033, 7412 and 2859.

#### Inventory labels and boss introductions

The US Rev 1 host replay compared Items, the world map, Gear and the
Deku Tree map at records 2859, 2989, 3119 and 2049. The lower captures
show the new BACK button and selection corners, including the turquoise
border around equipped gear. All three upper titles use four times the
source dimensions. Gear and Items draw before the last depth-tested
geometry and stay in the 2× guest pass. Map draws in the display pass.
Both panels matched the previous player byte for byte in the five area
title captures and at records 4033 on foot and 7412 on horseback.

The host matched all ten boss images and rejected each after a one-byte
change. All 57 distinct area titles still rendered byte for byte as
before. In the Barinade replay through frame 5650 the HUD upload count
rose from seven to eight. Only the upper panel changed, with 49,504
pixels in columns 250–768 and rows 541–676. Replaying frames 5638–5650
gave the same final image.

The action sheet had Jump and Drop reversed. The generated labels now
match the source cells at (0, 184) for Jump and (64, 148) for Drop.
This check compared the cells directly. The replay did not trigger
either action.

#### Serif lettering

The dialogue lettering removed the serifs from area names and boss
introductions. The host now draws both from vector outlines. The
Linux build generated the same title data for the host and ARM player.
All 77 scene entries and ten boss images matched their labels. Changing
one byte in each source made the matcher reject it. The 67 distinct
images expanded pixel for pixel to the preview, with transparent margins.

The host replay compared the previous dialogue lettering with the new
serifs. The table gives the bounding box of all changed pixels on the
upper panel, with inclusive coordinates. The lower images matched byte
for byte. The original game controlled the fade in both builds.

| Scene | Last record | Columns | Rows |
| --- | ---: | --- | --- |
| Hyrule Field | 2709 | 347–674 | 612–682 |
| Hyrule Field | 2753 | 347–675 | 612–682 |
| Hyrule Field | 2789 | 340–682 | 611–683 |
| Temple of Time | 994 | 291–727 | 611–682 |
| Market | 5317 | 410–611 | 612–673 |
| Barinade | 5650 | 251–768 | 544–676 |

Both panels matched the previous player on foot, on horseback and in
Items at records 4033, 7412 and 2859. The ARM player grew from 18,423,248
to 20,000,832 bytes. The Linux package grew from 11,631,165 to 12,473,584
bytes. These are file sizes. First use and memory pressure still need a
device run.

#### Menu lettering

The US Rev 1 host replay compared the serif area and boss build with
the new menu lettering. Records 2859, 2989 and 3119 show the upper
Items, Map and Gear headings. Gear and Items still use the 2× guest
pass because a depth test follows them. The world map also drew
Hyrule Field as six triangle-list vertices instead of a four-vertex
strip. Accepting that layout for area names on the upper panel enabled
the same lettering on the parchment. The lower map showed Kokiri Forest.
Record 2049 showed Inside the Deku Tree and floors 3F through B2.

The upper Save and Options headings changed at records 2069 and 2159.
The host checked Enter Name, Select File, Copy File and Erase File
directly on the generated sheet. File selection and name entry at
records 599 and 769 did not draw these headings. Both panels matched
the earlier build in those two scenes, on foot (4033) and on horseback
(7412). The lower buttons matched pixel for pixel in all ten scenes.
The 57 area images and ten boss images retained identical encoded runs.

On the Deku Tree replay (1700–2049), generating every new label at 4×
raised the texture counter to 34,118,660 bytes. The 32 MiB eviction
threshold caused another upload of several sheets. Using 3× for the
extra headings and lower map labels kept the counter at 31,954,948 bytes
and preserved the 4× inventory titles. The table counts texture uploads
over the same 350 records. The counter measures the texture budget,
not the resident memory of the player.

| Version | HUD uploads | All uploads |
| --- | ---: | ---: |
| Earlier build | 11 | 136 |
| All new labels at 4× | 18 | 199 |
| Mixed 3× and 4× | 11 | 136 |

The host and ARM builds generated identical artwork. The ARM player
grew from 20,000,832 to 23,925,472 bytes. The package grew from
12,473,584 to 12,715,306 bytes.

The maintainer spotted straight cuts at the plaque corners on the Plus.
Fitting the half-alpha contours of the nine US Rev 1 headings gave a
corner radius of about 6.7 source texels. The generator uses 6.75 for
the rim and 5.75 for the inset. A comparison with build `cffe3395c3bc`
found changes only at the four corners of each heading. In the ten host
replays above, all lower panels matched byte for byte.

#### Original item icons

The maintainer chose the original 3DS item sheet for all 112 icons.
The host replay compared direct sampling with the unfiltered preview,
which copied the same sheet into a larger texture with a one-pixel
border and adjusted the texture coordinates.

Both panels matched byte for byte on foot (4033), riding (7412), in
Items (2859), on the world map (2989) and in the Deku Tree (2049).
In Gear (3119) the upper panel also matched. On the lower panel,
differences were confined to the small icons in rows 506–607. Of the
7,352 changed pixels, 7,238 differed by one level, 112 by two and two
by three, using the largest absolute channel difference per pixel.

Compared with the [soft item filter](#soft-item-filter), HUD uploads
fell from six to five in both Items and Gear. The number of display
passes stayed the same in all six replays. These are host observations.
First use and audio still need a device check.

#### Ocarina controls

The US Rev 1 host replay opened the ocarina from Hyrule Field with
a touch at (25, 210) in frames 4032–4037. The comparison used four
short replays at 1024×768 per panel. The A and R tests each started
from the same state and pressed one key in frames 4126–4133.

| Lower screen | Last frame | HUD uploads before and after | All uploads before and after |
| --- | ---: | ---: | ---: |
| Playing keys | 4159 | 3 | 80 |
| A pressed | 4135 | 3 | 80 |
| R pressed | 4135 | 3 | 80 |
| Song list after a touch at (289, 219) | 4249 | 3 | 79 |

The upper images matched byte for byte in all four comparisons. On
the lower panel all changes were inside the staff and key rectangles.
Both panels also matched in Items (2859), on foot (4033) and riding
(7412). The lower staff used three strips from the instrument sheet. The
separate dialogue textures did not draw the staff in these scenes.
The packed RGBA8 sheet grew from 656×272 to 624×1328. Using 3× for the
twelve song keys kept it below the 1744×576 layout of the first 4× trial.
These dimensions describe the upload. Device memory and first use on
the Plus still need a measurement.

#### Text-only HUD

The maintainer chose vector lettering with the game's original images
for the Linux player. This change supersedes the earlier artwork and
filter trials above. A control on the host retained the display passes
and used the original US Rev 1 HUD samples. Both runs used the same
short replays at 1024×768 per panel.

The HUD upload counts below exclude dialogue glyphs and ordinary game
textures. The control kept the earlier sheet selection to preserve the
pass boundaries. The counts measure images, not bytes or frame time.

| Scene | Last frame | Control | Text only |
| --- | ---: | ---: | ---: |
| On foot | 4033 | 8 | 4 |
| Riding | 7412 | 8 | 4 |
| Items | 2859 | 5 | 4 |
| World map | 2989 | 7 | 5 |
| Ocarina | 4159 | 3 | 2 |
| Song list | 4249 | 3 | 2 |

The heart rows, central world map, inventory cursor and twelve song
buttons matched the control pixel for pixel in the sampled rectangles.
Drawing the field minimap through the scene framebuffer changed 13,425
pixels in the lower left of the upper panel at frame 4033. Using its
original texture in the display pass reduced that difference to five
pixels in the direction marker, each by one channel level. The same
check at frame 7412 also found five differences of one level.

The file list at frame 599 uses separate glyphs for the timestamp.
The name entry replay at frame 769 loads both keyboard sheets.
Their 976×1024 and 976×2016 RGBA8 uploads total 11.32 MiB.
The options check used frame 2159. These are host observations.
Measure first use, audio and resident memory on the Plus.

#### Button transparency with vector lettering

The switch to text-only HUD artwork also removed the earlier
[button edge correction](#transparent-button-edges). The black strips
and discs are separate triangles. Restoring transparency on the lower
screen also required matching the BACK strip and the I, II, X and Y
backings on the Items sheet. The heart and carrot bar kept its opacity.

On 2026-12-30 the host replay compared Items, Gear, the world and dungeon
maps, walking and riding. All six upper images matched byte for byte.
Only the button regions changed on the lower screen.

On RG DS Plus, both players loaded frame 2801 with the same input and
guest. At frame 2860 the upper images matched. All 36,703 changed
pixels on the lower screen were inside the button regions. On the right
edge of I (columns 1019–1023, rows 39–128), mean brightness rose from
30.9 to 66.3 out of 255. At the top left of MAP (columns 418–427,
rows 648–659) it rose from 22.9 to 46.0. Both runs uploaded eight HUD
textures. These captures skipped shader preparation and recorded audio
underruns and guest timeouts. They measure appearance only.

#### Vector minimaps

The Linux player adds [vector minimaps](../architecture/12-vulkan.md#hud-at-display-resolution)
to the text-only control above. The US Rev 1 RomFS contains 24 field
minimaps and 239 room minimaps in ten dungeons. The host check identified
all 262 visible inputs. They contain 23 distinct field images and 223
distinct room images. One room texture is fully transparent. It and all
24 large area maps and 34 floor plans kept the original sampling path.

The first pass rendered each visible source at 512×512. The peak opacity never
exceeded the source maximum. Each source wall and outline sample retained
ink in its corresponding 4×4 block. The check ran with AddressSanitizer
and UndefinedBehaviorSanitizer. A separate AArch64 run under QEMU matched
the host byte for byte both after decoding and after rasterising all 262
visible inputs. Each minimap needs a 1 MiB RGBA8 upload on the first
compatible draw after a cache miss.

Twelve local Vulkan replays at 1024×768 compared the text-only player
with the minimap build. They covered Hyrule Field, Kakariko, Kokiri Forest,
Lake Hylia, Gerudo Valley, Dodongo's Cavern, the Forest, Fire, Water and
Spirit Temples, and the Deku Tree with the menu closed and open. Only the
minimap region changed on the upper panel. The lower images matched byte
for byte. The Items, Map and Gear replays at frames 2859, 2989 and 3119
matched on both panels. Check room changes and cache pressure on the Plus.

The first trace split the Kokiri Forest tree and the Lake Hylia pier
whenever their colours crossed the line classification thresholds.
The maintainer marked the intended contours on the comparison. The
revised renderer draws a closed inner ring and nine points in Kokiri
Forest. The Lake Hylia paths keep the house step and platform corners
and end the diagonal pier at the shoreline for each water level.
All three corrected textures retained their original alpha bytes.
The other 259 visible inputs matched the first pass byte for byte.
The revised host and AArch64 outputs also matched for all 262 inputs.

On field map 17 the first trace treated some dark green texels as shadow
and the two light green areas as roads. Filling the regions under the
traced outline preserved every alpha byte on that map. The other 261
visible inputs matched the preceding pass byte for byte. The host and
AArch64 builds under QEMU produced identical images for all 262 inputs.

The next comparison used the field 17 revision as the control. The new
palette and fill rules changed 17 field maps and preserved all field
alpha bytes. Separating glow from walls changed 49 room entries. One more
kept a pale marker separate from the glow, and three kept shallow steps
along straight walls. Counting enclosed regions with four-way connectivity
gave the same result for each of the 238 visible room entries before and
after the change, with 257 regions in total. The AArch64 output under
QEMU matched the host for every visible map.

Of the twelve local Vulkan replays above, four changed on the upper
display (Kakariko, Gerudo Valley, Water Temple and Spirit Temple).
The differences were confined to the minimap. All twelve lower images
matched the control.

The next run replaced the two 16×16 direction arrows on the action
sheet with 64×64 images drawn from vector paths. Repacking the RGBA8
sheet changed its size from 784×1056 to 1296×656, an increase of 87 KiB.
The draw call and HUD upload counts matched the preceding run in all
twelve replays. Hyrule Field showed the arrows separately and the Deku
Tree showed them overlapping. Eleven upper images changed at the arrows.
The Fire Temple frame without arrows and all twelve lower images matched
the preceding run byte for byte.

### Menu canvas allocations

The [menu canvas](../architecture/12-vulkan.md#menu-canvas-allocations)
trial compared full and half dimensions on the lower display while keeping
the upper slot preview at panel size.

On 2026-12-28 the RG DS Plus used the following byte counts for the lower
panel. The allocation columns are the sizes passed to `vkAllocateMemory`.

| Lower resource | Request at 1024×768 | Allocated at 1024×768 | Request at 512×384 | Allocated at 512×384 |
| --- | ---: | ---: | ---: | ---: |
| Upload buffer | 3,145,728 | 3,145,728 | 786,432 | 786,432 |
| RGBA8 image | 3,145,728 | 3,194,880 | 786,432 | 798,720 |

The two allocations shrank by 4,755,456 bytes in total. The instrumented
player replayed `preflash` at 2× from 9641 through 9720 with fixed poses,
live compilation and audio off. PanVK rendered both native DMA-BUFs.
The test simulated DRM flips and sent touches through `core::menu_touch`.
After warming both builds, the first opening at 9670 gave these
`MemAvailable` samples in KiB in run order.

| Lower image | Before | Open | Closed |
| --- | ---: | ---: | ---: |
| 1024×768 | 533,532 | 522,220 | 522,092 |
| 512×384 | 535,044 | 527,364 | 527,236 |
| 512×384 | 532,800 | 526,544 | 526,392 |
| 1024×768 | 536,704 | 530,088 | 530,016 |
| 512×384 after notification | 528,612 | 527,076 | 526,948 |
| 1024×768 after notification | 527,136 | 520,992 | 520,864 |

The notification at 9666 had already allocated the upper resources.
In this pair opening the menu cost 1,536 versus 6,144 KiB of available
memory. System-wide samples varied more without the notification.
All eight runs allocated one image and one upload buffer per panel over
nine openings. At 9702 each pair matched every RGB pixel on both panels
with Resume selected and again with a 480×360 test picture in slot 1.
The touches at y=63/64 and 127/128 hit the expected rows. The
[host check](../../tests/tools/vulkan-display.c) also exercises 640×480,
resize with queued readers and resume.

### Lower screen composition after a framebuffer switch

The [lower panel comparison](../architecture/12-vulkan.md#lower-screen-composition-after-a-framebuffer-switch)
can omit a new composition and flip when the selected image has the same
inputs as the one on the panel. The `Vulkan: lower compositions held`
counter excludes unchanged screen serials.

On the Plus on 2026-12-28 we tested this change on top of `ecd3258`.
In separate checks we composed and flipped every candidate and compared
all 1024×768 RGBA pixels with the preceding composed panel. All 161
smoke and 46 menu holds matched. In Hyrule all 159 transitions differed.
The first image after each restore reached the panel. A separate
`--shot 57610` run captured both panels during the still stretch.

Restore the same state and input at 2×, lever 1080, profile 1,
profile-off 5 and `VK_PLAY_TRACE=1`. For timing, use one executable,
warm Mesa and the same Vulkan snapshot. Turn off all image diagnostics.
A sets `VK_ALWAYS_COMPOSE_LOWER=1` to disable the comparison. B leaves
it enabled. Run A1 B2 B3 A4, then B5. Local logs are under
`build/plus-runs/i22/logs/` and `build/plus-runs/i22-confirm/logs/`
for the repeated smoke block. Count all upper KMS intervals and sum
the render thread's LEDGER CPU times including the final partial window.

| Scene and inclusive records | Lower submissions A → B | Render CPU ms A → B | Upper FPS A → B | Upper gaps >25 ms A → B | App RSS KiB A → B |
| --- | ---: | ---: | ---: | ---: | ---: |
| Boss Rush smoke S 57592–57916 | 163 → 2 | 1625.6–1626.3 → 1492.5–1496.6 | 58.88–59.06 → 59.06 | 5–6 → 5 | 71664–71708 → 71692–71724 |
| Hyrule Field H 7651–7970 | 160 → 160 | 1810.7–1817.5 → 1825.6–1832.7 | 59.24–59.43 → 59.24–59.62 | 3–4 → 2–4 | 75320–75324 → 75312–75420 |
| Menu M 20471–20649 | 90 → 44–49 | 1369.4–1391.4 → 1338.8–1361.8 | 58.97–59.31 → 59.31–59.65 | 2–3 → 1–2 | 74008–74084 → 73824–74116 |

The first smoke A1 had a guest queue timeout, 82 underruns and 38,273
silent audio frames. It submitted 162 lower pictures and held none.
We repeated the whole smoke block with the same warm snapshot. The
table uses that repeat. In the original B2, B3 and B5, all three submitted
two lower pictures and held 161 each. Their render CPU time was
1477.4–1487.7 ms against 1625.9 ms in the original A4.

All 15 timed runs in the table finished with no audio loss, queue
timeouts or cooling events. No upper gap exceeded 33.43 ms. After
the initial mode set, every lower submission had a KMS event, with
consecutive flip IDs. In MB2 five earlier flips were still pending
when checked. The app redrew all five, leaving 41 intentional holds.
The other two menu runs held 46 each. Available memory stayed at or
above 470236 KiB in the one-second samples.

Keep the comparison. The mean render CPU saving over 325 smoke records
was 130.9 ms (8.0%). It saved 29.3 ms over 179 menu records and cost
14.3 ms over 320 moving Hyrule records. These measurements count
submissions and CPU time. They do not measure GPU duration.

### Share the allocation and define both directions of ownership

Query the actual format, modifier, plane layout and support on both sides.
Test with an asymmetric image with distinct red, blue, alpha and corner values.
Recheck pitch with a width that requires padding. Time the entire chain.
Verify **after** the consumer runs. Reading back before the handoff can
accidentally synchronize a broken transfer.

### GX TextureCopy in free play

The [colour readback paths](../architecture/12-vulkan.md#gx-texturecopy-in-free-play)
cover a GX read before and after DisplayTransfer selects the output image.
A STOP can leave commands recorded or an early submission in flight.
On 2026-12-27 a host Vulkan test interrupted both paths twice, including
the first record of a run, and recorded another pass on the same screen
each time (`short27/material12`).

## Measure the work per draw

Start with the same draw order, textures, uniforms, viewport, blend and depth
state. Change one representation at a time. Compare completed output before
keeping a faster path.

| Question | Controlled result on the Plus, 2026-12-21 | How to test another renderer |
| --- | --- | --- |
| Does indexed drawing save time? | On [frame 9950][indices], indexed Vulkan took 58.954 ms, expanded vertices 25.932 ms, and the same expanded stream with linear indices 60.568 ms. Gathering every time raised the expanded path to 29.961 ms. | Include linear indices to isolate the indexed API path from index locality. Check vertex-index built-ins, restart, topology and ordering before expanding. Driver behaviour can differ. |
| Can vertices survive a material change? | In the [sequence trial][geometry] the same geometry could serve different uniforms and materials. | Use sampled words to find candidates. Compare all relevant bytes, indices, fixed attributes and format before reuse. Hold live spans until their fence completes. |
| Is the input stride expensive? | [36-byte inputs][packing] covered 90.2% of submitted vertices. The geometry high-water mark fell from 5,033,472 to 1,817,152 bytes. The mean gain over 128-byte floats was only 0.178 ms. | Compare packed, padded and float controls. Preserve integer magnitudes with scaled formats. Keep an exact fallback for unsupported layouts. Nominal bytes, reserved memory and actual bus traffic differ. |
| Can calls be grouped safely? | [Adjacent instancing][instances] reduced 46,404 draws to 24,682 calls in a fixed sequence. The live player groups a narrower set of draws below. | Preserve draw order, per-instance inputs and blend dependencies. Compare with the unbatched output of the same API. |
| Is shader arithmetic the main cost? | In [specialization trials][specialize], removing unread outputs cut the mean from 26.998 to 24.136 ms. One arithmetic rewrite saved 0.017 ms with worse p95. | Establish invariants from the program or guard them on every draw. Values constant in one recording may change elsewhere. |
| Is a first-use hitch a driver miss? | [Frames 9966 and 9970][first] opened 62 and 64 source files even with ready pipelines. Preloading text and reusing vertex translation removed the warm budget misses in that test. | Time file access, translation, module creation, pipeline creation, upload and waits separately. |

### Find the cost behind a long fence wait

A fence measures the work left at the point where the CPU waits. A longer
wait can mean the CPU got there sooner. Compare total elapsed time, CPU time
spent recording and GPU counters on the same input. In the [pass study][gpu]
the prototype took 1.783 ms longer than the previous renderer. Upper fragment time was
almost identical. The combined vertex and tiler counter increased by
1.372 ms for upper draws. That directed the next tests toward geometry
and vertex outputs. It could not distinguish vertex processing from tiling.

Collect a second pass without diagnostic waits. Splitting passes with fences
serializes the work. GPU engines can overlap, so adding their times can
overstate frame time. Match measurements to the right process and GPU client
when processes share a device.

### Reuse work at the correct lifetime

See [draw state, texture and command lifetimes](../architecture/12-vulkan.md#reuse-work-at-the-correct-lifetime)
for the requirements under test. Exercise eviction with scene changes,
alternating destinations and a screen held for several records.

### Short Plus replays on 2026-12-27

The shared Android and Linux player specializes the live vertex outputs
for each fragment shader. Only a matching input declaration with no other
occurrence of its name permits removal. The vertex variable stays private
so position calculations can still use it. Store the specialized source
as the stage key and undo the declaration markers when matching captured
recipes to the original material catalogue. Embedded SPIR-V keeps its
original interface.

On the Plus, compare `1950fb5` (A) with the output change alone for the
first window and with the combined player for the other two (B). Restore
each state with its recorded input. The order was A B B A, with separate
warm snapshots, warm Mesa, 2×, lever 1080, profile 1, profile-off 5 and
`VK_PLAY_TRACE=1`. The table uses all upper KMS flips, including recovery.
Local logs are under `build/plus-runs/short27/`, with suffixes A1, B1, B2, A2.

| Recording and inclusive records | Log prefix | Upper FPS A | Upper FPS B | Mean fence wait A → B (ms) |
| --- | --- | ---: | ---: | ---: |
| 20261221-024458, 9001–10196 | f | 52.60 / 53.66 | 58.74 / 58.54 | 3.79–3.95 → 0.52–0.57 |
| 20261221-232821, 11601–12640 | o | 53.45 / 53.56 | 59.25 / 59.19 | 4.53–4.66 → 0.53 |
| 20261221-024458, 15301–16394 | l | 50.75 / 50.97 | 55.98 / 56.03 | 3.96–4.19 → 2.13–2.20 |

Lower rates were 30.02–30.06 FPS. No panel gap exceeded 50.5 ms. All
twelve runs finished without inserted silence, timeouts or cooling events.
The first B run of 232821 built one pipeline in 0.94 ms. Both first runs
of the last window built two each in under 3 ms total. On 232821, replay
wall time fell from 797–798 to 499–516 ms/s while display waits grew
from 121–122 to 395–415 ms/s. The audio reserve was unchanged.

For Kokiri (`20261213-165552-kokiri`), a probe attributed 8.96 and 5.38 ms
to device allocations at records 50 and 968. Small private sampled images
now share 1 MiB blocks by memory type. Each offset respects the image's
alignment. Free the blocks only after draining and destroying the images.
Images over half a block, panels and render targets retain individual
allocations. Decode new mip chains directly into the unused end of the
CPU cache. A full cache still permits an exact match via scratch space.

| Kokiri draw time (ms) | Record 50 | Record 968 |
| --- | ---: | ---: |
| Individual allocations (pA) | 52.36 / 49.41 | 36.66 / 34.62 |
| Shared blocks (pB) | 43.45 / 43.70 | 31.15 / 31.06 |
| Blocks and specialized outputs (cA) | 44.52 / 44.74 | 32.47 |
| Also decode directly (cB) | 41.40 / 40.47 | 28.51 |

The p runs covered 0–1050. Both c1 runs stopped at 180, leaving one
c2 pair at 968. Upper throughput stayed near 57.4 FPS over 0–1050.
Keep SD traffic out of the comparison. A separately excluded warm-up
stalled for 3.42 s near a save read during a state transfer.
Separate fixed-pose readbacks matched the reference on both panels at
all 179 records of 9901–10079 and all 178 displayed pictures per panel
of Kokiri 0–180. The command and audio stream digests matched too.
Synchronous readback disrupts pacing and audio. Exclude it from timing.
These are short checks, with Android device tests and full routes pending.

### Texture uploads at scene changes

The [upload batch](../architecture/12-vulkan.md#texture-uploads-at-scene-changes)
groups transitions for up to 64 new images and copies all mips together.

On the Plus on 2026-12-27 the same Kokiri recording and settings as above
gave these draw times. A already includes the decoder and vertex changes.
B adds the grouped copies and the upload fence. The first ku pair stopped
at 180 and the second at 1050. Both wu pairs restored at 2690 and ended
at 3040. A separate fixed-pose check matched all 178 pictures per panel
through record 180 and both stream digests.

| Record | Logs | Draw A (ms) | Draw B (ms) | Upload wait A → B (ms) |
| ---: | --- | ---: | ---: | ---: |
| 50 | ku | 36.15 / 35.43 | 28.25 / 29.24 | 5.30–5.47 → 0.11 |
| 968 | ku | 23.43 | 20.43 | 3.25 → 0.10 |
| 2948 | wu | 35.39 / 35.41 | 28.32 / 28.54 | 6.15–6.51 → 0.05 |

Part of the work moved into transfer recording. The two woods pairs
still had two gaps over 50.5 ms per panel. The second ku B run inserted
402 silent samples (8.38 ms) in the window covering records 916–977.
All eight runs had zero ALSA xruns and zero frame queue timeouts.

Restoring at 761 through 1099 with the learned pipelines eliminated
pipeline builds at 968. The draw took 26.41 / 24.11 ms with A and
21.37 / 21.34 ms with B (`grove`). Each run had two gaps per panel
over 50.5 ms. A1 inserted 10.54 ms of silence, 484 of 506 samples by
record 945. The guest delivered that record 32.58 ms past its due time.
Its draw took 0.28 ms. The other three runs inserted no silence.

After mapping the buffer, touch one byte per page in the first
4 MiB of the 8 MiB staging range. This moves the first access ahead
of playback, without allocating a second buffer. On the Plus the
extra startup work took 3.33–3.69 ms. Compare with untouched staging
in A B B A order (`short27/stgp`, 2026-12-27). Measure all staging
copies in each interval and the render thread's CPU time for the
indicated record.

| Interval | Record | Staging copies A → B (ms) | Render CPU A → B (ms) |
| --- | ---: | ---: | ---: |
| Kokiri through 135 | 50 | 4.33 / 4.38 → 1.25 / 1.10 | 39.20 / 40.29 → 37.15 / 36.77 |
| Kokiri 2690–3010 | 2948 | 7.94 / 7.39 → 2.69 / 3.13 | 42.10 / 40.20 → 37.35 / 38.24 |
| Boss 3296–3490 | 3413 | 7.56 / 7.82 → 3.69 / 3.24 | 32.72 / 32.68 → 32.35 / 32.11 |

No silence or timeouts. The upper FPS ranges overlapped. The
longest upper interval at startup still reached 133.34 ms in B.

### Compact texture uploads

The [compact upload path](../architecture/12-vulkan.md#compact-texture-uploads)
uses R8 for A4 and A8 masks and a 16-bit format for RGBA4 when supported.

On the Plus on 2026-12-27, replay Kokiri records 270–753 after a warm-up
with the same Vulkan binary in order A B C C B A (`short27/dust`).
Times are sums for the whole interval. Upload includes any recording
and waiting inside an upload call.

| Enabled formats | Bytes uploaded | Decode (ms) | Upload (ms) |
| --- | ---: | ---: | ---: |
| A, RGBA8 | 10,972,932 | 21.47 / 21.80 | 17.98 / 18.40 |
| B, add R8 | 8,610,564 | 17.80 / 19.21 | 16.00 / 16.91 |
| C, add R8 and RGBA4 | 6,963,972 | 15.77 / 15.51 | 13.88 / 14.35 |

Upper rates were 59.37–59.62 FPS with no gaps over 50.5 ms, inserted
silence, xruns or queue timeouts. The saving here is in bytes and CPU
work. Separate fixed-pose readbacks matched all 179 images per panel
and both stream digests over 270–448 (`dustAi`, `dustBi`, `dustCi`).
Against the original player, both compact formats together matched
178 images per panel at startup and 179 each in Hyrule and the menu
(`ir4K`, `ir4H`, `ir4M`).

The shared player with the compact uploads matched the preceding
build in a fight with translucent draws on both panels. All 161
images per panel at 13505–13665 and both stream digests agreed
(`20261222-020004`, `icpA`, `icpB`). The Kokiri check at 270–448 also
matched (`icpD`). These checks used separate readback runs. In timed
play the combined renderer delivered 59.91 upper FPS over 15301–15988
of `20261221-024458` twice, with 341 intermediate poses in 344 steps
(`cpPrep`, `cpLateB`). The shorter 9901–10082 attack reached 57.65
and 13251–13504 of `020004` reached 57.84. There were no queue timeouts,
inserted silence or xruns in these four timed runs.

#### The first upload and the sound reserve

On the Plus on 2026-12-27 one restore of Kokiri at 4300 logged
383.38 ms recording the first upload batch. ALSA started at its
200 ms limit with 14 of 22 blocks. The run inserted 15,468 silent
output frames (322.25 ms), 14,508 before the first measurement
window. All later windows were clean, including the scene change
near 4641. Four repeats through 4790 filled the reserve in 138–150 ms
and lost no sound (`short27/v18Tree`, `mapTree`). The cause of the
long recording call remains unknown.

To reproduce the timing, delay the first upload batch by 383 ms in
a private player. Restore 4300–4440 in A B B A order (`lamp`).
With the previous 200 ms startup limit A started with 14 blocks and
inserted 12,108 silent frames twice. With a 750 ms limit B filled
all 22 blocks in 531 and 523 ms and lost no sound. Without the
injected delay B filled in 145 ms and A in 142 ms, both at 59.56
upper FPS without silence. Keep the longer limit for the initial
ALSA write only. Pause and shutdown can interrupt the wait.

#### IA8 in Boss Rush

On the Plus on 2026-12-27, compare A (RGBA8), B (RG8 with intensity
in green and alpha in red) and C (as B, but a white intensity across
all mip levels permits R8 with RGB set to one). Use a single private
binary in A B C C B A order. Both alternatives matched all 128 panel
hashes and the frame and audio streams at 64096–64159 with all
eligible poses (`short27/ipV`). Measure separately with adaptive poses.

| Guest interval | Upper FPS A | Upper FPS B | Upper FPS C |
| --- | ---: | ---: | ---: |
| 63960–64320 (`iaT`) | 55.96 / 55.80 | 56.31 / 55.80 | 56.30 / 56.13 |
| 64096–64210 (`iaV`) | 47.68 / 46.61 | 47.68 / 48.75 | 46.61 / 48.21 |

At 64133 the host counted 34 transparent quads using the same
128×128 white IA8 texture. Their clipped triangles cover about 21
upper panels before the depth test. In the shorter interval the
mean of the 20 longest GPU fence waits was 19.07–19.58 ms across
all six runs. No audio loss or timeouts in either series. Keep RGBA8
for IA8 given the overlap and the extra format and view handling.

#### Constant colour through smoke

The host depth estimate for Boss Rush at 64116–64152 found 1,060
overlapping quads. About a fifth of the fragments passing depth
sample four transparent texels. These draws still write depth and
replace destination alpha. Keep every fragment.

On the Plus on 2026-12-27, replay 64096–64210 in one private build
with adaptive poses and warm pipelines (`short27/s20`, A Z W W Z A).
Z replaces RGB by zero when the second stage subtracts at least
the largest possible first result in every channel. W computes RGB
on the CPU for a texture with white RGB at every mip. Alpha still
uses the original texture and both multiplies.

| Variant | Upper FPS | Intervals above 25 ms | Mean of 20 longest fence waits, ms |
| --- | ---: | ---: | ---: |
| Original A | 47.14 / 48.75 | 24 / 20 | 18.62 / 19.49 |
| Black bound Z | 51.96 / 51.96 | 15 / 15 | 15.92 / 15.87 |
| White texture W | 52.50 / 53.57 | 14 / 12 | 12.13 / 12.77 |

No sound loss or queue timeouts. Separate fixed-pose readbacks at
64096–64159 (`ip20`) matched all 128 panel hashes and both streams
in each variant. Both experimental paths compiled a new stage on
first use. W spent another 110 ms in the driver pipeline call.
Prepare the alternative before play.

The live catalogue checks the decoded combiner. It must modulate
texture 0 by constant 0 with RGB scale two, subtract constant 1 in
RGB, multiply by its alpha, then copy both halves for four stages.
Fog, lighting, buffer updates and alpha tests disqualify it. This
selects one source on USA Rev 1. Append both of its pipeline states
after the ranked jobs. Keep the original program in the draw cache.
After binding the current IA8 image, select the prepared alternative
only if every decoded RGB byte in all levels is 255. Edge, repeat
and mirror sampling preserve white. Compute each RGB channel as
`max(0, min(1, 2 * a) - b)` in float and replace only those three
components in the draw's uniform copy. Keep the original constants
available for a changed image at the same address.

On the Plus the first use at 64096–64210 after a Kokiri start
through 125 (`short27/i23First`, warm Mesa) had no stage misses.
The longest of 12 live pipeline calls took 1.56 ms. With on-demand
translation the private W trial had spent 583 ms compiling the
stage alone. The prepared variant matched 456 panel hashes and both
streams per scene at 57592–57755 and 64096–64159 (`ip23`).

Compare the unmodified combiner A and catalogue alternative B
at 2× with adaptive poses. In each pass run the three windows in
the order below, A B B A. All twelve runs completed without
silence, xruns, dropped audio, stage misses or queue timeouts.

| Guest interval | Upper FPS A | Upper FPS B | Gaps over 25 ms A | Gaps over 25 ms B |
| --- | ---: | ---: | ---: | ---: |
| 64096–64210 (`w23V`) | 46.61 / 46.61 | 53.03 / 53.57 | 25 / 25 | 13 / 12 |
| 57592–57916 (`w23S`) | 58.51 / 58.32 | 58.69 / 58.88 | 8 / 9 | 6 / 5 |
| 63960–64320 (`w23T`) | 56.13 / 56.13 | 57.98 / 57.98 | 23 / 23 | 12 / 12 |

At 64096–64210 the mean of the 20 longest fence waits fell from
19.07 / 19.68 to 12.95 ms twice. At 57592–57916 the longest upper
interval grew from 33.35 to 50.00 ms. In both B runs the flip at
57722 came a refresh late, 57724 met its target and 57726 met a
target one refresh later than its guest cadence.

On the Plus on 2026-12-27 a private build traced each queued
target. In `l25SA4` both screens applied the correction for 57722
when scheduling 57726, after already scheduling 57724. In
`l25SB2` we suppressed that correction when two guest records
separated consecutive targets and the last target was already at
least two records past the late one. The longest upper interval
fell from 50.00 to 33.37 ms, but 57728 was late. Both runs had
309 of 313 upper intervals on time against guest VBlanks. The
number of flips after their queued target rose from one to three.

The condition did not recur on the upper screen in the other two
`l25S` runs or in four passes each at 63960–64320 (`l25T`),
13251–13504 (`l27P`), 9901–10079 (`l27M`) and 64096–64210
(`l27V`). On the lower screen in `l27V` the longest interval
remained about 50 ms with either policy. Keep the existing timing
until there is a repeatable gain over the recovery as well.

#### Redundant combiner stages

The combiner starts at zero and clamps each stage result. During Vulkan shader
generation omit a stage only when it copies both halves and clamps again with
no buffer update or scaling. Keep the material key and catalogue order stable.

On the Plus on 2026-12-27 the Kokiri snapshot with 1,095 stages and
five learned pipelines shrank from 11,822,989 to 10,202,037 bytes
(`short27/v18Seed`, `tevSeed`). All 1,522 panel hashes and both streams
per scene matched in five fixed-pose readbacks (`ipTE`). They covered
Kokiri through 180, Hyrule 7651–7829, the attacks at 9901–10079
and 13505–13665 and Boss Rush 64096–64159.

With adaptive poses and readback off, compare the original A and
shorter B in A B B A order. Boss Rush at 57592–57916 gave 58.32 /
58.32 upper FPS in A and 57.58 / 58.51 in B (`teS`). At 64096–64210
the rates were 47.68 / 48.21 and 48.75 / 48.21 (`teV`). No sound
loss in eight runs. One B run waited 1,148 ms for the first frame
with one app timeout, then completed. These samples establish a
smaller cache. The GPU-bound intervals remain open.

With warm Mesa and an empty application snapshot, replay Kokiri
through 125 without tracing (`short27/st`, A B B A). Preparation
took 10.396 / 9.408 s in A and 10.722 / 9.656 s in B. The shorter
stages gave no consistent startup improvement in these checks.

On the same day, start the two packages with separate empty Mesa
directories and no usable shader snapshot. Replay Kokiri through 140
without tracing (`short27/cd20B`, `cd20A`). With the shorter stages,
preparation took 120.425 s, against 122.384 s with the previous player.
Both built 3,644 jobs with no sampled clock cap, silence or queue
timeouts. The first CPU samples were 41.25 and 45.56 °C respectively.
One pair with different starting temperatures cannot resolve a small
difference in preparation time.

### Adjacent draws in free play

The upper screen at record 9943 of `024458` contained a run of 254
identical six-vertex meshes with the same fragment state. Compare
individual calls with [groups of up to 15 draws](../architecture/12-vulkan.md#adjacent-draws-in-free-play).

The menu effect in `121725` also has adjacent 12-vertex triangle
lists with different vertex data. If each list immediately follows
the preceding one in the same vertex layout, one non-indexed draw
can span them all. Keep the same checks on fragment state, uniforms
and pass boundaries. Start a new group at a gap or a switch between
repeated and contiguous vertices. Use first instance 15 to select
`gl_VertexIndex / 12` in the vertex shader. Regular instances select
their own indices 0 through 14. Both modes use the same uniform range.

On the Plus on 2026-12-27 the fixed-pose readback of 9901–10079 needed
73,504 upper draws without grouping, 48,900 with a three-instance
prototype and 38,996 with the 15-instance player. All 179 images per
panel, the command stream and the audio digest agreed (`short27/iA`,
`itri`, `ibatch`). Separate timed runs with adaptive poses and warm
caches reached 48.75 / 50.40 upper FPS without grouping and 56.25 / 56.93
with it (`jA1`, `jB1`, `jB2`, `jA2`). The upper display had no gap over
33.5 ms. All four runs had zero silence and zero pipeline builds.

With the same settings the combined player, including the material cache
below, reached 59.60 upper FPS at 9001–10196, 57.24 at 15301–16394 and
59.37 over the longer 11601–13600 interval of `232821` (`pkgFlash`,
`pkgLate`, `pkgOld`). These are single confirmation runs. All three kept
30.01–30.03 lower FPS without silence, timeouts or gaps over 50.5 ms.
Kokiri 0–1050 still had seven gaps per panel and averaged 57.46 upper FPS.

| Other short checks, A B B A | Reference | Combined |
| --- | ---: | ---: |
| Menu and song, `20261222-121725` 19901–21200 (`song`), upper FPS | 52.17 / 51.43 | 57.40 / 57.54 |
| Hyrule, `20261213-170224` 7401–8240 (`hyr`), upper FPS | 57.12 / 57.20 | 58.71 / 58.85 |
| Kokiri 2690–3200 (`woods`), draw ms at 2948 | 52.51 / 49.70 | 36.72 / 36.42 |

The first B runs of Hyrule and Kokiri predate the material cache.
`songB1` had one application timeout waiting 1,054 ms for the first
record after restore. Subsequent waits were at most 3 ms. No timed
menu or Hyrule run inserted silence. `woodsA1` inserted 38.33 ms and
the other three runs none. The Kokiri pause still needs investigation.

Fixed-pose readbacks of 20471–20649 (`imenuA/B`) and 7651–7829
(`ihyrA/B`) agreed on all 179 pictures per panel in each pair.
Guest command and audio digests matched too.

### Sampler bias in live materials

The [sampler variant](../architecture/12-vulkan.md#sampler-bias-in-live-materials)
moves the LOD bias from the fragment shader to each sampler.

The experiment kept the numeric bias out of the source and decoded image keys. On 2026-12-27
a synthetic 1024² texture with eight levels and 13 distinct biases in
one record hit the 64 MiB limit on the thirteenth upload. Sharing the
image uses 5,592,324 bytes including the placeholder (`short27/pixelreview`).
Descriptors get their sampler when the material is bound. Filter, wrap,
level limits and bias determine whether bindings can share a sampler.
Discard these samplers with the descriptor pool's contents after the
last use. Without sampler bias the image count bounds the sampler count.
With sampler bias the three bindings of each retained material bound it,
including materials retained from earlier records. Check the image and
material counts before starting a new record. Reserve room for one
new material per draw in addition to the retained ones. In a host
Vulkan test on 2026-12-27, keeping 768 biases and binding another
769 on one image exceeded the old 1,536-material table. The new
table held all 768 plus a full 1,536 new bindings (`short27/material12`).

On the Plus on 2026-12-27 the same short replay settings gave these
upper rates for the sampler change alone (A B B A). The reference here
already includes draw grouping, the faster decoder and vertex packing.

| Scene and records | Logs | FPS A | FPS B | Mean fence wait A → B (ms) |
| --- | --- | ---: | ---: | ---: |
| Hyrule 7651–8000 | lHyr | 56.70 / 57.22 | 59.83 / 59.83 | 2.95–3.30 → 0.14–0.23 |
| Menu 20471–20780 | lMenu | 52.55 / 52.55 | 55.49 / 55.69 | 3.56–3.81 → 3.01–3.19 |

Neither scene inserted silence. The first menu A run had two app
timeouts waiting 2,553 ms for the first record after restore. The
second pairs used no new pipelines. A fully warm Hyrule comparison
(`vPerf`) went from 57.04–57.22 to 59.83 FPS. It used 91 images instead
of 90. Fixed poses matched both panels and both stream digests against
the reference for Kokiri 3–180, Hyrule 7651–7829, the menu 20471–20649
and lightning 9901–10079 (`ikLod`, `iHillsP`, `iGlintP`, `iLod`).

A further experiment packed two XY texture coordinates into a single
varying. With sampler bias active, Hyrule held 59.83 FPS either way
and the menu measured 56.08 / 55.88 versus 56.08 / 56.27 (`uvH`, `uvM`).
The small difference did not justify changing the interface again.

### Package confirmation on the Plus

On 2026-12-27 the Vulkan executable from the local Linux package
`370c228c0ef9` matched the test binary byte for byte. It combines the
live shader, upload, vertex and catalogue changes above. Compare
`1950fb5` (A) to that executable (B) with the same warm replay settings,
order A B B A. The intervals below had not been used for the sampler
or grouping decisions.

| Recording and inclusive records | Logs | Upper FPS A | Upper FPS B | Mean fence wait A → B (ms) |
| --- | --- | ---: | ---: | ---: |
| 20261222-020004, 13101–13850 | rain | 46.59 / 46.81 | 57.75 / 57.59 | 4.79–5.22 → 1.64–1.66 |
| 20261221-232353, 12401–13100 | wind | 52.24 / 52.33 | 59.83 / 59.91 | 4.15–4.36 → 0.05–0.06 |
| 20261213-170224-hyrule, 520–1020 | field | 56.51 / 56.38 | 56.98 / 57.22 | 0.04 → 0.04 |

In the first scene the guest made 207 / 210 intermediate poses out
of 375 steps in A and 345 / 343 in B. Both builds uploaded 94 textures
and bound 93 materials. Lower rates stayed at 30.04–30.08 FPS across
the two fights. The Hyrule transition still had three gaps per panel
over 50.5 ms in both B runs. Drawing record 814 fell from 58.73 / 60.76
to 32.68 / 33.60 ms. A1 inserted 6.92 ms of silence in the first
scene and 18.33 ms in Hyrule. The other ten runs inserted none.
All twelve finished without timeouts, ALSA xruns or CPU throttling.
The first B runs built 17, one and four pipelines during play. The
second B runs built none. These short intervals include transitions
and exclude preparation. Full-route acceptance is still open.

The later Linux package `449a4622e8e3` includes the shared guest
changes, the smoke shader and the new startup order. On the Plus
on 2026-12-27 the following adaptive restores finished without
queue timeouts, dropped audio, inserted silence or ALSA xruns.
Each row covers one pass, including the first flips after loading.

| Log | Scene and inclusive records | Upper FPS | Longest upper gap (ms) |
| --- | --- | ---: | ---: |
| `wx26S` | Boss Rush 57592–57916 | 58.69 | 33.34 |
| `wx26T` | Boss Rush 63960–64320 | 57.98 | 33.34 |
| `wx26J` | `024458` from quick save `q22B3`, 9779–10228 | 59.73 | 33.34 |
| `wx26P` | `020004` 13251–13504 | 59.28 | 33.34 |
| `wx26K` | Kokiri 4300–4790 | 58.02 | 83.33 |

In the separate fixed-pose readback `ip26V` at 64096–64159, all
128 panel hashes, the guest graphics stream and 215 audio blocks
matched `ip19V`. The app waited 1,315 ms for the first frame and
timed out once. ALSA inserted 69,549 silent frames over the run.
This confirms picture contents only. Check startup delays separately
from the timing cost of reading back both panels.

### Contiguous triangle lists on the Plus

After that package, compare the sampler build to the additional
12-vertex grouping on 2026-12-27. Restoring `121725` at 20471 through
20780 in A B B A order (`xM`) gave 56.08 / 54.90 versus 59.61 / 59.61
upper FPS. The mean fence wait fell from 2.71–2.76 to 0.20–0.24 ms.
Of 155 steps the guest drew 133 / 127 intermediate poses before and
151 / 151 after. The lightning control (`xF`, 9901–10082) gave 57.99 /
57.65 versus 57.99 / 58.32. No pipeline builds, silence or timeouts
occurred in the eight timed runs.

For 20471–20649 with fixed poses the upper draw count dropped from
50,774 to 35,924. It stayed at 38,996 on the lightning control through
10079. Both panels matched all 179 images per scene and the command
and audio digests matched (`iGlintP`, `ixGlint`, `iLod`, `ixFlash`).

On the same day, the fight at `20261222-020004` gave two different
results with the same change and order. The upper rate over 13251–13504
rose from 51.15 / 52.32 to 58.33 / 56.40 FPS (`pkStorm`). The guest
made 91 / 93 intermediate poses out of 127 before and 119 / 110 after.
Over 13505–13790 it stayed close to 58 FPS in both builds (`pkSparks`).
One B run counted one app timeout before the first record, the other
one lower-panel interval of 66.7 ms. None inserted silence. All 7 / 16
and 6 / 9 remaining pressure signals in B came from the audio reserve.
The host did not report CPU or queue pressure alongside them.

The Linux package `829b994add99` repeated the menu check at 59.61 upper
FPS and matched both panels and streams for 20471–20649 (`mxMenu`,
`imxMenu`). This check predates the separate sampler cache.

After separating the sampler cache, Hyrule at 7651–8000 uploaded
90 instead of 91 images for the same 93 materials (`bdHyr`, `mxHyr`).
The warm upper rates were 59.83 in Hyrule, 59.61 in the menu and
58.32 over the lightning interval (`bdHyr`, `bdMenu`, `bdFlash`).
No silence or timeouts in these timed runs. Separate readbacks matched
all 179 images per panel and both streams in each scene. The menu
readback counted one guest queue timeout (`ibdMenu`).

Keeping meshes of 13–64 vertices in float format reduced the estimated
number of pipeline binds, but the upper rates overlapped in both
intervals (`rwStorm`, `rwSparks`, A B B A). The second interval cost
580.5 / 584.8 versus 582.6 / 568.6 ms of replay CPU per second. Keep
the packed layout where the attributes allow it.

Another trial kept a CPU copy of the short uniform fields and identifiers
for matching fog tables, to skip redundant writes to mapped memory.
Compare the same records with equal draw counts and command reuse after
the first ten records, A B B A. At 9901–10082 the 160 matched records
cost 10.49 / 10.54 ms of render CPU each without the copy and
10.79 / 10.73 ms with it (`unF`). B2 also had one app timeout.
The 213 matches at 13251–13504 cost 8.36 / 8.43 and 8.57 / 8.58 ms
respectively (`unP`). Keep writing the uniforms directly.

### Live vertex uniforms on draw cache hits

The optimized ARM64 player at `ecd3258` called `memcpy` twice on a hit,
first for 1,536 bytes from the GPU to `DrawState::v.c`, then for the
same bytes to the mapped uniform bank. The player now fills the bank
directly from `gpu.vsh_floats()` within the draw. On a hit it tests the
live projection row and refreshes `v.c` only for the HUD interpreter.
Misses still decode the full configuration.
Set `VK_COPY_VERTEX_UNIFORMS=1` before
starting the Linux player to restore the intermediate copy for A/B.

On the Plus on 2026-12-28, one timing binary selected the original
draw function (A) or the direct copy (B) at entry. The player selects
the source inside the same function. We ran A B B A twice per scene at 2×
with the same warm cache and no readback (`i27/flash*`, `i27/peak*`).
After the first ten records, we averaged render thread CPU for records
that drew the upper panel and matched both panels' draw counts and
command reuse across all eight runs. Copy counts cover each whole B run.

| Guest interval | Matches | CPU ms/record A → B | Copies skipped | Frame time p95 ms A → B |
| --- | ---: | ---: | ---: | ---: |
| `024458` 9901–10082 | 172 | 8.947 → 8.699 | 68,799 | 17.19–17.56 → 17.17–17.36 |
| `020004` 13251–13504 | 228 | 7.016 → 6.879 | 59,403–60,052 | 18.11–19.95 → 18.04–19.87 |

Keep the direct copy. Both repetitions saved CPU in each scene. Requiring
equal vertex expansion, state hit counts, draws and HUD hits as well
left 172 and 223 matches with the same savings to within 0.001 ms.
Frame times overlapped. Each lightning run had one upper-panel gap over
25 ms (up to 50.0 ms in both variants). The second interval had
4–7 in A and 3–7 in B (up to 33.4 ms in both). All 16 runs had zero
inserted silence, xruns, dropped audio blocks and queue timeouts.

Separate fixed-pose runs matched all 182 and 254 images per panel
and both guest streams. On the host, all uniform blocks, HUD decisions
and grouping matched over 145,416 draws, including 132,972 cache hits.

### Reusing draw configuration across viewport changes

The draw cache stores decoded shader, fragment, fog and texture
configuration. Draw geometry and target selection are checked separately
for every draw. Keep the scissor mode (0x065) in the cache key for
`fragment_ops`, then resume at texture configuration (0x080). Neither
the viewport nor the scissor coordinates can change the cached results.
The register writer still checks every command, including an unknown
register in the gap. A host comparison across seven scenes checked
307,367 draws including the uniform blocks, grouping decisions, viewports,
materials, offsets and texture slots (`short27/vcpu14`).

On the Plus on 2026-12-27, run A B C C B A with one binary. A compares
the full span. B skips the gap. C also changes the texture hash multiplier
from 31 to 7. Time the renderer thread over records with matching
upper and lower draw counts and mesh reuse in all six runs, excluding
the first ten records. Count misses over the whole run.

| Guest interval | Matched records | A ms/record | B ms/record | C ms/record | Misses A → B |
| --- | ---: | ---: | ---: | ---: | ---: |
| `024458` 9901–10082 (`dkF`) | 166 | 9.279 / 9.246 | 9.146 / 9.110 | 9.291 / 9.229 | 10942 / 10730 → 4344 / 4344 |
| `020004` 13251–13504 (`dkP`) | 219 | 7.572 / 7.534 | 7.493 / 7.473 | 7.498 / 7.569 | 14498 / 14277 → 7784 / 7887 |
| `020004` 13505–13665 (`dkS`) | 146 | 8.804 / 8.768 | 8.783 / 8.731 | 8.766 / 8.656 | 9352 / 9481 → 5395 / 5459 |

Keep B. C had fewer misses in all three scenes but higher CPU time
than B in the first two. The upper rates overlapped. All 18 runs had
zero inserted silence, xruns, dropped audio blocks and queue timeouts.

### Expanding packed vertices

The [vertex converter](../architecture/12-vulkan.md#expanding-packed-vertices)
checks the array ranges once per draw before gathering the vertices.

On the Plus on 2026-12-27 the packed draws of at least 350 vertices
at Kokiri record 2948 totalled 24,045 vertices. Their expansion took
4.41 / 4.30 ms before and 2.46 / 2.32 ms after the change
(`short27/pkA1`, `pkB1`, `pkB2`, `pkA2`, 2690–3010). The top
picture arrived two refreshes late instead of three in both trials.
The first A run built two pipelines, the other three built none.
Separate fixed-pose readbacks in Kokiri through 180 matched all
178 pictures per panel with both packing and the
[texture decoders](../architecture/06-graphics.md#textures-decoded-on-the-cpu) enabled.

## Separate the caches

In a [721-record boot test][boot] an empty Mesa cache cost 17.864 s in
pipeline creation and 18.81 s of inserted silence. Copying a warm Mesa cache
cut creation to 62 ms but left 1.89 s of silence. The player still compiled
49 stages. Preparing the known variants before starting the guest moved
19.21 s out of play and eliminated silence in that test.

### Persistence and memory

See [cache identity](../architecture/12-vulkan.md#separate-the-caches) for
the difference between a shader snapshot, a driver cache and a resident pipeline.

The Plus has about 981 MiB RAM and no swap. These bounds describe the
measured player. Size them again on a new target.

| Resource | Bound or observed usage | Why it matters |
| --- | --- | --- |
| Uniform banks | 2 × 1,536 × 4,352 bytes = 12.75 MiB | Raising the draw limit also grows arrays and descriptor capacity. |
| Pipeline cache in memory | 1,536 state slots, up to two layouts per slot | The 768 resident jobs occupied 642 slots once the layout bit was factored out. |
| Mapped geometry arena and upload staging | 24 MiB and 8 MiB respectively in free play. The fixed replay uses an 8 MiB arena. | Leave room for textures, attachments, driver allocations and the rest of the system. |
| Snapshot | 16 MiB, up to 256 additional recipes | Bound disk reads and learned growth separately from live resources. |
| Lowest sampled system headroom | 320,704 KiB in the final Boss Rush run | Above the project's 256 MiB target. Two-second sampling can miss brief peaks. |

An [explicit VkPipelineCache trial][controls] recovered most cold driver
work when Mesa was empty. On top of warm Mesa and the snapshot it saved
about 39 ms net in one comparison and left less available memory. We kept
Mesa and the application snapshot. Retest both controls on a different ICD.

## Build a catalogue

The USA Rev 1 walk decoded 11,173 materials plus 23 from code. Of 1,078
fragment texts, 164 had multiple ordinary material states and 98 had none.
The [material derivation][derive] gives the revision-specific offsets.
See [catalogue generation](../architecture/12-vulkan.md#build-a-catalogue)
for the inputs and ranking rules.

Freeze the prediction before looking at held-out traces. Score the
complete key per group, excluding duplicates seen earlier. Report misses
and surplus predictions alongside hit rates. Separate a newly discovered
shader from a new layout or render state using existing shaders. Check
for named STOPs and [omitted draws](../architecture/06-graphics.md#effects-the-renderer-does-not-have)
before comparing performance. An omitted draw changes the workload.

### Preparation in the Linux package

The release builds without a game image. The supported USA, EUR and JPN
builds yield the same ordered pipeline catalogue. Only USA Rev 1 has been
checked on the Plus with Vulkan-only presentation. The launcher
passes the imported RomFS range and uses the selected files directory
for both code.elf and the caches. Before starting the guest, the player
shows progress while it reads the materials, compiles shader stages and
builds graphics pipelines. The [device catalogue](../../tools/linux/vulkan/live-catalog.cpp)
uses the same decoded material rows as the host material exporter. The walk
also reads mesh attributes and the USA Rev 1 template tables for Vulkan.
The device ranks the variants using the same rules as the private host
experiment. On the host, all 3,644 fixed states, layouts and fragment
keys matched the private catalogue in order on 2026-12-23.

The USA Rev 1 walk has 22,346 material variants but only 1,094 distinct
ordered register sequences (`shader-list --words`, 2026-12-27). Use
1,024 temporary slots to remember successful translations within one
walk. A hit compares every register and value in order, then repeats
the observations with the current row. A collision, a failed translation
or a missing allocation runs the ordinary decoders. Code templates
are outside the lifetime of these slots.

On the host all 44,740 observations including templates, 1,078 programs,
3,644 packed-capable and 3,165 expanded-only jobs matched the uncached
walk in order (`short27/materialtest`, initially 128 slots). On the Plus, warm Kokiri
preparation without tracing fell from 4.359 / 4.405 s to 2.906 / 2.914 s
(`mA1`, `mB1`, `mB2`, `mA2`). Each restored 1,095 stages and five learned
variants and ran through record 140 with the same warm Mesa directory.

All recipes from a single live catalogue share the vertex source.
Remember the shader pair ID beside each fragment source until the
catalogue is released. The ranked USA Rev 1 list registers 1,073 pairs
for 3,644 jobs when packed layouts are available. Each job still selects
its own vertex layout, instance mode and pipeline. The snapshot and
screenshot CRC now use the same four
lookup tables, consuming four bytes at a time.

A separate warm Plus trial through Kokiri record 135 used tracing
and the same 1,095 stages and 31 learned variants throughout
(`short27/bs`, order A B C C B A). A took 3.125 / 3.147 s to prepare.
The CRC change alone took 3.023 / 3.058 s (B), with verification down
from 132 to 20 ms. Reusing the pair IDs too took 2.817 / 2.807 s (C).
Registration including pipeline lookup fell from 396–399 to 174–175 ms.
On the host, program IDs, stage sources, SPIR-V, jobs and slots agreed
with both layouts enabled and with only the expanded layout.

The live catalogue now copies each distinct fragment source at the
first translation, before the list releases its temporary text. Other
callers can still generate the text on demand. On the host the larger
temporary table reduced material translations from 1,685 to 1,234 per
walk at a cost of 371 KiB extra until the walk returns. Both sets of
pipeline keys still matched the host in order.

On 2026-12-27 the Plus replayed Kokiri through record 135 with warm
caches and no Vulkan cost trace. Order A B D C C D B A. All runs
restored 1,095 stages and five learned pipelines (`short27/catx`).

| Catalogue change | Catalogue ms | Whole preparation ms |
| --- | ---: | ---: |
| A, 128 slots and a second translation | 445 / 438 | 2,157 / 2,157 |
| B, copy first translation | 420 / 420 | 2,138 / 2,140 |
| C, 1,024 slots | 404 / 403 | 2,122 / 2,122 |
| D, both | 384 / 377 | 2,099 / 2,099 |

After preparation, `catxB2` took 200 ms to prime only 17 of 22 audio
blocks and inserted 812 silent output frames. The other seven trials
primed all 22 in 58–63 ms without silence. The cause of the delay
is unknown. Repeating A B D D B A primed all 22 in 58–60 ms every
time without silence. The two D runs took 2,105 and 2,094 ms to
prepare, versus 2,142 and 2,165 for A.

The first 768 jobs select the resident states. If another job uses the
same shader pair and fixed state with the other vertex layout, keep
that handle too. On the Plus the first 768 jobs selected 642 states.
The other layout added 116 handles without consuming another state
slot or adding a compile job. In the 2026-12-23 Kokiri replay, dropping
the unpacked layout of job 480 (zero-based job 1360) had cost 231.7 ms
during play. Four workers build the full set to populate Mesa's cache.
The application writes its own snapshot
before play and updates it with learned variants on exit. On subsequent
starts the player rebuilds the list of jobs from the player's files,
reuses cached SPIR-V and lets Mesa reuse the compiled driver work. A
missing or stale cache can extend preparation again. The procedure
cannot guarantee that every supported draw has been predicted.

### Preparation on Android

The arm64 app consumes the same boundary records from the RG DS guest and the
RG DDS translator. All three regions use Vulkan at every resolution.
The standalone launcher supports 1×, 2× and panel size (3× on RG DDS).
With the executable and RomFS available, the app prepares pipelines
before play, including for developer launches with separate files.
`--ei vulkan 1` requests preparation, `--ei vulkan 2` selects live compilation
and the legacy value 0 follows the default. Without game files the app
uses live compilation. It can still reuse a compatible driver cache.

See [preparation on Android](../architecture/12-vulkan.md#preparation-on-android)
for the two cache formats and the application startup sequence.

The [two swapchains](../architecture/12-vulkan.md#follow-one-submission) receive the composed images
directly. The RG DS reduces the 800×480 upper image with the player's
box filter. At 3× the RG DDS images are 1200×720 and 960×720. Colour readback,
viewport scaling and the v2 panel record all use the selected scale. The
Vulkan reader accepts v1 states. A v2 state requires Vulkan with matching
panel sizes.

Select the mesh layout from the driver's vertex buffer format features.
On 2026-12-24 the RG DDS Adreno reported no vertex fetch support for
`R8G8B8A8_SSCALED`, `R8G8B8A8_USCALED` or `R16G16_SSCALED`. Its float3
and float4 inputs passed the same query. The renderer expands the game
attributes to float4 on that device, preserving the integer values. Merge
the catalogue scores for both layouts before ranking so two workers cannot
write the same pipeline slot. The [ROM catalogue check](../../tests/rom/vulkan-catalog.cpp)
compares both ranked lists to the host recipes and checks the two extra
[white texture variants](#constant-colour-through-smoke) separately. The
live player appends them after ranking, before adding learned recipes.

| USA Rev 1 layout support | Ranked jobs | Extra jobs | Total before learned recipes |
| --- | ---: | ---: | ---: |
| Packed and expanded (RG DS, RG DS Plus) | 3,644 | 2 | 3,646 |
| Expanded only (RG DDS) | 3,165 | 2 | 3,167 |

On 2026-12-23 the RG DS Mali-G52 prepared 3,644 variants in 130.7 s with
empty caches. With both caches populated, preparation took 4.33 s and the
first picture arrived 5.33 s after GPU identification. On the same title
input through guest frame 1500, the app counted 1,220 audio underruns with
live compilation, four after cold preparation and one on the warm run.
Against the earlier renderer at frame 1500, 113 of 307,200 upper pixels differed by more
than two channel levels. The largest lower difference was one level.
These measurements cover the title on the RG DS with the earlier presentation path.

### RG DS vertex compilation

On 2026-12-30 the RG DS (Android 14, Mali-G52) ran the USA Rev 1 title
through frame 120 over USB ADB. Use a separate developer package with the
imported executable and RomFS in private storage, default resolution,
`--ei vulkan 1` and a fresh process for each run. Move both `vulkan.bin`
and `vulkan-driver.bin` aside before a cold run. Keep both on restart.
Times end at the renderer's `states prepared` log line, before the driver
cache write and guest startup. Each run built 3,646 jobs for 642 retained
states. All catalogue jobs finished before play.

| Build or experiment | Cold preparation (s) |
| --- | ---: |
| f01abb0 | 129.382 |
| Same build with pipeline timings | 128.209 |
| Optimize boot vertex stages with shaderc, timed | 104.261 |
| Also schedule distinct vertex modules first, timed | 99.227 |
| Also expand the register reset loop, timed | 70.316 |
| Expanded reset and optimizer, original order, no tracing | 74.532 |
| All three changes, no tracing | 69.689 |

The timed control spent 4.404 s through stage compilation. With all
three changes that part grew to 12.723 s. The driver spent less time
building pipelines from the shared vertices. The SPIR-V snapshot shrank
from 10,180,001 to 9,627,349 bytes. Warm preparation took 1.504 s on the
control and 1.301 and 1.303 s after the change. All restored 1,096 stages.

The 22 vertex modules shrank from 1,459,924 to 907,272 bytes. All
passed the NDK's `spirv-val --target-env vulkan1.0`. The untraced cold
runs logged 45 and 12 audio underruns respectively and no queue timeout.
The warm control logged two guest timeouts and 243 underruns. The two
warm runs with the change each logged one guest timeout and respectively
208 and 214 underruns.

**Update from f01abb0.** Reuse both files from the control. Without a
driver cache version change, preparation took 68.595 s and the next
start still took 61.058 s. The old 33,705,011-byte driver blob stayed on
disk. The two independent blobs total more than the 64 MiB limit.
With the new CRC seed, the app rejected the old blob and prepared the
complete catalogue in 69.287 s. It saved 33,459,427 driver bytes. The next
two processes restored both caches in runs with 1.301 and 1.300 s of
preparation.

Separate builds captured both 640×480 panels at frame 600 before and
after the shader changes with the original job order. Both pairs had
identical SHA-256 digests. Both capture runs logged a guest timeout and
audio underruns. This comparison checks one picture per panel. It does
not measure sound quality or sustained frame rate.

### What the catalogue predicted

The [coverage study][coverage] used one vertex and 257 distinct observed
fragment sources across the union. The first five routes informed the
rules. The two later groups tested the frozen prediction. The later
catalogue includes 24 template-derived jobs added after inspecting the
holdouts. Only the frozen column measures the original prediction on them.

| Distinct group | Observed | Frozen hits | Later hits | Resident hits |
| --- | ---: | ---: | ---: | ---: |
| Five routes | 228 | 224 | 225 | 140 |
| Boss Rush additions | 142 | 139 | 141 | 40 |
| Menu, item and song additions | 12 | 12 | 12 | 7 |
| Union | 382 | 375 | 378 | 187 |

The later catalogue covers 98.95% of observed variants. Four unpacked
variants remain unexplained. Of 3,644 candidates, 3,266 never appeared in
these recordings. This says little about their value elsewhere in the game.
Measure the cost of misses as well as their count. In [cold Kokiri][routes],
retaining only the prefix started in 56.11 s but introduced 17 new fragment
sources during play and 579 underruns.

On 2026-12-27, halving the weight of override jobs in the current
catalogue covered 212 instead of 198 of these 382 variants at 768 jobs.
On the Plus, two first visits to Kokiri through 1050 with each ranking
gave 21 versus 18 pipeline builds during play, saving 2.5–2.7 ms total
(`short27/sl`, A B B A, application snapshots from record 3). The
three uninterrupted runs all reached 57.46 upper FPS. The first A
run stalled near the start, with three app timeouts and 3.8 s of
silence. Its cause is unknown. Keep the existing ranking.

### Schedule the work

The [private host experiment](#reproduce-the-host-checks) compiled each
distinct fragment source once. On 2026-12-22 all 1,073 used fragment
binaries matched the earlier ARM64 output byte for byte. The vertex
binary differed, so that build still compiled it on the Plus. The host
SPIR-V pass took 20.99 s and the private executable grew from 14,495,544
to 22,933,248 bytes.

The packaged players build the catalogue on the device from the imported
game. They compile missing stages there before creating pipelines.

```text
render   build and rank jobs while a worker validates the local snapshot
render   append the white texture jobs, resolve stages and resident slots
render   promote learned repeats, append genuinely new learned jobs
workers  compile missing stages
workers  create one job per distinct binary first, then reuse jobs
workers  keep resident handles, destroy unused transient handles
render   join all workers, start guest and audio, learn live misses
```

The [queue][queue] changes execution order while preserving slot assignments.
Workers read immutable stage data and each retained output has one writer.
A transient handle has never been submitted. Destroying it leaves the driver
an opportunity to reuse compiled data. Confirm that benefit on the target.
The original host experiment kept 768 jobs and warmed 2,876 transient
jobs. In the 3,644-job Plus catalogue, retaining the second layout of
resident states kept 884 handles and left 2,760 transient jobs. These
counts predate the two additional smoke jobs. Check the startup log for
the actual transient count after learned promotions.
Four workers run only during preparation. Compare one, two, three and four
under the same memory and thermal constraints before choosing a count.

With a live catalogue and parallel preparation, one worker reads the
shader snapshot while the render thread builds the catalogue. The
render thread opens the file and copies the key and sampler choice.
The reader checks the file and builds private tables. Join it even
on cancellation. Publish both stage tables and the learned jobs only
after successful validation. Without a worker, use the same reader
on the render thread. A missing file starts no worker.

On the Plus on 2026-12-27, warm both caches with a Kokiri start
through 125, then repeat without tracing in A B B A B A A B order
(`short27/ws`). All eight starts restored 1,095 stages and five
learned pipelines and prepared 647 states. Mean Vulkan preparation
fell from 2,122.1 ms with serial reading (2,114.8–2,135.2) to
2,046.4 ms with the worker (2,029.4–2,064.6). No audio loss or
queue timeouts. This measures warm preparation on the Plus only.

Count occurrences of all seven vertex outputs in one pass over the
fragment source before checking which declarations can be made private.
In eight more warm starts (`short27/vary`, same order, 651 states),
median preparation fell from 2,064.7 to 2,038.0 ms. The ranges overlap
(2,044–2,284 and 2,027–2,065 ms). On the host the two implementations
produced the same stage text, jobs and slots for both vertex layouts.

The live catalogue registers distinct stages on the render thread.
Workers compile missing stages, join, then build pipelines from immutable
SPIR-V. A warm snapshot skips the compiler queue. Capture and a live miss
during play still compile synchronously.

After compilation the pipeline queue can share vertex modules across
its workers. The immutable SPIR-V pointer identifies the stage, including
the instance variant. Hold at most 32 vertex modules, use ordinary
creation for any others, and release them after all workers join, even
on cancellation. No module survives into play.

On the Plus, 3,644 warm Kokiri jobs used 21 distinct vertex modules.
Sharing them cut module creations from 7,288 to 3,665 and preparation
from 2.804 / 2.793 to 2.311 / 2.326 s (`short27/msA1`, `msB1`, `msB2`,
`msA2`, 2026-12-27). Without tracing, the same comparison went from
2.594 / 2.609 to 2.140 / 2.257 s (`msQa` through `msQd`, A B B A).
All eight runs restored 1,095 stages and five learned pipelines and
ended at record 135 without silence or timeouts.

On the Plus on 2026-12-27, with warm Mesa and an empty application
snapshot each time, 1,088 stages and 3,644 pipeline jobs took 28.519 and
28.949 s with serial stage compilation versus 12.717 and 13.144 s with
four stage workers (`short27/sA1`, `sB1`, `sB2`, `sA2`). Pipeline creation
used four workers in both cases. The resulting snapshots were identical.
Reported app RSS rose from about 116,100 to 126,200 KiB.

With both caches empty, the Plus prepared Kokiri in 187.722 s on
`1950fb5` and 125.665 s with specialized outputs, parallel compilation,
texture changes and adjacent instances (`short27/fullColdA`, `fullColdB`).
Both built 3,644 jobs. Time summed across the pipeline workers fell from
637.7 to 447.6 s. Both reached 70.6 °C and throttled to 1,416 MHz.
Their first warm restarts took 6.294 and 4.675 s, respectively, with
no stage misses. These are preparation times, one pair each, measured
with tracing through record 140. Each build used a separate Mesa directory.

For the live catalogue, give the workers the first job for each material
source before the remaining jobs. Keep both groups in catalogue order.
The first registration of a material already identifies its first job.
Slot assignment and promotion of learned recipes still use the original
indices. The permutation ends before the extra learned jobs. A missing
index buffer leaves the queue in its original order.

On the Plus on 2026-12-27, replay Kokiri through 140 with separate
empty Mesa and application caches. The private comparison identified
first appearances by program ID. On this catalogue the first 1,073
jobs matched the order by material source for both vertex layouts.
The trial preceded the two white intensity jobs. Each start built
3,644 pipelines with four workers, with tracing on. Restart once per
trial without tracing using both populated caches.

| Run | Order | Cold s | Calls over 16 ms | Warm restart s |
| --- | --- | ---: | ---: | ---: |
| `cd21A` | Ranked | 121.273 | 1,194 | 2.042 |
| `cd21B` | First appearances | 116.864 | 1,172 | 2.039 |
| `rev21B` | First appearances | 119.880 | 1,172 | 2.384 |
| `rev21A` | Ranked | 122.634 | 1,195 | 4.874 |

Both first runs briefly reached a 1,608 MHz CPU cap. Neither of the
reverse runs showed a cap. No queue timeouts or sound loss. The
ordering reduced the number of long calls in both pairs. The spread
on the first restarts leaves the warm effect unresolved.

A separate warm comparison on the Plus (`wb26`, 2026-12-27) used
the packaged players before and after the order change. Populate
both caches with one Kokiri start each, then restart without tracing
through record 125. All six restored 1,096 stages and five learned
pipelines. Preparation took 2.038, 2.064, 2.043, 2.053, 2.027 and
2.039 s in A B B A B A order. The means of 2.043 and 2.045 s are
within the spread of repeated starts. Neither order lost sound or
had a queue timeout.

**Rejected shortcut.** Combining fog on and off in one shader reduced
1,073 distinct modules to 539. Scheduling different binaries first then cut
cold Kokiri from 120.204 to 77.146 s in that experiment. The menu and song
route dropped from 57.447 to 55.788 FPS and one personal route lost 2.059 FPS.
We retained separate shaders. A boot-time win can impose a cost on every
subsequent draw.

### Reproduce the host checks

From the repository root, use the [host toolchain](../toolchain.md), a C++20
compiler, Python 3 and glslangValidator. The synthetic test needs no game
data. Its SPIR-V case runs when glslangValidator is present.

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --target romtool shader-list
python3 tests/tools/rom-recipes-check.py
```

For this port, set `ROMFILE` to your own supported USA Rev 1 dump. Keep
derived data, generated includes, snapshots and executables under `build/`.
For another title substitute your own exporter. The intermediate records
are described in [ROM recipes][rom].

```sh
out=build/vk/study
python3 tools/linux/vulkan/rom-recipes.py "$ROMFILE" "$out" --spirv
python3 tools/linux/vulkan/recipes.py --catalog "$out" --precompile > "$out/recipes.inc"
```

Inspect `coverage.json`, `origins.json` and `archives.json`. The generator
checks that `boot.bin` is an exact prefix of `catalog.json` when read with
`sources.bin`. For scoring add `--reference FILE` per trusted capture in
chronological order and `--snapshot FILE` per player snapshot to the first
command. The second command recompiles from current sources. It deliberately
ignores any old SPIR-V in the output directory.

For a private [cross-build][play] choose one input to `game-build.sh` with
`TUNE_PLUS=1`. Use `PLAY_ROM` for one-step generation,
`PLAY_CATALOG` for a prepared directory or `PLAY_RECIPES` for a small
captured list. The first two embed fragment words. A capture-only build
compiles on the device. A build without any list can learn on demand.

## Pace the producers

A fast GPU cannot produce a missing guest pose or refill the audio device.
The game steps at 30 Hz. Optional intermediate poses target 60 Hz on the
upper panel while the lower panel normally receives 30 pictures per second.
Track guest steps, optional poses, published records, submissions and flips
separately. A fast average can hide a burst of missed poses.

- [Deferring waits on idle records][idle] raised the upper rate from 40.91
  to 47.53 Hz in a short comparison. Copying a record to free its slot
  earlier instead raised mean delay from 88.02 to 95.55 ms in another
  comparison. Measure time from publication to flip as well as throughput.
- [Rendering into the destination image][direct] removed a transfer draw
  and a full image write and read per changed screen. During the flash the
  upper rate went from 52.45 to 56.50 pictures per second. Test the final
  scale, alpha and orientation when combining passes.
- The [Linux launcher](../../tools/linux/vulkan/launch.sh) enables the
  [initial audio fill][pace] once before playback. The
  initial wait is bounded to 750 ms after the first block arrives and can
  end on pause or shutdown. Playback never waits for a refill. One source
  block is 160 stereo samples at 32,728 Hz, about 4.89 ms. The output
  stream runs at 48 kHz. Count inserted silence in output frames.
- With at least 14 unread source blocks, the Linux player limits publication
  to two outstanding records. Below that reserve the guest can use all
  three slots. At the 22-block target the Vulkan player normally
  requires 16 unread blocks for an optional pose. It can accept
  [one step at 15](09-performance.md#an-isolated-dip-in-the-audio-reserve)
  after two ready steps with time to spare. Other configurations still
  use eleven. In two Plus trials from frame 11601 of 20261221-232821,
  this raised the fifth percentile of the reserve from eight to 14
  blocks without increasing the fill target. See the [paired replays](
  ../../tools/linux/vulkan/README.md#adaptive-poses-and-audio-reserve).
  More queued work can delay input.
- A free boundary slot allows direct recording. If busy, capture locally
  and copy at publication. Publish only after writing the header and payload.
  [Guest tracing][guest] found that the work between publication and the
  next DSP write mattered too. Looking ahead across recently used command
  list pages reduced faults in the tested window. Verify the resulting
  record bytes before attributing a speedup to less work.
- During a stall, align the end and duration of each driver call with
  display gaps and audio windows. A [Boss Rush trace][rush] showed 13
  pipeline calls costing 2.602 s near 944 s, with 2.625 s of silence in the
  enclosing windows. Other stalls occurred without a pipeline creation.
  Investigate queue waits, GPU fences, guest publication, DSP reserve and
  thermal throttling separately.

## Run a controlled comparison

1. **Freeze the workload.** Record the build and driver identities, scale,
   display settings, save, input, length, audio settings and clock profile.
   Isolate each replay under its own test directory. Keep the player's data
   untouched. [Short replay windows](../architecture/09-performance.md#short-replays-from-a-savestate)
   work where the renderer can restore all attachments. Use a boot run for first-use costs. Include warm-up, the event and recovery.
2. **Control both caches.** Compare empty Mesa and no snapshot, copied Mesa
   alone, then copied Mesa with its matching snapshot. A different executable
   needs its own cold seed. Use clean copies for each repeat. Keep preparation
   and guest startup times separate. Sum of worker times measures concurrent
   work and can exceed wall time. Time through the final join.
3. **Prove the work ran.** Require the expected number of records read,
   published and done. Compare uploads, material counts, state counts,
   observed variants and missed poses. Inspect timeouts, drops, underruns,
   audio tail and memory headroom. Sample both panels. Record the worst
   second and longest intervals alongside the mean.
4. **Check pixels separately.** First compare two paths within one API,
   then compare against the reference renderer and the original behaviour.
   Compare the image selected by the guest, including held frames. In the
   [180-frame dual check][two], 298 upper pixel positions differed from the earlier renderer
   by more than two levels, with a maximum difference of 246. Lower-screen
   differences were at most one level. The complete free-play runs had no
   equivalent pixel comparison. Menu, inventory, song effects and attachment
   readback still need visual checks.
5. **Repeat over the full route.** Keep traces and diagnostic readbacks out
   of headline timings unless both arms use them. Compare matched frames,
   including skipped work and later recovery. Keep the baseline if a
   microbenchmark improves at the expense of live play.

### Read a free-play trace

Set `VK_PLAY_TRACE=1` for a diagnostic run. A 20,172-record input needs
`--frames 20171` because record zero counts. Give `--measure` enough time
to finish. The [123,399-record example][rush] used 2,600 seconds. To
collect recipes separately, set `VK_SKIP_PREPARE=1` and point
`VK_CAPTURE_RECIPES` at a fresh absolute path in the isolated test tree.
This bypasses the snapshot and changes timing.

The following example reads one complete prepared run. Set `LOG` to the
local copy of its `app.log`. It counts new displayed pictures using the
interval between the first and last KMS timestamps on each panel. The
preparation line separates the worker samples from the synchronous misses
in play. A stage miss means an application translation. A pipeline call
can still be a driver cache hit.

```sh
python3 - "$LOG" <<'PY'
import re, sys
from pathlib import Path

text = Path(sys.argv[1]).read_text(errors="replace")
if "lines dropped here" in text:
    raise SystemExit("Incomplete trace")
boot, live = text.split("states prepared in ")
end = re.search(r"END ok: frames read (\d+), published (\d+), done (\d+)", live)
if not end or len(set(end.groups())) != 1:
    raise SystemExit("Incomplete replay")
print("end counter", end[1], "preparation ms", live.split()[0])
for panel in (0, 1):
    flips = re.findall(rf"^VK_FLIP {panel} (\d+) (\d+)$", live, re.M)
    if any(int(frame) != i for i, (_, frame) in enumerate(flips, start=2)):
        raise SystemExit("Missing or unordered flips after the initial mode set")
    stamps = [int(x) for x, _ in flips]
    gaps = [b - a for a, b in zip(stamps, stamps[1:])]
    if not gaps or min(gaps) <= 0:
        raise SystemExit("Missing or unordered panel timestamps")
    fps = len(gaps) * 1e9 / (stamps[-1] - stamps[0])
    print("panel", panel, "FPS", round(fps, 3), "max gap ms", max(gaps) / 1e6)
calls = [float(x) for x in re.findall(r"VK_COST [\d.]+ pipeline ([\d.]+)", live)]
print("stage misses", live.count(" stage_miss "), "pipeline calls", len(calls),
      "max ms", max(calls, default=0))
PY
```

Check the counters against the intended input even if all three agree.
After a restore they include the skipped prefix. Use `renderer: frames`
for the number of records processed in that run. `VK_FLIP` reports
nanoseconds. `VK_COST` reports monotonic end time and
elapsed time in milliseconds. Use `WINDOW`, `LEDGER` and `END` for the
remaining checks. An enclosing window can include unrelated work.

The flip time comes from the kernel. A gap between flips can start
in the handler of the **previous** event. In [Kokiri on the Plus](
../../tools/linux/vulkan/README.md#kokiri-at-the-save) a trace write
held the lock for both panels across several refreshes. During play both
traces now use the app's log thread. Reject an incomplete trace if
the ring reports dropped lines or a panel skips a queued ID.

## Diagnose a regression

These are starting tests. A symptom alone does not establish a cause.

| Symptom | First comparison | What to inspect next |
| --- | --- | --- |
| A new effect stalls once | Replay with a cold cache, warm Mesa alone, then both caches. | A stage miss points to new source or invalidation. An expensive pipeline call with a stage hit points to a new variant or driver work. With neither, check texture upload and guest waits. |
| Boot takes minutes even with embedded SPIR-V | Count distinct fragment binaries and long driver calls. Compare queue order at the same worker count. | Look for workers building equivalent variants concurrently. Compare wall time and peak memory before adding threads. |
| A screen briefly shows an old image | Log transfer destination, FBINFO address, slot, crop and pending fence on draw and idle records. | Temporarily serialize both APIs. If the symptom disappears, inspect ownership, waits and slot reuse. Verify again without readback. |
| Corruption appears after changing rooms | Force frequent resource recycling in a diagnostic build. Repeat once with command reuse disabled. | Check descriptor lifetime, references to old images, mesh age and mip invalidation. |
| A fast path changes a few pixels | Compare matched captures within one API with a single optimization enabled. | Check depth precision, packed defaults, orientation, blend constants and dynamic state before accepting a tolerance. |
| Good mean FPS, uneven motion or broken audio | Plot flip gaps, missing queued IDs and audio reserve around the same guest records. | Separate withheld poses, skipped presentations and slow draws. Compare the next DSP write, frame queue occupancy and the recovery window. |

## Reference results for a new comparison

For the current final pass, start with the [presentation checks](#presentation-checks).
The [eight full runs][final] of 2026-12-22 used the same recordings as the
previous full catalogue. The old player compiled both stages on ARM64 with
three pipeline workers. The new one embedded host fragments and used four
workers with the reordered queue.

| Measure | Previous | Retained |
| --- | ---: | ---: |
| Cold Kokiri preparation | 197.180 s | 153.223 s |
| Cold Boss Rush preparation | 197.586 s | 156.501 s |
| Six warm preparations | 3.589–3.635 s | 3.328–3.359 s |
| Kokiri upper FPS | 59.475 | 59.475 |
| Boss Rush upper FPS | 58.884 | 58.787 |
| Menu and song upper FPS | 57.447 | 57.135 |
| Audio underruns across all routes | 36 | 33 |
| Inserted silence across all routes | 11,391 samples | 8,918 samples |
| Live pipeline creations | 367 | 367 |
| Stage misses during play / guest or app timeouts | 0 / 0 | 0 / 0 |

All 239,704 records completed. The snapshot payloads matched after removing
the CRC and build identity. The longest live creation took 7.673 ms. Boss
Rush still spent 372.878 ms in live pipeline creation versus 137.796 ms
previously. Its upper rate fell slightly below the 58.8 FPS target. One run
per route cannot resolve small differences. The main remaining startup
cost is the driver. On cold Boss Rush the four workers accumulated about
609 seconds inside pipeline creation over 156.5 seconds of preparation.

## Sources

| Work to adapt | Implementation in this repository |
| --- | --- |
| Display and timing | [Composition](../../tools/linux/vulkan/compose.inc), [Linux KMS](../../app/linux/kms.cpp), [Android WSI](../../tools/linux/vulkan/scanout-android.inc), [ALSA](../../app/linux/audio_alsa.cpp), [guest capture](../../runtime/hle/capture.cpp) |
| Translation and draws | [Live decoder](../../tools/linux/vulkan/replay-native.cpp), [GLSL conversion][converter], [stage compiler](../../tools/linux/vulkan/play-shader.cpp), [draw layout](../../tools/linux/vulkan/scene.h) |
| Submission and lifetime | [Queue and recordings](../../tools/linux/vulkan/boss-vk.c), [game loop](../../tools/linux/vulkan/game.inc), [DMA-BUF](../../tools/linux/vulkan/dmabuf.h), [geometry](../../tools/linux/vulkan/geometry.h) |
| Preparation | [Material exporter](../../runtime/pica/replay/shaderlist.cpp), [device catalogue](../../tools/linux/vulkan/live-catalog.cpp), [host catalogue](../../tools/linux/vulkan/rom-recipes.py), [worker queue][queue], [snapshot][cache] |
| Reproduction | [Build](../../tools/linux/vulkan/game-build.sh), [launcher](../../tools/linux/vulkan/play.sh), [synthetic checks](../../tests/tools/rom-recipes-check.py), [experiment log][log], [open points](../open-points.md) |

[log]: ../../tools/linux/vulkan/README.md
[panel]: ../../tools/linux/vulkan/README.md#native-results-on-the-plus-2026-12-21
[draw]: ../../tools/linux/vulkan/README.md#ganondorf-draw-replay-on-the-plus-2026-12-21
[external]: ../../tools/linux/vulkan/dmabuf.h
[gpu]: ../../tools/linux/vulkan/README.md#gpu-time-by-pass-on-the-plus-2026-12-21
[idle]: ../../tools/linux/vulkan/README.md#idle-records-and-extra-pictures-on-the-plus-2026-12-21
[direct]: ../../tools/linux/vulkan/README.md#rendering-directly-to-the-shared-images-on-the-plus-2026-12-21
[two]: ../../tools/linux/vulkan/README.md#both-screens-and-displaytransfers-on-the-plus-2026-12-21
[fixed]: ../../tools/linux/vulkan/README.md#full-encounter-with-the-same-build
[final]: ../../tools/linux/vulkan/README.md#shorter-cold-preparation-on-the-plus
[indices]: ../../tools/linux/vulkan/README.md#indexed-draw-diagnosis-on-the-plus-2026-12-21
[geometry]: ../../tools/linux/vulkan/README.md#reusing-expanded-geometry-across-frames
[packing]: ../../tools/linux/vulkan/README.md#compact-native-vertex-formats-on-the-plus-2026-12-21
[instances]: ../../tools/linux/vulkan/README.md#adjacent-instances-on-the-cached-sequence
[specialize]: ../../tools/linux/vulkan/README.md#vertex-specialization-and-command-reuse-on-the-plus-2026-12-21
[first]: ../../tools/linux/vulkan/README.md#first-use-of-a-shader-pair-on-the-plus-2026-12-21
[cpu]: ../../tools/linux/vulkan/README.md#hot-cpu-runs-on-the-plus
[boot]: ../../tools/linux/vulkan/README.md#pipeline-preparation-on-the-plus-2026-12-22
[converter]: ../../tools/linux/vulkan/play-glsl.h
[cache]: ../../tools/linux/vulkan/play-cache.h
[controls]: ../../tools/linux/vulkan/README.md#cache-controls
[derive]: ../../tools/linux/vulkan/README.md#derivation-and-boundaries
[coverage]: ../../tools/linux/vulkan/README.md#coverage-and-cost
[routes]: ../../tools/linux/vulkan/README.md#complete-rom-catalogue-replays-on-the-plus
[queue]: ../../tools/linux/vulkan/play-resources.h
[rom]: ../../tools/linux/vulkan/README.md#rom-recipe-experiment-on-the-plus-2026-12-22
[play]: ../../tools/linux/vulkan/README.md#free-play-on-the-plus
[pace]: ../../tools/linux/vulkan/README.md#pacing-the-guest-renderer-and-audio-on-the-plus
[guest]: ../../tools/linux/vulkan/README.md#guest-work-before-the-next-dsp-write-on-the-plus
[rush]: ../../tools/linux/vulkan/README.md#boss-rush-and-local-shader-snapshots-on-the-plus-2026-12-22
