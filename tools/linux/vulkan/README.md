# RG DS Plus Vulkan experiment

For the design and a reproducible testing sequence, start with
[Vulkan on Linux and Android](../../../docs/architecture/12-vulkan.md).
This file is the experiment log. Earlier trials use different worker counts,
shader specializations and recording-specific resource lists.

| Task | Where to start |
| --- | --- |
| Build a player | [Free play](#free-play-on-the-plus) and [ROM catalogue](#rom-recipe-experiment-on-the-plus-2026-12-22) |
| Compare cold and warm starts | [Retained configuration and eight replays](#shorter-cold-preparation-on-the-plus) |
| Check a new driver | [Synthetic panels](#rg-ds-plus-panel-experiment) and [indexed draws](#indexed-draw-diagnosis-on-the-plus-2026-12-21) |
| Trace a shared image | [DMA-BUF handoff](#dma-buf-handoff-on-the-plus) and [direct rendering](#rendering-directly-to-the-shared-images-on-the-plus-2026-12-21) |
| Diagnose a missed refresh | [Recording ahead](#recording-while-the-gpu-runs-on-the-plus), [audio reserve](#pacing-the-guest-renderer-and-audio-on-the-plus) and [guest work](#guest-work-before-the-next-dsp-write-on-the-plus) |

The current performance target is 98–99% of 60 FPS on average
(58.8–59.4 upper FPS) in the full recorded Ganondorf encounter.
The two list trials in [the full comparison](#full-encounter-with-the-same-build)
delivered 59.89 and 59.88 FPS with no logged audio loss. This meets
the target for this recording. The worst seconds had 54 and 52 new
pictures. Those results used a fixed catalogue and an earlier presentation
path. Use the free play results below to assess the current player.

## Vulkan-only presentation on the Plus

On 2026-12-28 (host date), the RG DS Plus replayed the first 6,000 frames
of `20261213-165552-kokiri` with USA Rev 1, 2×, adaptive 60 FPS and warm
caches. The Vulkan-only player ran from an isolated BananaOS
installation of the final local `Okarina.sh`. The identifiers below are
SHA-256 prefixes of the player binaries. The installer prefix was
`f9998fd77040`. Neither timed run captured screenshots.

| Final pass | Player | Preparation | Upper FPS | Lower FPS | Longest upper gap | Longest lower gap |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Vulkan | `72ba3a89911f` | 2509.32 ms | 59.047 | 29.829 | 133.345 ms | 133.332 ms |

The longest gaps between KMS flips started within the first 0.1 s.
Each panel had 11 gaps over 50.5 ms. All 20,451 audio blocks reached
the sink without logged drops, underruns, xruns, silence or timeouts.

The packaged player loaded a [diagnostic state](../../../docs/savestate.md#replaying-recorded-input-from-a-savestate-on-the-plus)
from frame 3,250 and reached 3,700 with all 1,531 audio blocks consumed
and no underruns or timeouts. At 3,600 both panels matched the
run that continued after the save byte for byte. The lower panel
was black. The synchronous CLI save exceeded the normal 5 s timeout.
A diagnostic build with a 30 s timeout saved successfully with 6.47 s
of inserted silence. This did not test asynchronous saves during play.

## Free play on the Plus

The [regular Linux build](../../../docs/toolchain.md#linux-bananaos)
uses Vulkan for USA, EUR and JPN at all supported resolutions. It [prepares the material catalogue](#release-preparation-on-the-plus)
on the handheld. Use the usual CCI entry. The separate
`Okarina-Vulkan` launcher below keeps its own save directory and
starts from boot with live controls, both panels at 2x, the normal
menu and ALSA. It requests adaptive 60 FPS. Hold HOME for 1.5 s to
return to BananaOS. Both launchers support menu slots and quick states.
See [Vulkan panels](../../../docs/savestate.md#vulkan-panels-on-linux).

This experiment needs the installed USA Rev 1 game, one CCI on the
shelf and a working private PanVK directory for this BananaOS build.
Keep the system libraries unchanged. From the repository root, set
CC, CXX and GAME_LDFLAGS for the Linux ARM64 target. Add glslang development files and SPIRV-Tools to the target
sysroot (tested with Debian arm64 glslang 15.1.0 and glibc 2.41).
The host needs glslangValidator and the guest's Android NDK.

```sh
BOSS_GAME=1 sh tools/build-guest.sh build/vk/play
TUNE_PLUS=1 bash tools/linux/vulkan/game-build.sh
sh tools/linux/vulkan/install-play.sh /path/to/private-panvk
```

Omit the final argument to reuse the private library directory on
the device from the earlier Vulkan trials. The installer copies the
game's save and settings on first installation. Subsequent installs
preserve the independent copy. No saves are synced back. The root
is `/data/okarina/replay/vulkan-play`. The launcher keeps the two
latest logs in `player/app.log` and `player/previous.log`. Automated
launches use `play.sh --test` with a separate `test/` files directory.

See [cache controls](#cache-controls) for the snapshot identity and worker
settings. The commands above build without a list. For embedded fragment
stages and four-worker preparation use the [ROM build](#rom-recipe-experiment-on-the-plus-2026-12-22).

The live renderer translates each new pair from guest state, compiles
missing stages to SPIR-V on the Plus and builds missing pipelines on demand.
Texture writes invalidate decoded mip chains. When a cache fills, the
renderer drains outstanding work before recycling the storage and any
recorded bindings. The title uses multiple transfers per record,
cropped outputs, smaller viewports and constant blend factors. Each
display address retains its own crop until the next transfer to it.
Vulkan handles rotation, scaling and overlays. Only the final panel images
are exported to KMS via DMA-BUF. PanVK warns that
this driver is non-conformant. New shader combinations can stall the
first visit and cause audible gaps. [GX TextureCopy](#gx-4-colour-readback-on-the-plus)
resolves pending and retained colour bytes on demand. The final
`Vulkan: colour reads` line counts private pass renders and panel reads
separately. Run `sh tests/run.sh tools` for the synthetic byte checks.
Depth and general attachment sampling remain open.

### Release preparation on the Plus

On 2026-12-23 the regular package started generating jobs from the player's
own files. The [device path](../../../docs/architecture/12-vulkan.md#preparation-in-the-linux-package)
uses the same ranking as the offline generator. The USA ROM check
`tests/rom/checks/vulkan-catalog.sh` compares every ordered pipeline key.
The release embeds neither the catalogue nor game-specific SPIR-V.

On the Plus, unpack each package in a fresh replay directory, import the
same USA Rev 1 image, copy the initial save and play.input from
`20261213-165552-kokiri` and launch through BananaOS. Use
`--input play.input --frames 1800 --profile 1 --measure 60`. Set
`fps=30` in the isolated settings for the control runs and `fps=60`
for the adaptive runs. The cold runs each started without vulkan.bin or
a Mesa cache in their files directory. The warm run reused both. The
preparation timer excludes import. The maximum is from MEASURE interval
and includes transitions. Silence counts samples inserted at 48 kHz.

| Package and cache | Preparation | Longest interval | Underruns | Silence | Guest timeouts |
| --- | ---: | ---: | ---: | ---: | ---: |
| 8e812d9, 30 cold | none | 4197.5 ms | 1208 | 11993.5 ms | 6 |
| Prepared, 30 cold | 176.076 s | 172.5 ms | 4 | 38.4 ms | 0 |
| Prepared, 30 warm | 5.152 s | 132.7 ms | 0 | 0 | 0 |
| Prepared, adaptive 60 cold | 181.123 s | 125.0 ms | 0 | 0 | 0 |
| 8e812d9, adaptive 60 cold | none | 4301.5 ms | 1212 | 12053.5 ms | 6 |

The rows give run order. All prepared runs used the same executable.
At adaptive 60 the mean in MEASURE interval went from 42.07 to 58.46 FPS.
Both runs delivered 6136 audio blocks. With preparation the upper
pictures at 50 and 968 were five and three refreshes late respectively.

At 30 FPS the cold player saved 1,074 stages before play. It learned
23 pipelines by exit. On restart 21 promoted transient jobs and two
added new jobs. The four underruns all occurred in the window containing
guest frame 945. The guest published that frame late. Its top picture
was seven refreshes late, with 1.8 ms parse and 0.3 ms draw. The same
delay did not recur on the warm run. Frame 50 was still three refreshes
late on both runs. These short tests cover startup and the first menus.

### Full release replays with one cache

On 2026-12-23 the Plus ran the packaged player from the tree committed
as 649e12e (package 2e159aea8345). Each row started at boot with its
own recording and initial save. Only Kokiri started without the Mesa
cache and vulkan.bin. Every subsequent row used the accumulated caches
in the order shown. Keep this distinction when comparing the earlier
independent seeds. The player ran through BananaOS at 2× with fps=60,
VK_PLAY_TRACE=1, --profile 1 --profile-off 14 --measure 2600 and the
last frame index set to the recording's frame count minus one.
Local logs and CSV files are under build/plus-runs/vkref649.

Rates use the first and last KMS flip per panel, including transitions.
Long intervals exceed 50.5 ms. Silence counts inserted samples at
48 kHz. Available memory and thermal zone 0 were sampled about once a
second, including preparation.

| Input | Records | Prep s | FPS top / bottom | Long top / bottom | Max top ms | Silence ms | Min available MiB | Peak °C |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Kokiri | 20172 | 179.62 | 59.291 / 29.876 | 23 / 23 | 316.68 | 376.85 | 326.2 | 66.88 |
| Hyrule | 14103 | 7.41 | 59.156 / 29.880 | 20 / 19 | 133.34 | 39.88 | 426.4 | 61.11 |
| Ganondorf | 13184 | 5.06 | 57.303 / 29.822 | 24 / 24 | 133.34 | 0 | 387.1 | 63.33 |
| Menu and songs | 21591 | 5.05 | 57.152 / 29.894 | 25 / 26 | 133.34 | 0 | 408.1 | 65.00 |
| 20261222-020004 | 15392 | 5.17 | 56.138 / 29.828 | 31 / 33 | 116.72 | 0 | 423.7 | 66.88 |
| 20261221-232353 | 14956 | 5.19 | 57.378 / 29.843 | 26 / 28 | 116.68 | 0 | 421.2 | 66.25 |
| 20261221-232821 | 16907 | 5.15 | 55.358 / 29.856 | 27 / 28 | 116.69 | 0 | 424.9 | 67.50 |
| Boss Rush | 123399 | 5.07 | 58.847 / 29.935 | 65 / 67 | 166.72 | 10.40 | 409.7 | 68.75 |
| Ending | 117590 | 5.07 | 58.559 / 29.872 | 144 / 138 | 950.04 | 1564.42 | 365.0 | 69.38 |

All 357294 records completed. Every run ended with END ok, zero guest
and app queue timeouts, zero audio timeouts, no dropped audio blocks
and no ALSA xruns. No sample showed cooling_device0 active. The upper
rate over 5955.87 seconds of flip intervals was 58.287 FPS. These logs
do not establish visual correctness or cover a cold start on every route.

- Kokiri inserted silence in three windows. Records 2901–2949 included a
  231.7 ms pipeline call and 150.5 ms of silence. Records 4585–4638 had
  148.0 ms of silence with no pipeline creation. Hyrule's loss was at
  790–850. The first eight runs had no live shader stage miss.
- Ganondorf recorded 404 steps behind and 375 low audio signals without
  CPU or queue pressure. The 232821 recording had 1097 and 1006. Check
  the adaptive decisions separately from shader coverage.
- The ending logged 494 prefix reads. The windows overlapping the sepia
  sequence (90732–91723) contained 707.75 ms of silence without a pipeline
  build. The two windows at 100633–100741 contained 831.54 ms. The sole
  live stage miss took 576.06 ms to compile followed by 6.55 ms of SPIR-V
  generation and 375.27 ms of pipeline creation. The remaining 25.13 ms
  of silence fell in 77970–78028.
- The final snapshot held 250 learned variants. 245 were transient
  catalogue jobs. Four used known shaders and unpredicted fixed states
  or layouts. The remaining fragment source matched the previous ending
  snapshot byte for byte. It differs from catalogue key 76ddc33f74bb651f
  by inversion of the RGB operand of texture 0. Check that variant on
  a fresh cache before attributing the entire stall to compilation.

### Adaptive poses and audio reserve

On 2026-12-23 the Plus restored the guest, renderer, save and recorded
input of 20261221-232821 at 11601. End at 13600, with the same 2× player
and KMS trace as above. Local evidence is in build/plus-runs/pace649.
Count completed flips after restore. The END counters include the
records before the restore.

Increasing the fill target alone did not help. At 22, 24 and 26 blocks,
then in reverse order, upper FPS averaged 51.83, 51.20 and 51.34 per
setting. No run inserted silence. Moving the publication threshold from
14 to 18 gave 51.20 FPS. The rolling budget and guarded nine-block
minimum gave 51.47 and 51.05. Keep the 22-block target, 40 ms ALSA buffer
and 14-block publication threshold.

In a second experiment, vary only the minimum reserve for an optional
pose. Use a diagnostic guest retaining STEP samples until exit. Run
11, 14, 16, 16, 14 and 11 in that order. FPS and longest upper interval
cover the whole continuation. Sample unread blocks before each decision
from 11901 onwards, 850 samples per trial after five seconds of recovery.
Count all decisions, including those with a full queue.

| Minimum | Upper FPS | Longest ms | Mean unread | Fifth percentile | Below 11 |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 11 | 51.44 / 51.98 | 66.7 / 50.0 | 11.30 / 11.48 | 8 / 8 | 253 / 232 |
| 14 | 51.53 / 50.60 | 50.0 / 33.5 | 14.40 / 14.15 | 12 / 11 | 7 / 8 |
| 16 | 51.91 / 51.91 | 33.5 / 33.4 | 16.36 / 16.39 | 14 / 14 | 1 / 1 |

No trial inserted silence or logged an xrun or queue timeout. At 16
blocks the fifth percentile gained about 29 ms of audio. The reserve
can absorb a longer delay before the next DSP write. The short trials
do not establish a sustained FPS gain or measure speaker latency.

### Kokiri layout variants

Match the learned state, shader pair and vertex layout against the
ordered catalogue. The old snapshot learned 15 jobs with another layout
already resident, including four in Kokiri. The 231.7 ms call near 2948
was job 1360, the unpacked partner of job 480 (zero based). Keep both
when the second job already has a slot. The cold run kpair kept 884
handles in 642 slots and warmed 2760 transient jobs. Preparation took
185.50 s against 179.62 s. Minimum available RAM was 336.9 MiB against
326.2 MiB. These are single runs with different system cache histories.

With just that change, the full cold replay learned 38 variants instead
of 42. None was the other layout of a resident state. The longest upper
interval fell from 316.7 to 116.7 ms and inserted silence from 376.85 ms
to zero. Upper FPS stayed at 59.29 with 23 intervals above 50.5 ms.
The app interval around 2948 fell from 326.3 to 86.1 ms. The windows
near 945 and 4641 also improved without a comparable pipeline call.
Only the shader caches were reset. File cache effects remain possible.

The warm trace showed another cost at 4641. The guest had published
the record 0.06 ms before the app received it. Parsing took 7.2 ms
and drawing 59.5 ms. There were 29 texture decodes, 16 uploads and
no pipeline creation between receipt and display. A growing vector
could copy all prior texture pixels on that path. Reserve the existing
64 MiB limit as address space before the first insert. This leaves
the eviction threshold and byte comparisons unchanged.

Replay from boot to 4920 with --profile-off 4 to keep LATE timings.
With warm shader caches, the draw time at 4641 fell from 64.5 ms
(kctl) to 24.3 ms (pctl), and receipt to display from 77.7 to 45.6 ms.
Draw times at 50, 968 and 2948 went from 57.8, 35.9 and 40.0 ms to
52.3, 35.2 and 39.0 ms. The full cold pfull run with the original
eleven-block guard took 26.3 ms to draw at 4641. It reached 59.48 upper
FPS with 19 long upper intervals and no inserted silence. The first
scene still had a 133.3 ms gap.

### Combined Plus check

The Vulkan binaries in local package 36d8e5a901cd ran in an isolated
replay folder with the same tracing flags as 649e12e. Start empty at
Kokiri and share caches down the table. The other routes started with
different learned sets than in the nine-route run. Each row covers
one complete replay. Small differences in rates can be run variation.

| Route | Prep s | Upper FPS before / after | Lower FPS | Long upper before / after | Max upper ms before / after | Silence ms before / after |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Kokiri | 187.70 | 59.291 / 59.412 | 29.900 | 23 / 22 | 316.68 / 166.67 | 376.85 / 26.19 |
| 20261221-232821 | 5.11 | 55.358 / 55.149 | 29.871 | 27 / 27 | 116.69 / 116.76 | 0 / 0 |
| Ganondorf | 6.00 | 57.303 / 57.608 | 29.835 | 24 / 27 | 133.34 / 116.69 | 0 / 0 |

All three completed without queue or audio timeouts, dropped blocks
or ALSA xruns. The original three Kokiri windows now had zero inserted
silence and app intervals of 89.4, 96.7 and 84.4 ms. The three
underruns were at 19658–19715. Two consecutive fence samples were
165.2 ms apart and took under 0.03 ms each. No pipeline was built
there. The gap between samples alone does not identify the cause.

A full warm repeat with --profile-off 4 reached 59.392 upper FPS with
23 long intervals, a 116.7 ms maximum and no inserted silence. The
19656–19715 window still had a 110.1 ms app interval. Both panels
missed the requested refresh despite timely queueing. The LATE trace
classified upper frame 19674 (five refreshes late) and lower frame
19673 (six late) as flip delays. Upper parse and draw took 5.03 and
0.87 ms. Check submission fences, KMS commit and event times together
before assigning the delay to the GPU or display driver.

### Kokiri at the save

On 2026-12-23 the Plus reproduced the pause with the combined player
(`496f1d8`) and `VK_PLAY_TRACE=1`. Restore [a Vulkan state](../../../docs/savestate.md#replaying-recorded-input-from-a-savestate-on-the-plus)
at 19120 of `20261213-165552-kokiri` and run through 20171. The guest
opens save01.bin at 19675, about nine seconds after restore. Keep
Vulkan 2×, adaptive 60 FPS, the 22-block target and 16-block minimum,
`--profile 1 --profile-off 4 --measure 2600` and a fresh copy of the
state's save files per trial. Local evidence is in `build/plus-runs/flip19674`.

The diagnostic build buffered additional timestamps in memory until
exit. In `ram2` the previous upper flip (ID 531) reached the handler
0.059 ms after its KMS timestamp. The handler then spent **91.133 ms**
in the synchronous write of that flip's trace line while holding the
lock for both panels. The surrounding Vulkan fence waits took 0.025
and 0.020 ms. The next two pictures were already waiting in the app.
Times below are monotonic milliseconds relative to flip 531.

| Panel and queued ID | Ready | Submit due | Page flip call | KMS timestamp | Handler entry |
| --- | ---: | ---: | ---: | ---: | ---: |
| Upper 532 | −7.604 | 8.328 | 91.232–91.322 | 100.018 | 100.179 |
| Lower 274 | −6.963 | 21.138 | 91.329–91.350 | 96.134 | 96.182 |

Both submissions missed their deadlines before entering the driver.
The app now queues `VK_FLIP` and live `VK_COST` lines in the existing
log ring. The preparation workers still write directly before the
preparation marker. The trace format, rendering, KMS scheduling and
audio settings are unchanged. Without tracing the original player
had a 17.0 ms maximum app interval at the save in `plain1`.

The table gives whole short replay rates and counts of intervals
over 50.5 ms, then the worst KMS intervals and inserted silence in
the second containing 19674. Each pair is upper / lower. The first
row reproduced the fault before the A, B, B, A comparison.

| Run | Trace writer | FPS | Long intervals | Save max ms | Silence ms |
| --- | --- | ---: | ---: | ---: | ---: |
| baseline | caller | 57.722 / 29.686 | 3 / 3 | 200.01 / 200.01 | 81.56 |
| a1 | caller | 58.796 / 29.828 | 2 / 2 | 16.74 / 33.43 | 0 |
| b1 | log thread | 58.910 / 29.856 | 2 / 2 | 16.72 / 33.40 | 0 |
| b2 | log thread | 58.854 / 29.856 | 2 / 2 | 16.74 / 33.40 | 0 |
| a2 | caller | 57.833 / 29.714 | 3 / 3 | 166.69 / 183.34 | 66.23 |

The one-second windows began at 19667–19669 and ended at 19722–19729.
Both following seconds stayed below 17 ms upper and 34 ms lower in
all five runs. The other two long intervals on each panel fell in
second six, before the save. Each binary restored its own warmed
snapshot (72 learned pipelines in A, 11 in B) with a shared warm
Mesa cache. Neither built a pipeline during these short replays.
The CPU limit stayed at 1992 MHz, peak temperature was 57.22 °C and
neither cooling device activated. All 1052 records ran in each trial
with consecutive flip IDs, no log drops, queue timeouts or ALSA xruns.

For confirmation, compare `pace649/finalk` with `flip19674/fullcold`
from boot, both caches empty, `--profile-off 14` and tracing on. Each
processed 20172 records and built 38 pipelines during play, none in
the save window. The windows cover 19658–19715 and 19666–19727.

| Cold run | FPS | Long intervals | Route max ms | Save max ms | Silence ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Caller | 59.412 / 29.900 | 22 / 23 | 166.674 / 183.315 | 166.674 / 183.315 | 26.19 |
| Log thread | 59.392 / 29.906 | 22 / 25 | 116.645 / 116.687 | 16.705 / 33.373 | 0 |

The save window now had 60 upper and 30 lower pictures on time.
The new run had one more long lower interval in each cluster near
11195, 19055 and 19424, and one more upper interval near 19424.
One cold run per build cannot establish a change in overall rate or
in those clusters. In `fullcold` the CPU throttled during the 180.17 s
preparation and returned to a 1992 MHz limit before play. The earlier
run has no matching temperature log. Neither run lost trace lines,
timed out, dropped audio blocks or reported an ALSA xrun.

### Savestates on the Plus, 2026-12-23

Replay `20261213-165552-kokiri` with `VK_CHECK_IMAGES=1`, no guest
profiling, and use Quick save and Quick load to save and rewind. This
diagnostic reads and hashes both selected images before presentation on
every record. It makes realtime audio and timing comparisons invalid.

| Setting | Repeated guest frames | Upper hashes equal | Lower hashes equal |
| --- | --- | ---: | ---: |
| 30 FPS, lever 24 | 268–468 | 201/201 | 201/201 |
| Adaptive 60 FPS, lever 1048 | 269–458 | 183/190 | 190/190 |
| All eligible intermediate poses, lever 1048 | 266–430 | 163/165 | 165/165 |

In this earlier test at adaptive 60 the upper hashes differed at 273–279. The first four
and every frame from 280 matched. With 90 ones in `BOSS_PATTERN`,
the first restored picture matched, 267 repeated 266 and 268 showed
the original 267. Every frame from 269 matched. With formats 3 and 4 the guest starts
without the previous camera and model history. `interp_begin` in
`runtime/hle/interp.cpp` needs a previous camera to blend a pose even
when the pattern asks for one. The adaptive path also depends on live
queue and sound levels. Compare at 30 FPS to exclude these decisions.

With hashing off, the packaged player saved at 514 and refused a copy
missing the last 200 bytes of renderer.bin. It continued and loaded the
intact state twice. After the second load, 5069 of 5069 audio blocks
reached the sink with zero underruns through frame 2000. The initial
cold run logged 304 underruns. The title menu saved slot 1 with a
480×360 preview at 174 and loaded it from 1085. A fresh process also
opened that slot. Use a state saved without a script
for a standalone launch. A scripted state can require its input anchors.

Two starts of the final Linux package in the isolated test directory
loaded slot 1 at 174 and ended at 720. Both delivered 1861/1861 audio
blocks. The first learned 30 shaders and logged 107 underruns (50719
silent frames). The repeat with the same cache logged zero underruns.

### First pose after loading on the Plus

On 2026-12-27, start at 9641 in `20261221-024458` with the same input,
2× Vulkan and all eligible poses (`BOSS_PATTERN` set to 90 ones).
Save at 9651, run through 9666, then restore in a fresh player.
The two uninterrupted runs matched in all 52 panel hashes and both
streams. The restored audio matched across versions (52 PCM blocks).

| Saved guest | Upper hashes equal | Lower hashes equal | Extra poses in eight steps |
| --- | ---: | ---: | ---: |
| 4 (`short27/prSave15`, `prLoad15`) | 14/16 | 16/16 | 7 |
| 5 (`short27/prRetry16`, `prLoad16`) | 16/16 | 16/16 | 8 |

With 4, frame 9652 repeated 9651 and 9653 showed the original 9652.
Format 5 carries the last real camera and pose into the first draw.
For these image checks the saving player used the longer diagnostic
timeout from [the replay instructions](../../../docs/savestate.md#replaying-recorded-input-from-a-savestate-on-the-plus).
The direct synchronous write took longer than five seconds on the
card. Both restores used the normal player. Image readback and this
synchronous save preclude timing or sound quality comparisons.

Also check 9651–9666, 13261–13276 of `020004` and 63970–63985 of
Boss Rush with host states. Remove only POSE and set the format to 4
for the control. The first upper and first two lower pictures differ
in both versions because the host state lacks the Vulkan panels.
Of the other 45 upper pictures, 39 matched with 4 and 45 with 5.
All 42 remaining lower pictures matched both ways (`pdFull16`,
`pdOld16`, `pdNew16`). Adaptive play still depends on live pressure.

### GX 4 colour readback on the Plus

The unchanged Free Play binary at 9d26d56 stopped at record 90765 of
`20261219-154903-card-played` with `GX TextureCopy reading a pending
Vulkan colour attachment`. At frame 91200 the guest capture from boot
shows source 0x182447C0, destination 0x183E3300, 0xBB800 bytes,
dimensions 0x3C0 and 0x004003C0, flags 0xC. The 480×400 copy starts
112 rows into a 512×512 RGBA8 texture at 0x183AB300. The next draw
uses that texture and a 480×400 viewport. DisplayTransfer then selects
the output. Applying a panel crop to the copy would discard guest pixels.

**Synthetic checks.** The host fixture checks Morton order, row reversal,
centre samples, alpha, partial reads, unequal gaps, split ranges and the
decoded texture against `pica::texture_decode`. A separate instrumented
721-record Kokiri boot on PanVK forced a partial read and a repeat just
before DisplayTransfer. It then forced a second resolution via the
completed direct panel and compared the full tiled bytes. All 60 pairs
matched (30 lower, 28 upper and two cropped upper, 32,256,000 bytes).
These probes are artificial. They are excluded from the timings.

**Ending diagnostics.** Both candidates reached END ok with 117590
records from boot, using the corresponding Kokiri caches and
`--shot 91200`. The first read the coherent upload mapping. The second
uses a dedicated host-cached mapping, processes rows in eight-pixel
groups and rejects changed texture centres before the full comparison.
The two screenshots were byte-identical on both panels between builds.
The first run logged 466 prefix reads, the second 495. Neither needed a
retained panel read. These counts describe the actual rendering work
in each run. They are not counts of unique guest animation steps.

For complete one-second WINDOW entries inside 90766–91690, the mean
guest VBlank rate went from 30.91 (28 windows, 14.023 s silence) to
56.33 (16 windows, 0.938 s silence). Both include screenshot stalls.
The optimized run still underruns away from the shot. Later, around
frame 100678, both runs recorded one guest timeout. The second logged
a stage miss, 103.6 and 641.3 ms of compilation, 41.1 ms of SPIR-V
work and a 422.4 ms pipeline in that interval. Treat this separately
from the colour reads.

**Timing without screenshots.** Same eight inputs and saves as the
static Free Play build, PanVK, 2×, ALSA, four workers and
`VK_PLAY_TRACE=1`. Each replay ran from boot. Kokiri and Boss Rush
started empty. Ganondorf inherited a copy of Boss Rush's caches and
the others copies of Kokiri's. Boss Rush used `--frames 123398
--profile 1 --profile-off 14 --measure 2600`. Entries are reference
to candidate. Long intervals exceed 50.5 ms, upper/lower.

| Route | Records | Upper FPS | Lower FPS | Long intervals | Candidate silence (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Kokiri | 20172 | 59.475 → 59.439 | 29.907 → 29.903 | 21/20 → 23/22 | 42.125 |
| Boss Rush | 123399 | 58.787 → 58.685 | 29.932 → 29.935 | 70/70 → 66/67 | 72.146 |
| Hyrule | 14103 | 59.079 → 58.969 | 29.884 → 29.878 | 19/18 → 20/20 | 69.250 |
| Ganondorf | 13184 | 57.304 → 57.695 | 29.817 → 29.824 | 29/24 → 26/24 | 0 |
| Menu/songs | 21591 | 57.135 → 57.119 | 29.884 → 29.874 | 30/30 → 32/31 | 17.312 |
| First | 15392 | 56.438 → 55.677 | 29.834 → 29.804 | 34/31 → 31/32 | 181.021 |
| Old 1 | 14956 | 57.603 → 57.434 | 29.849 → 29.837 | 28/27 → 27/30 | 0 |
| Old 2 | 16907 | 55.788 → 55.951 | 29.845 → 29.841 | 30/33 → 35/33 | 0 |

All 239704 records completed with zero timeouts, colour reads or live
stage misses. The eight saved shader payloads matched after the 68-byte
headers. Both builds created 367 pipelines live (716.0 → 815.5 ms total,
7.673 → 125.495 ms worst). The longest pipeline was in Boss Rush at
100507–100563. The longest panel interval was 300 ms in First. Audio
went from 33 underruns (185.792 ms, all Boss Rush) to 46 (381.854 ms).
Minimum available memory went from 320704 to 311952 KiB, peak zone 0
from 71.1 to 72.2 °C. Warm preparation took 3.314–3.335 s, Boss Rush
161.697 s cold. Kokiri's 224.494 s preparation overlapped deletion
of previous test files on the same storage.

**Repeat runs.** Kokiri cold without concurrent file removal prepared in
164.032 s, then ran at 59.418/29.900 FPS with 94.729 ms silence near
the start, at different frames from the first run. Boss Rush prepared in
162.355 s and reached 58.890/29.935 FPS with 34.229 ms silence. Its
slowest live pipeline took 3.988 ms. First reached 55.912/29.837 FPS
with no silence and maxima of 116.67/133.36 ms. The 300 ms interval
and the 125 ms pipeline did not recur. All three finished with matching
shader payloads, zero reads, stage misses and timeouts. The figures
support similar throughput. They do not establish equal audio continuity.

**Bytes and displayed pixels.** A separate diagnostic build saved the
tiled source and output immediately after GX 4 at 91199 and 91200.
On the Plus, all 768000 source bytes matched the copied payload in both frames.

### Pipeline preparation on the Plus, 2026-12-22

These are **boot samples**, not sustained gameplay or boss fight results.
Use recording `20261221-232353` from its original save in a new test
directory per run. Stop with `--frames 720` (721 guest records including
frame zero). The input file alone does not stop the player at its last
recorded frame. Keep the BananaOS clock profile, private PanVK libraries,
audio and interpolation settings fixed. For the warm control copy only
the cold run's `test/mesa-cache` before launch. The app sets this path
unless MESA_SHADER_CACHE_DIR is already set.

| Start | Pipeline creation, total ms | Silence at 48 kHz | Underruns | Top / bottom flips per second | Longest top gap |
| --- | ---: | ---: | ---: | ---: | ---: |
| Empty Mesa cache | 17864 | 18.81 s | 1894 | 20.87 / 11.69 | 5117 ms |
| Copied Mesa cache | 62 | 1.89 s | 193 | 46.55 / 26.10 | 900 ms |
| Empty Mesa and explicit empty VkPipelineCache | 17874 | 18.83 s | 1895 | 20.89 / 11.68 | 5133 ms |
| Empty Mesa, prepare before play (prototype) | 17603 | 0 s | 0 | 55.89 / 29.03 | 117 ms |

One run per row. The prototype spent 19.21 s preparing 72 states
(77 layout variants) **before** play. The rate is (completed flips - 1)
divided by elapsed time between first and last valid KMS events on each
panel. It excludes preparation and includes title transitions. A flip
can show an interpolated picture. This trace does not classify the
pictures by origin. Trace logging itself can affect pacing.

The first two runs each created 78 pipelines including the transfer
pipeline. Both had 49 new shader stages and 63 stage hits. Cold / warm
wall time in ms was 5 / 5 for source generation, 2 / 2 for conversion,
1095 / 1104 for glslang including initialization, 408 / 415 for SPIR-V,
26 / 23 for module creation, 35 / 34 for texture decode, 78 / 67 for
upload recording, 21 / 20 for upload queue waits and 43 / 28 for frame
fences. Upload recording includes any flush triggered by a full buffer.
The driver pipeline call explains most of the cold penalty. The explicit
cache reported 2080544 bytes. Reusing its serialized data was not tested.
A persistent SPIR-V cache alone would leave the cold driver cost in place.

For a development capture set `VK_CAPTURE_RECIPES` to a new absolute
file path in an isolated replay directory and `VK_SKIP_PREPARE=1`.
Copy the resulting file under build/ and set `PLAY_RECIPES` to its path
when building with PLUS_VULKAN=1. Use only a trusted capture from the
same game, state layout and renderer revision. The capture contains
game-derived shader text. Keep it, the generated include and the resulting
private binary out of git and distribution. Omit PLAY_RECIPES for the
ordinary build. The generated list stores source pairs and fixed state
including vertex packing.
The player compiles current Vulkan GLSL and creates fresh pipelines
through the live cache before starting the guest. Different live sources
or state still take the normal miss path. Mesa owns its driver binaries.
Regenerate the list after changes to translation or state layout.
This is a route-specific warmup for the general renderer. It does not
cover every material. The preparation build uses the Linux message board on the panels before
the first game present. These early parallel trials used two workers.
To repeat that setting today, use VK_PARALLEL_BOOT=1 (set by play.sh)
and VK_BOOT_WORKERS=2. The player joins all workers before starting the
guest. Capture forces serial preparation. Unset VK_PARALLEL_BOOT for
the single-thread control.

Concatenate matching binary captures under build/ for a combined list.
The generator deduplicates by source pair, fixed state and vertex packing.
The five routes below gave 144 distinct sources, 208 fixed states and
228 pipelines. With an empty Mesa cache the combined list took 56.64 s
serially and 35.00 s on two workers. Minimum sampled MemAvailable was
493244 and 422684 KiB respectively, sampled every two seconds after
the launcher's initial five seconds. Both starts through frame 720
ended cleanly without underruns. No board failure was logged. Physical
inspection of the progress text is pending.

Set `VK_PLAY_TRACE=1` for VK_COST (monotonic end ms, operation, elapsed
ms) and VK_FLIP (panel index, vblank ns, queued id). Use WINDOW and
LEDGER for audio, CPU and frame waits. Stage hits compare exact sources.
Pipeline hits count state lookups after the per-material shortcut.
Neither counter reports internal driver hits. VK_PLAY_PIPELINES=1
requests the separate empty pipeline cache experiment.

### Full routes with the combined list on the Plus, 2026-12-22

These measurements use the general free-play renderer, including the
boss row. Each route starts from its own original save and ends at the
input file's final frame count (pass one less to --frames). The baseline
prepares the 77 boot variants, starts with a copy of the Mesa cache from
the boot sample and writes a local capture of every distinct variant
encountered. The comparison uses the combined 228 variants, two workers
and no capture. Its first personal replay starts with an empty Mesa cache.
The other four start with separate copies of that run's Mesa cache.
These full runs compare configurations. They include capture overhead
on the baseline side. Use the boot experiment above for the isolated
driver-cache comparison.

| Route | Guest records | Top before / after | Bottom after | Silence before / after (s) | After underruns | Min available KiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 232353 | 14956 | 51.91 / 57.66 | 29.85 | 20.934 / 0 | 0 | 365500 |
| 232821 | 16907 | 50.97 / 55.74 | 29.83 | 19.639 / 0 | 0 | 414588 |
| Kokiri | 20172 | 57.00 / 59.48 | 29.91 | 11.402 / 0.0084 | 1 | 430504 |
| Hyrule | 14103 | 56.00 / 59.34 | 29.89 | 9.352 / 0 | 0 | 443476 |
| Boss | 13184 | 52.43 / 57.76 | 29.82 | 17.814 / 0 | 0 | 391372 |

The displayed rates here approximate new pictures per second from
MEASURE pictures on the display (completed intervals on each panel)
divided by the reported measurement duration rounded to 0.1 s. They
include transitions. They exclude preparation (35.61 s cold, 3.19 to
3.21 s warm). Guest records are not a count of displayed pictures.
The top includes interpolation. The counters do not split out interpolated
pictures. MemAvailable was sampled after five seconds and then every
two seconds on the comparison runs. All five ended cleanly without
guest or app frame timeouts. The Kokiri underrun (402 silence frames)
fell in guest frames 914-976. No new fixed state beyond the initial
208 was reported. This count alone cannot rule out a new layout variant.

In the baseline series Hyrule, Boss and 232821 first failed the guest
quiet timeout at frames 0, 14 and 0 respectively. Retrying after sync
and a 12 s settling interval after staging the files gave the complete
runs above. The cause of the failed starts is unknown. The watchdog
was unchanged. The comparison uses the same settling interval.

Two further passes used the same warm cache seed in separate directories.
All nine reference runs ended with END ok and no frame timeouts. Neither
repeat inserted silence. The highest thermal_zone0 sample across the
six repeats was 63.3 C (Boss, third run). These samples do not isolate
temperature as a cause of rate differences.

| Upper displayed FPS | First | Second | Third |
| --- | ---: | ---: | ---: |
| Kokiri | 59.48 | 59.48 | 59.48 |
| Hyrule | 59.34 | 59.03 | 58.88 |
| Boss | 57.76 | 57.89 | 57.69 |

The 232353 replay still had 27 top intervals of at least four refreshes.
The personal routes and Boss remain below 58.8 FPS. The combined list
uses the routes under test, so this is not a test of coverage on unseen
routes. There is no background substitute for missing pipelines. A new
combination still compiles synchronously before its draw. Visual parity,
power source, long-term thermal stability and manual acceptance remain
open.

### Boot checks on the Plus, 2026-12-21

All checks started the game code from boot. The no-script check used
a copy of the player's save and settings with only a frame limit and
a panel grab. Both displays showed the title sequence at frame 440,
including the Start prompt and the FPS counter. It reached END ok
after 1501 records. This did not test a human button press.

The recording `20261213-170224-hyrule` exercised file selection,
lighting, walking and riding. With a partially warm driver cache,
the longer run reached END ok after 10301 records. The 173.4 s
measurement included startup, scene changes and the frame 6450
panel grab. The top displayed 9993 new pictures (about 57.6 FPS),
the bottom 5120. ALSA reported 113374 inserted frames at 48 kHz
(2.36 s), zero xruns and zero guest audio drops. The renderer
uploaded 297 images and used 332 materials and 97 pipeline states.
The app's sampled VmHWM reached 137016 KiB. No one listened to the
speakers. These figures are for the free play path, with live shader
compilation and no recorded specializations. The fixed fight result
does not predict its speed.

### Boss Rush and local shader snapshots on the Plus, 2026-12-22

Recording `20261222-020428` ends at 123399. Use its original save,
`--frames 123398 --profile 1 --profile-off 14 --measure 2600` and
`VK_PLAY_TRACE=1`. A 600 s measurement cuts this replay short even
with the correct frame limit. The earlier manual run had 36.27 s
of inserted silence and 13 guest timeouts. Its log lacks flip timing.

The full baseline used the 228-variant player and an empty private
Mesa directory. Capture serialized preparation (56.69 s), then wrote
each new variant before pipeline creation. During play the driver
spent 39.014 s in 142 graphics pipeline creations. 105 new stages
took 1.044 s in glslang and 0.726 s generating SPIR-V. The longest
individual compile, SPIR-V, decode, upload, upload wait and fence
samples were 15.3, 16.4, 2.0, 5.6, 12.9 and 32.5 ms respectively.
The longest pipeline call took 402.6 ms. Several ran back to back.

| Burst, seconds from first top flip | Guest record range of enclosing WINDOW lines | Pipeline calls | Driver ms | Silence ms in those windows |
| --- | --- | ---: | ---: | ---: |
| 238.35–240.57 | 14003–14033 | 7 | 2216 | 2179 |
| 316.22–319.55 | 18565–18658 | 10 | 2599 | 2495 |
| 446.71–451.45 | 26145–26313 | 9 | 2610 | 2475 |
| 663.44–666.05 | 38916–38960 | 7 | 2603 | 2619 |
| 700.93–705.31 | 40995–41191 | 5 | 1861 | 1746 |
| 944.22–946.83 | 55456–55465 | 13 | 2602 | 2625 |
| 1685.58–1689.32 | 99349–99399 | 10 | 3728 | 3806 |

These clusters include adjacent effects. Match monotonic VK_COST
end times and durations to VK_FLIP timestamps. Associate audio with
the next WINDOW summary in log order. A long stall extends that
window. Of 36.853 s silence, 36.613 s fell in windows containing
a pipeline call over 30 ms. Including one neighbouring window on
either side leaves 10 ms unexplained around guest records 490–551.
This establishes a timing association without identifying individual
effects by name or assigning a precise guest frame to each underrun.

Concatenating the old and new captures under build/ and deduplicating
gives 340 program/state combinations and 370 variants. The 132 extra
states therefore undercount new pipelines by ten. All 228 original
variants remain. The host shader-list walk over the USA Rev 1 RomFS
and matching code.elf found 11173 material rows and 1078 fragment
programs including code materials. A local comparison of List::glsl
and vertex_glsl against the combined capture matched all 248 fragment
sources and the one vertex source byte for byte. The most frequent
fixed state with packed vertices occurs 104 times. There are 38
distinct fixed states excluding the program and packing. Crossing all
1078 fragments with those states and both layouts would generate
81928 jobs. A local importer can regenerate sources and join a sparse
list of known state/layout associations. Deriving that list from
static materials alone remains open. Live changes still require the
synchronous miss path. Never skip a draw while a job is pending.

#### Cache controls

The launcher hashes the executable (including the translator,
glslang and pipeline layout), guest, code.elf and private PanVK
library. Only the matching build may reuse the private
`$XDG_CACHE_HOME/vulkan.bin` snapshot. The file contains exact
sources, SPIR-V and up to 256 additional pipeline recipes. Only
trusted local files are supported. The CRC detects accidental damage.
The reader limits the file to 16 MiB and checks lengths and indices
before publishing anything. A changed snapshot is flushed, synced
and renamed on normal shutdown. An interrupted session can lose new
discoveries. The preceding snapshot remains usable. A build without
PLAY_RECIPES can learn from scratch. Capture and skip-preparation
runs bypass snapshots. Keep snapshots out of distributions and git.

The following separate boot probes used the old list, the first 1251
records of the same input and fresh copies of the indicated caches.
The snapshot also learned three variants and two stages on the first
run. Times cover preparation. Explicit cache initialization is extra.

| Mesa | Snapshot | Explicit driver cache | Workers | Preparation ms | Min available KiB |
| --- | --- | --- | ---: | ---: | ---: |
| empty | no | empty | 2 | 34945 | 454004 |
| empty | no | restored | 2 | 3314 | 414560 |
| warm | no | none | 2 | 3237 | 477836 |
| warm | yes | none | 2 | 256 | 519880 |
| warm | yes | restored | 2 | 195 | 440252 |
| empty | no | none | 3 | 27880 | 396716 |

The development probe serialized 6097920 bytes with
vkGetPipelineCacheData. Reuse took 30 ms with empty Mesa and 22 ms
with warm Mesa. It avoided cold driver work but offered only about
39 ms net over warm Mesa plus the snapshot in one comparison, with
lower sampled memory headroom. Keep Mesa and omit explicit driver
persistence. Parallel boot now defaults to four workers. Set
VK_BOOT_WORKERS=2 or VK_BOOT_WORKERS=3 for the earlier limits. Workers join before play.

#### Complete runs

All rows use the BananaOS launcher, private test files, the original
save for each input and VK_PLAY_TRACE. Rates are completed KMS flip
intervals divided by first-to-last flip time on each panel. They
include interpolated pictures without separating them from original
pictures. The 30 Hz game logic is unchanged. The baseline uses
capture and serial boot. The new build uses three workers without
capture. These are configuration comparisons, one run per row.
Each warm run copied the cold run's Mesa and shader snapshots.

| Boss Rush, 123399 guest records | Prepare s | Top / bottom FPS | Longest top / bottom ms | Silence s | Underruns | Guest / app timeouts | Min available KiB |
| --- | ---: | --- | --- | ---: | ---: | --- | ---: |
| 228 variants cold | 56.686 | 57.419 / 29.404 | 4000 / 4000 | 36.853 | 3736 | 13 / 0 | 369416 |
| 370 variants cold | 47.373 | 58.865 / 29.930 | 250 / 250 | 0.246 | 37 | 0 / 1 | 348064 |
| 370 variants warm | 0.298 | 58.872 / 29.933 | 167 / 183 | 0.076 | 17 | 0 / 0 | 444020 |

All three ended OK with 1048 uploads and 1098 materials. Top p99
intervals were 33.3 ms in all three. Top intervals over 50.5 ms
fell from 109 to 70 and 68. Peak sampled zone 0 temperatures were
70.0, 67.5 and 65.6 C. The cold app waited 1380 ms for its first
record. The snapshot occupied 2400210 bytes. Neither new run built
any gameplay pipeline or shader after preparation. Both still lost
about 75 ms of sound around records 64078–64198 with repeated
26–28 ms GPU fence waits. The cold run also lost 157 ms near the
start and 14 ms around record 57700. Investigate these separately.

| Warm route | Top FPS | Bottom FPS | Longest top ms | Min available KiB |
| --- | --- | --- | --- | ---: |
| 20261221-232353 | 57.77 | 29.84 | 117 | 417968 |
| 20261221-232821 | 55.98 | 29.85 | 117 | 417372 |
| 20261222-020004 | 56.03 | 29.84 | 117 | 458112 |
| Kokiri | 59.48 / 59.48 / 59.48 | 29.91 / 29.91 / 29.91 | 100 / 100 / 117 | 432508 |
| Hyrule | 59.16 / 59.32 / 59.32 | 29.89 / 29.88 / 29.88 | 117 / 117 / 117 | 448312 |
| Ganondorf | 57.50 / 57.73 / 57.77 | 29.82 / 29.82 / 29.83 | 117 / 117 / 117 | 405764 |

All twelve warm routes ended OK without inserted silence, timeouts
or live compilation. Preparation took 297–323 ms. These measurements
do not establish visual parity, battery behaviour or coverage of
unseen scenes. Manual acceptance remains pending.

#### Manual holdout, 20261222-121725

A separate cold session with the 370-variant build ended cleanly.
The player reported stutters during inventory selection, item use
and songs. The log shows 329 underruns (155371 silent frames at
48 kHz) and zero frame timeouts. It cannot attribute a specific
miss to an action. The snapshot learned 12 variants across 10 new
program/state combinations. All nine additional fragment sources
matched the local material walk exactly. All fixed states occurred
in the earlier list when ignoring program and packing. The local
union now has 382 variants, 350 program/state combinations, 257
fragment sources and one vertex source. The installed player still
embeds 370 variants. Reserve the 12 additions for independent
validation of automatic selection before tuning against them.

### ROM recipe experiment on the Plus, 2026-12-22

Build the two host tools, then generate a private catalogue and a bounded
boot list. No recording, prior import or device is needed. The generator
checks the USA Rev 1 image with romtool and extracts its ELF into a
temporary directory below the output. An optional --code path checks
an existing import for byte equality. The SPIR-V pass uses a C++20 compiler
and glslangValidator. Keep the output and any player built with it under
build/. This is an experiment, not the installed player's preparation list.

```sh
cmake --build build --target romtool shader-list
python3 tools/linux/vulkan/rom-recipes.py "$ROMFILE" build/vk/auto --spirv
python3 tools/linux/vulkan/recipes.py build/vk/auto/boot.bin >build/vk/auto/recipes.inc
python3 tests/tools/rom-recipes-check.py
```

For a single build from the ROM, use the cross environment in Free play
above after building the host tools. This runs the generator inside the
build, with no reference files or imported ELF argument.

```sh
PLAY_ROM="$ROMFILE" TUNE_PLUS=1 bash tools/linux/vulkan/game-build.sh
```

The embedded recipes and fragment SPIR-V make this executable private.
PLAY_CATALOG can point to an existing catalogue. Both build paths run
recipes.py --precompile with the current converter and glslangValidator.
They ignore any old spirv/ directory. The host needs a C++20 compiler
with function sections and a linker supporting --gc-sections.
To build only the resident prefix for comparison, pass boot.bin as
PLAY_RECIPES to the free play build. Use --limit to lower
the default 768 jobs. Repeat --archive PATH with exact RomFS paths from
archives.json to put their union first within the same limit. This host
experiment does not detect scene changes at runtime.
For validation only, append --reference FILE once per
capture in chronological order. Each group excludes every preceding group.
The generator finishes selection before reading captures. For material
coverage it removes the live player's instance and sampler bias markers
and restores varying declarations before comparing the two source texts,
the twelve State fields after program and the packing bit. Several
specializations can describe the same material. A process-local program
number is meaningless across runs.
Repeat --snapshot FILE to report learned jobs and missing variants in
a local vulkan.bin. This reads the snapshot after selection and checks
its size, CRC, stage framing and indices. The reported cache identity is
informational. A snapshot can span multiple plays and stops learning at
256 jobs. With --spirv the report also counts exact binary matches
against the offline SPIR-V for each material, vertex first and fragment
second. A specialized stage can match the material and differ in bytes.
The comparison uses the base recipes. The live player also prepares
the [white IA8 alternative](../../../docs/architecture/12-vulkan.md#constant-colour-through-smoke)
after ranking. Its generated fragment is absent from sources.bin, so
--snapshot counts it as unknown and lists a learned use as missing.
Check the stage-miss trace to tell whether play required compilation.

sources.bin contains the vertex source then each 16-digit fragment key
immediately followed by its source, all NUL terminated. catalog.json lists
[state, packed, key] in priority order. archives.json maps 963 RomFS paths
to indices in that list (up to 298 per path). origins.json retains every
possible matching model, material and override or code template per key.
An origin is a candidate, not an observed draw. coverage.json includes
the field order, state histograms, missing sources for job selection
(unassigned), hits per tier and individual reference states. The Always depth code
includes disabled depth tests. State cannot distinguish these from an
enabled Always comparison. Packed uses the 36-byte input, unpacked the
128-byte input. Capture counts describe unique variants, not draw frequency.

#### Derivation and boundaries

Ghidra 12.2 headless and the NDK llvm-objdump on our USA Rev 1 ELF
confirmed the following paths. REA had no open target or retained records
for this SHA-256. Its present evidence filter requires a full digest and
its Ghidra provider failed readiness. The older short IDs in shaderlist.cpp
are historical references.

* 0031FF64 resolves the material and mesh chunks at model +0x28 and +0x30.
  004C34AC builds the material, including the blend record. 003F9B5C
  selects six stages through 003146E4. The shader-list observer runs
  before source deduplication so two materials sharing text retain both
  states. The RomFS walk found 11173 materials, zero undecoded, plus
  23 code materials. Of 1078 fragment texts, 816 have one distinct normal
  CMB state, 164 have several and 98 have none. This excludes packing.
* 003FAD68 reads culling at +4 (1 back, 3 disabled in this image).
  00408E24 also reads winding. Renderer settings +0x230 temporarily
  override it. +0x134 selects depth testing, +0x135 writing and +0x136
  the comparison. 00314108 places the write flag at bit 12. 00314098
  disables testing and writing. With settings byte +0xB set, the write
  comes from settings +0x1BA (literal at 003FAF48), alpha testing is
  disabled and an opaque material can blend. Fog is a scene choice.
  ASSUMPTION: normal winding, full colour mask except unknown alpha,
  triangle lists for CMB and both override write values where tested.
  A captured different mode, cull or mask for an identified draw refutes it.
* ASSUMPTION: sklm's mshs entries pair a shape index and material byte.
  shp offsets reach sepd, whose mask at +10 selects active descriptors
  (type at +44, step 28 bytes). Their types predict replay-native.cpp's
  packable decision. All material references resolved. Live fixed values
  and component counts can disprove the prediction. No geometry is
  substituted into the renderer.
* 0033AB60 branches on object fields +0x248 and +0x282 before handing a
  template to 00348F34. 003FB5EC calls 003FB9AC, which binds records
  at +0x28 and fetches colours separately from mutable object data.
  Template +0x1C bit 0x20 chooses triangles over strips at 00313444.
  Bit 2 (mask 0x04) disables culling at 0040FB94. 0040FBC8 selects
  a 36-byte blend record from 004E07E0 using +0x20. 0040FC34 selects
  depth tables at 004E0870 using +0x22, with index 2 disabling depth.
  ASSUMPTION: the unpacked variant of each static template can occur.
  Runtime-built records have no static template address. The bounded
  strip guesses use only code combiners and the first five routes.
  Neither templates nor captures identify individual songs, spells,
  particles or menu actions. Animation-driven changes to fixed state
  remain unverified.

#### Coverage and cost

The first five routes contained 738 records before deduplication. The
normal and override-off-write columns try both layouts (2652 and 3512
jobs). The frozen prediction uses mesh layouts and effect classes (3620
jobs). Its boot list and catalogue were byte-identical across validation.
After opening both holdouts, reading the static template fields above
added 24 jobs. Only the frozen columns test independent prediction.

| Group | Variants | Fragment texts | Normal | Override write off included | Frozen | Later catalogue | Boot |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Five routes | 228 | 143 | 180 | 183 | 224 | 225 | 140 |
| Boss Rush additions | 142 | 126 | 125 | 129 | 139 | 141 | 40 |
| Manual additions | 12 | 11 | 12 | 12 | 12 | 12 | 7 |
| Union | 382 | 257 | 317 | 324 | 375 | 378 | 187 |

The following sizes count each stage used by the group once, including
the common vertex. Extra jobs are absent from this group, not necessarily
unused elsewhere. Generation cost is shared across all three groups.

| Group | GLSL bytes | Host SPIR-V bytes | Catalogue missed / extra | Boot missed / extra |
| --- | ---: | ---: | ---: | ---: |
| Five routes | 291910 | 1131768 | 3 / 3419 | 88 / 628 |
| Boss Rush additions | 256455 | 983576 | 1 / 3503 | 102 / 728 |
| Manual additions | 35565 | 145480 | 0 / 3632 | 5 / 761 |
| Union | 513196 | 1968872 | 4 / 3266 | 195 / 581 |

All groups share one vertex source. The manual group reuses two fragment
texts. The 3644-job catalogue covers 1073 fragment texts and 63 fixed
states. Four observed unpacked jobs remain unexplained. 3266 candidates
were absent from the recordings. The boot list has 581 unobserved jobs
and misses 195 known ones. Archive frequency and preference for common
actors and UI are weak predictors of when a shader first appears.

A generation run without references or SPIR-V peaked at 154796 KiB
on the host (Linux child ru_maxrss). Its boot.bin, catalogue, archive
index and sources matched the scored run byte for byte.
The host took about 2.5 s to generate recipes and 19–21 s for all
1079 SPIR-V stages in eight processes (glslangValidator 16.6.0).
SPIR-V occupied 8303160 bytes. The manual snapshot's 257 fragments
matched exactly. The vertex differed (65212 bytes host, 65228 ARM64),
so keep compiling it on ARM64. Do not mix host files into player caches.
The existing player key covers the executable, guest, driver and game
code. A distributable import cache would also need the host converter
and compiler identity, format version and source checks.

A private headless ARM64 harness on the Plus used the player's
prepare_boot, three workers, make_pipeline, render pass and descriptor
layout with the private PanVK driver. No display, guest, audio or game
resources were active. The 768 jobs share 642 states and 305 stages.
One sample per row. Available memory was sampled once per second.

| Mesa | Stage input | Preparation ms | Minimum available KiB |
| --- | --- | ---: | ---: |
| Empty | Empty | 55167.62 | 712220 |
| Warm | Restored snapshot | 398.78 | too short to sample |
| Empty | 304 host fragments, vertex compiled on Plus | 50023.83 | 705628 |

The two cold snapshots matched for all 305 stages by source and binary
despite different insertion order. The single 5.14 s difference needs
repetition. This measures preparation only. BananaOS declined a direct
launch outside its library. The subsequent replays below used a registered entry.

Keep the existing limits. play-resources.h retains two pipeline handles
per fixed state and program across texture clears. 642 states leave 894
of 1536 slots before learned and live additions. A full catalogue cannot
be resident. MaxDraws also sizes draw arrays, descriptors and two uniform
banks (2 x 1536 x 4352 bytes). The 16 MiB snapshot and 256 learned jobs
are independent bounds. Keep progress reporting through the worker join.
Next test archive-driven admission before scene draws, fence-safe retirement
and synchronous misses. Background work must never skip a draw.

#### Retaining a prefix and warming the remaining pipelines

Use `PLAY_CATALOG=build/vk/auto` instead of PLAY_RECIPES in the
PLUS_VULKAN build to try the whole local catalogue. The two build options
are mutually exclusive. recipes.py verifies that boot.bin is an exact
prefix of catalog.json using both original shader texts from sources.bin.
It still caps the resident list at 768. The experimental input limit of
4096 unique jobs leaves room above the USA Rev 1 catalogue, including
the resident prefix. A malformed or mismatched prefix stops the build.
Do not distribute the resulting include, executable or snapshot.

The render thread prepares shader pairs and assigns cache slots for the
resident prefix and learned variants only. Extra jobs have no slot.
Workers create their pipelines with the normal render pass and destroy
them immediately, before any command buffer can refer to them. The
intended reuse comes from Mesa and the retained stage words. A later
draw still calls the normal synchronous pipeline path on a miss. If the
player learned one of these transient variants last time, its job now
gets a persistent slot and runs once. A capture omits transient work.
There is no background Vulkan work after the preparation barrier.
Each worker owns at most one temporary handle at a time.
This leaves MaxDraws, the learned limit and snapshot limits unchanged.

The first full Kokiri run used boot.bin alone. Of 42 live pipeline
creations, 17 introduced a new fragment source. All 17 took over 16 ms.
All 25 reusing an existing fragment took under 16 ms, including the three
jobs absent even from the full catalogue. The 42 calls took 6096 ms
combined. The app snapshot contained 321 fragment stages, all byte
identical to the PC output when matched by exact GLSL. This is the reason
to test driver warmup separately from retaining pipeline handles.

#### Complete ROM catalogue replays on the Plus

These runs used the BananaOS menu. An isolated launcher restored the
original launcher before executing the test player. SHA-256 checks
confirmed that the installed executable and launcher were unchanged.
Each replay had its own save copy, input, log, Mesa cache and snapshot.
No recording supplied recipes. Both cold Kokiri trials used the same
20172 records, three workers, VK_PLAY_TRACE, the same driver, 2x panels
and the same 768 resident variants. The catalogue also created 2876
temporary pipelines. The two cold catalogue runs started independently
with empty caches and compiled their own SPIR-V on ARM64. The host SPIR-V
was used only for comparison. Each row is one run. Preparation excludes
guest startup. Minimum available memory was sampled every two seconds.
Sampling for the prefix-only control started during preparation.

| Route and cache | Preparation s | Top / bottom FPS | Longest top / bottom ms | Silence s | Underruns | Guest / app timeouts | Min available KiB |
| --- | ---: | --- | --- | ---: | ---: | --- | ---: |
| Kokiri prefix only, cold | 56.110 | 57.813 / 29.401 | 1217 / 1217 | 5.692 | 579 | 1 / 0 | 410924 |
| Kokiri catalogue, cold | 197.180 | 59.475 / 29.906 | 117 / 100 | 0 | 0 | 0 / 0 | 412912 |
| Boss Rush catalogue, cold | 197.586 | 58.884 / 29.931 | 267 / 283 | 0.234 | 35 | 0 / 0 | 361248 |
| Hyrule, warm | 3.604 | 59.339 / 29.884 | 117 / 100 | 0 | 0 | 0 / 0 | 443888 |
| Ganondorf, warm | 3.589 | 57.440 / 29.817 | 117 / 133 | 0 | 0 | 0 / 0 | 381996 |
| 20261222-121725, warm | 3.622 | 57.447 / 29.880 | 100 / 117 | 0 | 0 | 0 / 0 | 420876 |
| 20261222-020004, warm | 3.593 | 56.364 / 29.816 | 150 / 150 | 0.003 | 1 | 0 / 0 | 383428 |
| 20261221-232353, warm | 3.635 | 57.414 / 29.849 | 117 / 133 | 0 | 0 | 0 / 0 | 385416 |
| 20261221-232821, warm | 3.609 | 55.824 / 29.847 | 117 / 117 | 0 | 0 | 0 / 0 | 377588 |

Ganondorf used a copy of the Boss Rush test caches. Each other warm
replay used its own copy of the cold Kokiri test caches. Those copies
included 145 and 42 learned variants respectively. Only three of each
set fell outside the catalogue, so promoting repeated jobs gave 3647
total jobs in each warm run. The warm timings exclude copying the caches.
The 20261222-121725 menu and song replay completed 21591 records with
724 uploads and 753 materials. Seven of the twelve manual additions were
resident. None were learned in Kokiri. The five others appear among
40 newly learned variants, maximum live pipeline cost 1.559 ms. This
compares a replay against a manual session with different starting caches.

Across the eight catalogue runs, all 239704 records completed without
timeouts or shader stage misses during play. The renderer created 367
live pipelines. Six runs had no underruns. Apart from Boss Rush the
only underrun was 148 silent samples around records 9990–10050 of
20261222-020004. Ganondorf and the personal routes remain below the
58.8 FPS target. These measurements do not establish visual accuracy
or coverage of every gameplay path.

The catalogue build translated 1073 fragment sources and one vertex
source during preparation. Every fragment matched the host SPIR-V
byte for byte. Neither cold catalogue run compiled a shader stage in play.
This still leaves pipeline creation on demand. In Kokiri the same 42
calls cost 30.294 ms total, maximum 1.359 ms. In Boss Rush, 145 calls
cost 137.796 ms total, maximum 5.822 ms. Each run included three variants
absent from the catalogue. Those six calls all took less than 0.6 ms.
The 1048 uploads and 1098 materials in Boss Rush agree with the 370-job
reference. This is not a pixel comparison.

All 123399 Boss Rush records completed. Peak sampled temperature was
66.25 C. The top flip interval exceeded 50.5 ms 64 times. No pipeline
creation in play took a whole refresh. Around records 11434–11495 the
app reported 203.5 ms waiting and 6648 silent samples, without a pipeline
creation in that window. The trace does not establish why. Records
57678–57733 lost 1067 samples with fence waits up to 33 ms. Records
64081–64199 lost 3528 samples with repeated 26–28 ms waits, as on the
learned-list build. Total silence was 11243 samples at 48 kHz. The
variation from the previous 370-job cold run is small and the comparison
does not establish an FPS improvement over that player.

#### Shorter cold preparation on the Plus

The ROM build embeds one word array per distinct fragment binary.
The snapshot still indexes stages by exact original source. On a
snapshot miss the player copies the embedded words for that source.
The vertex and any new source encountered in play still use ARM64
glslang. The launcher includes the entire executable in the cache key.
Capture-only builds using PLAY_RECIPES still compile on the device.

The generator emits a permutation with the first job for each binary
ahead of all reuse jobs. This reduces the chances that workers compile
the same shader at the same time. Slot allocation and learned promotions
still use catalogue order. Extra learned jobs follow the permutation.
The host compiles identical converted text once and retains all original
keys for scoring. The 1073 catalogue fragment sources still have 1073
different binaries in this build.

A rejected experiment selected fog in a uniform branch at byte 2756
and cut the number of different fragment modules to 539. With four
workers and embedded fragments, cold Kokiri took 120.204 s in catalogue
order and 77.146 s after reordering. Pipeline calls over 16 ms fell from
868 to 539. Cold Boss Rush took 77.704 s. All eight replays completed
without stage misses, but the upper panel fell from 57.440 to 56.366 FPS
in Ganondorf and from 57.447 to 55.788 in the menu and song replay.
The other personal runs dropped by 0.650–2.059 FPS. Keep the original
fog specializations and draw layout.

The retained build used four workers, embedded fragments, the reordered
queue, and the original vertex and fragment shaders. The executable grew
from 14495544 to 22933248 bytes. Host SPIR-V preparation took 20.99 s
in the scoring run. Both cold runs compiled only the vertex on ARM64.
Each had 1073 pipeline calls over 16 ms during boot. The two cold
preparations saved 43.96 and 41.08 s. The remaining wait is mostly in
the driver. In Boss Rush the four workers spent a combined 609 s in
pipeline creation.

The same isolated launch, input and cache-copy protocol as above gave
the following results. Each row is a single replay. The delta compares
the upper display with the three-worker full catalogue on that route.

| Route | Prep s | Top / bottom FPS | Top delta | Silent ms | Underruns | Max live pipeline ms | Min available KiB |
| --- | ---: | --- | ---: | ---: | ---: | ---: | ---: |
| Kokiri cold | 153.223 | 59.475 / 29.907 | 0.000 | 0 | 0 | 2.289 | 342860 |
| Boss Rush cold | 156.501 | 58.787 / 29.932 | -0.097 | 185.792 | 33 | 7.673 | 320704 |
| Hyrule warm | 3.328 | 59.079 / 29.884 | -0.260 | 0 | 0 | 3.154 | 422756 |
| Ganondorf warm | 3.359 | 57.304 / 29.817 | -0.136 | 0 | 0 | 3.824 | 376784 |
| 20261222-121725 warm | 3.342 | 57.135 / 29.884 | -0.312 | 0 | 0 | 4.922 | 375964 |
| 20261222-020004 warm | 3.350 | 56.438 / 29.834 | +0.074 | 0 | 0 | 6.627 | 381836 |
| 20261221-232353 warm | 3.331 | 57.603 / 29.849 | +0.189 | 0 | 0 | 4.003 | 379940 |
| 20261221-232821 warm | 3.345 | 55.788 / 29.845 | -0.036 | 0 | 0 | 2.446 | 382244 |

All 239704 records completed with zero guest or app timeouts and zero
stage misses during play. Each snapshot matched its earlier counterpart
byte for byte after the CRC and executable-dependent identity, including
the learned jobs. The four catalogue misses remain. Upload, material,
state and live pipeline counts matched on each route. The 367 live
creations stayed under one refresh, though their total cost in Boss
Rush rose from 137.796 to 372.878 ms. Total silence fell from 11391
to 8918 samples. The hottest sample was 71.11 C in Boss Rush. That run
fell just below 58.8 FPS. Single runs cannot establish equal performance
or visual correctness. The installed player and launcher retained
their original SHA-256 digests.

## RG DS Plus panel experiment

Build from the repository root with a Linux C compiler, glslangValidator,
Vulkan headers and a Vulkan loader.

```sh
sh tools/linux/vulkan/build.sh
build/vk/panel-vk draw
build/vk/panel-vk
```

Set CC for cross compilation. Select one Vulkan ICD with VK_DRIVER_FILES.
Check the printed device name. Software devices are useful for pixel checks only.

The Vulkan 1.0 draw mode uses two triangle strips, nearest sampling and
RGBA8 attachments. Without arguments the Vulkan compute shader implements the same rotation, scaling and
opaque alpha with a coherent storage buffer. The inputs are synthetic RGBA8
textures in the game's rotated layout, 480 by 800 and 480 by 640. Each pass
fills two 1024 by 768 outputs. Both modes check every output pixel against
the same CPU reference after timing.

The median and p95 cover 100 pairs after 20 warm-ups, from submission through
fence completion. The Vulkan command buffer is recorded once.
Input upload, output readback, guest draws, KMS and refresh waits are excluded.
The memory layouts and pipeline stages differ. This measures the cost of each
implementation for this pass only. It cannot predict game frame rate.

## Device attempt, 2026-12-21

BananaOS 0.7.0 had no Vulkan loader or ICD. The Plus benchmarks used
a private Vulkan loader and PanVK 26.1.6 under the isolated replay tree.

## Native results on the Plus, 2026-12-21

BananaOS launched the benchmarks through the 3DS shelf, with no guest
running. The GPU reported 800 MHz before and after each run, CPU limit
1992 MHz, thermal zone 0 between 38.3 and 41.9 C and both cooling states
zero. Direct SSH runs from the menu used 200 MHz and are excluded.
PanVK warned that it was non-conformant. Each column gives the median of
four per-run statistics in milliseconds per pair. All runs passed the
1,572,864 pixel checks.

| Comparison | Path | Median | p95 |
| --- | --- | ---: | ---: |
| Textured draws | Vulkan graphics | 1.776 | 1.879 |
| Storage buffer | Vulkan compute | 4.791 | 4.823 |

These figures exclude guest and scanout work.

## Ganondorf draw replay on the Plus, 2026-12-21

The native Vulkan 1.0 graphics path replays one captured top-screen draw
sequence per process. Use archived private .bin and .spv inputs from
the same recording. The target is 480 by 800 RGBA8 with D24S8. Keep
game-derived inputs under build/. With the files in the current directory,
run boss-vk FRAME MODE. On the Plus, measure.sh indices compares all four
modes against the indexed Vulkan output, byte for byte.

## Indexed draw diagnosis on the Plus, 2026-12-21

These are median milliseconds for a single upper pass on the Plus.
The linear control uses expanded vertices with sequential indices.

| Frame | Indexed | Expanded | Linear indices | Stream |
| --- | ---: | ---: | ---: | ---: |
| 9900 | 33.968 | 16.614 | 35.200 | 19.919 |
| 9950 | 58.954 | 25.932 | 60.568 | 29.961 |
| 10000 | 54.568 | 21.770 | 56.478 | 25.633 |

## Reusing expanded geometry across frames

Place boss-vk, assets.dat, frames.dat and the corresponding SPIR-V files
in /data/okarina/replay/vk21/sequence. Run sequence.sh via the BananaOS
3DS shelf. The archived replay covers 9900–10079. The script runs both
variants twice and checks separate readbacks against Vulkan stream output.
Run `python3 tools/linux/vulkan/report.py LOG_DIRECTORY` on the host.

On the Plus the mean for frames 9960–10079 was 23.885 ms for stream
and 22.293 ms for cache. The respective p95 values were 27.315 and 25.691 ms.

## Adjacent instances on the cached sequence

Run instances.sh with the same files and the instanced SPIR-V modules.
Keep its logs separate from the sequence logs. Use the same report.py.
Across 120 measured frames, batching adjacent instances reduced 46,404
draws to 24,682 calls. Mean time dropped from 22.221 to 19.945 ms.

## DMA-BUF handoff on the Plus

The Linux player exports the final Vulkan scanout images to KMS.
See [scanout-linux.inc](scanout-linux.inc) for ownership, submission
and the completion fence, and [dmabuf.h](dmabuf.h) for export requirements.

## First use of a shader pair on the Plus, 2026-12-21

A replay with a complete material catalogue excludes discovery and compilation
costs. See [pipeline preparation](#pipeline-preparation-on-the-plus-2026-12-22)
for cold and warm runs with the player.

## GPU time by pass on the Plus, 2026-12-21

For new diagnostics, set COUNT_GPU=1 on the Plus or include gpu in a
game.sh trial name. The player waits for previous work and samples the
Panfrost vertex/tiler and fragment counters around the guest record.
Run `python3 tools/linux/vulkan/gpu-report.py APP.LOG` to group records
by active screens. These waits perturb timing. Measure frame rate and
audio in a separate run without counters.

## Compact native vertex formats on the Plus, 2026-12-21

Of 4,585,550 submitted vertices per measured pass, 4,137,766 (90.2%)
used a 36-byte layout. Other layouts kept 128-byte float records.
The cache must include the vertex format in a reuse decision.

## Vertex specialization and command reuse on the Plus, 2026-12-21

For archived upper-screen inputs, shaders.py prepares GLSL 450 source
and SPIR-V. vertex.py derives specialization guards from the same
assets.dat and frames.dat. Keep generated files with their input.
The player uses live shader keys and compares the destination slot
along with all draw bindings before reusing a recording.

## Both screens and DisplayTransfers on the Plus, 2026-12-21

The early Vulkan replay submitted the first ready pass before decoding
the second. It measured about 19.95 ms per warmed lightning record.
This excluded scanout, guest execution, sound and pipeline discovery.

## Linux player with game logic and sound on the Plus, 2026-12-21

### Player results

The following numbers come from the historical fixed encounter with
an earlier final presentation pass. Use the current Vulkan player to
repeat a trial. New results include its live resource lookup costs.

For the isolated harness put the developer okarina-linux in
/data/okarina/replay/vk21/game/TAG and its private driver in
/data/okarina/replay/vk21/sequence/live-libs. Use a matching guest, input,
code.elf and savestate under the game directory. Run game.sh TAG TRIAL...
from the shelf. Prefix each trial with vk for serial execution or ov
for overlap. The base suffix requires fps=30 in the isolated settings.
Use fps=60 for adaptive trials. timed adds pass timing. Use game-report.py
for short trials and fight-report.py for the full encounter.

## Idle records and extra pictures on the Plus, 2026-12-21

In the short comparison deferring the idle wait raised upper output
from 38.63 to 44.18 FPS. Changing the guest readiness rule as well gave
49.59 FPS. An idle record can still change the displayed address.

## Rendering directly to the shared images on the Plus (2026-12-21)

The four-trial averages in the 9960–10069 window rose from 53.68 to
57.24 upper FPS at a 4 ms queue margin when rendering directly to the
destination. The current player keeps its attachments private until composition.

## Recording while the GPU runs on the Plus

Keep two command recordings and disjoint uniform banks. A miss can
reset only a recording that is no longer in flight. A matching recording
still needs its submission ordered after earlier writes to the same image.

## Processing fewer graphics commands on the Plus

Reusing decoded state and enabling quick stores reduced CPU time in
the flash from 12.13 to 11.43 ms per active record in the cpustate trials.
The corresponding upper rate rose from 57.81 to 58.22 FPS.

## Pacing the guest, renderer and audio on the Plus

### Isolating the queue effect

With a 22-block prefill, adding pacing increased direct records from
126 to 710 of 716. Mean guest process CPU per flash step dropped from
31.38 to 27.73 ms. The guest spent 6.87 ms waiting for a free frame
per step instead of 0.22 ms.

### Matched playback comparison

Across eight trials per variant, the paced Vulkan player delivered
880 of 880 upper flips and zero mean inserted silence. Without pacing
it delivered 844 flips and 15.33 ms mean silence per complete run.

## The complete recorded Ganondorf encounter on the Plus

Use `bash tools/linux/vulkan/fight-capture.sh` to prepare a private
host capture and a matching state before record 7501. Build pica-replay
in build/ first. Run `bash tools/linux/vulkan/catalogue.sh --check-state`
to count observed Vulkan shader pairs in build/vk/fight/pairs.txt and
compare the two screen digests at every restored frame against the boot
replay. A device trial needs a matching player state, including panel data.

The original full encounter used a fixed resource set. Six runs each
consumed all 32162 DSP blocks without logged audio loss. The 24/14
first trial reached 59.90 upper FPS, with 54 in its slowest second.
The guarded variant reached 59.62 FPS, with 49 in its slowest second.

## Hot CPU runs on the Plus

The full encounter matters here. In the previous warm run (fight7),
the regular records of the last two attacks cost 12.55 and 12.51 ms
of render thread CPU. The guest withheld 29 extra poses due to CPU
share alone. Keep the 24/14 settings, both displays at 2x, live input
replay, the eleven-block rule, sound and the existing display path.
Leave BananaOS thermal management alone.

### Locating the work

In heat1, add timed before fight and run twice. PASS_TIMES instruments
the Vulkan pass boundaries and also logs command differences. These
runs are diagnostic. In the second run, 6 of 158 thermal samples
had CPU cooling active. The 90 regular records per window had the
following average CPU times in milliseconds.

| Attack start | Total | Recording | Drain, display wait and submission | Outside those stages |
| --- | ---: | ---: | ---: | ---: |
| 14509 | 10.822 | 2.593 | 0.538 | 7.691 |
| 16065 | 11.559 | 2.915 | 0.588 | 8.056 |

The last column includes PICA decoding, resource lookup and writing
mapped inputs. Draw state reuse covered only 23.74% of draws. On the
host a separate gprof run of the catalogue decoder found 4961064
notifications of memory writes in the capture. Each notification
walked the list of texture sources even for unrelated addresses.
Host profiling excludes Vulkan and does not measure ARM throughput.

### Two opt-in changes

- Add bank before fight for STATE_TABLE. Replace the single last state
  with 32 sets of four entries. Sample texture, combiner, boolean and
  alpha registers to choose a set. Compare the entire original register
  key, program key and active fog table before a hit. Evict the least
  recently used entry in that set. Refill float uniforms and check
  shader guards on every draw. Recheck texture source and material
  hints against the current contents and all draw conditions.
- Add pages before fight for TEXTURE_PAGES. Each new texture source
  sets one bit per 4 KiB page in its range, including every mip level.
  The 128 KiB map only grows. A write touching any marked page still
  checks the exact byte ranges. Always notify the vertex cache.

Both options are confined to the spike. The normal player is unchanged.

### Historical draw stream checks

The original comparison ran without reuse, with the state table, and with
the table plus page filtering. It compared draw streams and assets.

All three streams agreed across 1979146 draws. The table hit 1454005
times. Of 4961064 notifications the page filter rejected 4959747
without a single overlapping valid source. These counts come from
the host replay with all available poses. Counts on the Plus depend
on the extra pictures the guest can afford.

### Device comparison

Use the full encounter setup above. Each row runs without a pause.
Suffixes below replace fight in the 24/14 trial name. Append a run
number for each invocation. Use the same binary within each series.

| Folder | Trial order |
| --- | --- |
| heat1 | timedfight1 timedfight2 |
| heat2 | bankfight1 fight1 fight2 bankfight2 |
| heat3 | bankpagesfight1 bankfight3 bankpagesfight2 |

```sh
python3 tools/linux/vulkan/fight-report.py build/vk/results/game/{heat1,heat2,heat3}
```

The regular CPU mean uses the same 4593 odd records from 7741 to
16925, including both passes. Attack CPU uses only the 180 regular
records of the third and fourth attack windows. This avoids counting
a skipped intermediate pose as a reduction in CPU cost. The numbers
include command recording and submission and exclude time asleep,
the guest, audio and the final blit. Rates and longest intervals use
all observed KMS flips, including the opening and closing cuts.

| Run | Change | CPU ms | Attack CPU ms | Upper FPS | Slowest second | Intervals over one refresh | CPU cooling samples |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| heat2.1 | Table | 7.122 | 10.606 | 59.90 | 54 | 16 | 6/164 |
| heat2.2 | Previous | 7.271 | 11.061 | 59.59 | 53 | 64 | 26/157 |
| heat2.3 | Previous | 7.327 | 11.682 | 59.83 | 54 | 27 | 42/157 |
| heat2.4 | Table | 7.236 | 11.262 | 59.76 | 53 | 37 | 96/157 |
| heat3.1 | Table and pages | 6.896 | 11.090 | 59.88 | 54 | 18 | 111/159 |
| heat3.2 | Table | 7.253 | 11.553 | 59.86 | 54 | 21 | 127/157 |
| heat3.3 | Table and pages | 7.182 | 10.300 | 59.82 | 51 | 28 | 138/157 |

The CPU cap comes from policy0/scaling_max_freq once per second.
For each series the reporter also keeps only regular records where
the two samples bracketing publication agree in every run and all
runs have the same limit. This uses the uptime and monotonic clocks
on an awake Plus. It cannot detect a change between samples or tell
us the instantaneous clock. In heat2 the 1533 matched records cost
6.665 and 6.635 ms on the previous path against 6.583 and 6.512 ms
with the table, about 1.5% less. The matched subset excludes many
of the most demanding moments. Keep the whole-run rates alongside it.

In heat3 only 375 regular records matched the same cap across all
three runs. Adding page filtering to the table reduced CPU time on
that subset from 6.504 to 6.262 and 6.204 ms. Both runs skipped all
but 1317 texture scans. The full regular-record averages across the
two original controls and the two combined trials were 7.299 and
7.039 ms. This observed 3.6% reduction includes differences in heat,
clock limits and build. The second series used a fresh build with
the page option, the first did not have it. The on/off comparison
within each series uses one binary.

The combined runs delivered 59.88 and 59.82 upper FPS and 30.00
lower FPS. The third and fourth attacks gave 59.33 and 59.67 FPS
in the first run, then 60.00 and 60.00 in the repeat. In the repeat
the peak was 71.11 C, the lowest sampled CPU limit was 1104 MHz,
and the worst second of 51 pictures occurred in the first attack.
No upper interval exceeded two refreshes. The GPU cooling state
remained zero. The nine complete runs including diagnostics each
consumed all 32162 DSP blocks without a timeout, drop, underrun,
inserted silence or ALSA xrun. This measures delivery to ALSA,
not sound at the speakers.

Keep the table and page filter available for experiments. In each
combined run CPU share alone cost one extra pose. Both runs still
withheld seven of 120 extra poses in records 15750 through 15989,
at eight to ten unread audio blocks. Check when the guest is blocked
waiting for a frame slot in this section and how that affects the
next DSP write. Preserve the audio floor, resolution and pacing rules
for that comparison. These runs do not establish locked 60 Hz.

## Frame waits and DSP writes on the Plus

The historical trials restored the encounter at 15301. For host checks,
late-capture.sh creates a continuation from the earlier host state.
Use a player state at the same frame for device trials.

Use the game.sh procedure above. Append a suffix and a run number to
`ovreadyidlemargindirectaheadlightquickstateprimereserve24inplacevectorpaceinitbankpages`.
The suffix flowfight starts at 7501. Use flowlatefight for the short
continuation from 15301. Both end at 16935. Add split before flow for
30 ms of ALSA capacity instead of 40, half for a 240-frame period
instead of 480, or wake for a notification from the audio thread when
a read leaves fewer than 14 blocks. Replace reserve24 with reserve26
to raise the guest high-water mark by two blocks. None of these
settings lowers the eleven-block threshold for an extra pose.

The guest records monotonic time, queue depth, written and unread
blocks before and after each frame publication (B, P) and after each
DSP write (D) for records 15400–16299. It writes the trace to the log
at exit. The three windows below have 240 records and 120 logic steps
each, starting 209 records or more after the short restore. A crossing
starts with two outstanding records and at least 14 unread blocks and
ends with fewer than 14. It signals a possible missed opportunity to
publish earlier. It need not cost an extra pose.

| Full control drain2 | Mean slot wait per step | Crossings | Mean time from publication to next DSP write | Longest DSP gap | Extra poses withheld at low reserve |
| --- | ---: | ---: | ---: | ---: | ---: |
| 15510–15749 | 13.24 ms | 0 | 7.26 ms | 19.59 ms | 0 |
| 15750–15989 | 12.56 ms | 31 | 7.70 ms | 31.79 ms | 7 |
| 15990–16229 | 7.70 ms | 0 | 9.93 ms | 21.82 ms | 0 |

The average wait fell in the middle window. Individual waits could
still consume the reserve. At record 15814 all three slots were busy.
Publication took 20.30 ms and the reserve fell from 14 to 10. Another
9.64 ms elapsed before the next write. Step 15815 lost an extra pose.

In drain3 the short runs used control, wake, wake, control with
24 blocks and 40 ms. Waking the producer reduced the longest DSP gap
in the middle window from 33.06 and 33.56 ms to 24.44 and 24.23 ms.
The next attack (16065–16244) fell from 60.00 and 59.66 to 57.00
and 57.67 FPS. Leave the notification off.

Drain4 used 24/30, 26/30 twice and 24/40 (blocks/ms). Drain5 used
26/40, 24/40 half, 24/30 half, 24/30 and 26/40. Both normal-period
24/30 repeats delivered 59.67 upper FPS over the short replay, with
five omitted poses at low reserve in the middle window and 60.00 FPS
in the next attack. Both 26/30 runs delivered 59.52 and 59.33 FPS
respectively. The smaller period at 24/30 matched the normal period.
All 13 short runs consumed 5571 DSP blocks each without a logged
underrun, xrun or inserted silence.

### Confirmation in the full encounter

Drain6 ran splitflowfight1, flowfight1 and splitflowfight2 back to
back with one build. The earlier drain2 control used the same settings
as the middle run. All four trials used 24 blocks and 480-frame writes.
CPU covers 4593 regular records as in the hot CPU runs. Middle FPS
covers records 15750–15989 only. Full FPS and the slowest second use
all observed upper KMS flips.

| Run | ALSA | Render CPU | Full FPS | Slowest second | Double intervals | Middle FPS | Peak |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| drain2 | 40 ms | 6.609 ms | 59.90 | 54 | 16 | 58.25 | 62.78 C |
| drain6 first | 30 ms | 6.608 ms | 59.87 | 54 | 20 | 58.00 | 65.62 C |
| drain6 control | 40 ms | 6.625 ms | 59.91 | 54 | 14 | 58.25 | 67.50 C |
| drain6 repeat | 30 ms | 6.613 ms | 59.86 | 51 | 21 | 57.25 | 67.50 C |

Keep 40 ms. The apparent short-run advantage did not carry over.
Both 40 ms runs reached 60.00 FPS in all four attack windows, with
seven extra poses withheld at low reserve in the middle window. At
30 ms they lost eight and eleven there, and both last attacks gave
59.33 FPS. The lower display averaged 30.00 FPS in the warm window.
No upper interval spanned three refreshes. Render CPU alone cost zero
extra poses. The sampled CPU limit stayed at 1992 MHz, with no CPU
or GPU cooling observed. These runs cannot predict throttled results.

All four complete runs consumed 32162 DSP blocks each without a
drop, timeout, underrun, inserted silence, xrun or pending tail.
This covers transport through ALSA. Speaker output and perceived
latency remain untested. The prototype used the fixed encounter catalogue.

### Waking only before the next game step

In drain3 the two publications preceding a step encountered a full
queue at least once on 7 and 6 steps out of 120 in the middle window
with normal pacing, and on 32 and 34 with wake. To test a narrower
signal, use stepwake before flowlatefight. In this recording each step
starts on an odd record. The audio thread only signals the frame wait
when the next publication is even. This is a hint. The guest still
checks both the audio reserve and the number of free frame slots.

Drain7 ran control, stepwake twice, control with one rebuilt app and
24/40. The first control already missed five poses in the lead-in,
so compare both controls. In the middle window stepwake reduced
omissions at low reserve from twelve to six in both trials. The
full-queue counts were 12, 15, 18 and 6 in run order. The following
attack delivered 58.66, 58.00, 56.67 and 59.66 FPS. All four audio
traces were clean. Leave both wake options off. Investigate the work
after publication and before the next write, especially the second
publication of a step.

Validate the downloaded logs in run order with the following command.

```sh
python3 tools/linux/vulkan/fight-report.py build/vk/results/game/{drain2,drain3,drain4,drain5,drain6,drain7}
```

## Guest work before the next DSP write on the Plus

Use the paired states from the preceding section, 24 blocks, 40 ms
ALSA capacity, a 480-frame period and the original 14-block pacing
rule. Leave both wake options off. Add span immediately before flow
in a latefight trial. For records 15400–16299 the guest samples wall
time and process CPU after publication (P), at the interpolation
decision if it occurs first (S), when mixing starts (M) and after
the first audio write (D). The process clock includes all guest
threads. The extra sampling is disabled in the full trials. The
existing FLOW trace stays enabled in all trials.

The following means are from the two span1 reference restores.
Each row covers 120 even publications, followed by odd game records.
The decision time ends at S and includes some or all of the heap
comparison. The comparison column measures record_changes including
copy and re-guard. Do not add these overlapping columns.

| Next record window | P to D | Guest CPU | P to S | Compare | Mix and write |
| --- | ---: | ---: | ---: | ---: | ---: |
| 15510–15749 | 8.27 / 8.15 ms | 7.84 / 7.80 ms | 4.91 / 4.88 ms | 1.79 / 1.81 ms | 0.59 / 0.59 ms |
| 15750–15989 | 9.11 / 9.21 ms | 8.74 / 8.80 ms | 5.53 / 5.58 ms | 2.00 / 2.05 ms | 0.55 / 0.56 ms |
| 15990–16229 | 11.12 / 11.22 ms | 10.64 / 10.66 ms | 6.30 / 6.31 ms | 2.10 / 2.15 ms | 0.55 / 0.59 ms |

At 15947 the DSP ran before the decision in both trials. The two
middle P-to-S means therefore cover 119 samples. For the decision
itself use all 120 STEP timestamps, including this case. Group by
the actual decision flag. ALSA can read again between the flag check
and the following sample of unread blocks.

In the middle window, the eight and six low-reserve steps spent
16.04 and 15.99 ms in the preceding publication, then 6.00 and
6.27 ms before the decision. For the other steps these figures
were 7.73 and 7.80 ms, then 5.53 and 5.57 ms. The low group also
started publication with fewer blocks (14.50 and 14.17 against
16.49 and 16.40). Most of the difference precedes the CPU work
measured here. A slow mix does not explain these omissions.

### Short comparisons

Insert the following options between span and flow in the short
runs. Use the same binary within each series. The guest still checks
every candidate page for a guard and guest write permission. Every
page made writable must be compared before the next GPU read.

- quad compares four 32-byte blocks at once with NEON. Each byte of
  the resulting mask describes one block. Runs still cross mask and
  page boundaries and keep their original 32-byte granularity.
- narrow unguards up to three adjacent pages on a write fault
  instead of eight.
- history extends up to 32 adjacent pages while recent MEMORY records
  cover them. The hint expires after four records.
- lists keeps the eight-page lookahead and can extend it up to 96
  adjacent pages covered by recent command lists. The late host
  capture had a 383232-byte list at 15811. The limit is a test
  parameter, not a bound on legal list sizes.

Compare time and faults below use only the 120 odd-record spans in
the middle window. CPU is the mean process time between consecutive
STEP samples after warm-up over the entire short replay. Match only
steps with an extra pose in every run of a series. That leaves 663,
662 and 663 steps for span2, span3 and span4. The table pairs two runs
of each setting in chronological order within each row.

| Series | Option | Compare ms | Write faults | Matched guest CPU ms/step | Full short FPS |
| --- | --- | ---: | ---: | ---: | ---: |
| span2 | control | 1.96 / 2.01 | 34.8 / 34.8 | 16.872 / 16.926 | 59.30 / 59.52 |
| span2 | quad | 2.01 / 2.01 | 34.8 / 34.8 | 16.856 / 16.867 | 59.59 / 59.59 |
| span2 | narrow | 1.70 / 1.79 | 54.3 / 53.7 | 17.330 / 17.316 | 59.56 / 59.67 |
| span3 | control | 2.10 / 1.99 | 34.8 / 34.9 | 17.040 / 17.081 | 59.52 / 59.26 |
| span3 | history | 1.74 / 1.64 | 43.6 / 43.8 | 17.770 / 17.417 | 59.41 / 59.56 |
| span4 | control | 2.05 / 2.01 | 34.9 / 34.9 | 17.055 / 17.116 | 59.22 / 59.34 |
| span4 | lists | 2.34 / 2.21 | 25.0 / 25.0 | 17.101 / 17.174 | 59.67 / 59.37 |

Span2 ran control, quad, narrow, narrow, quad, control. The later
series ran control, option twice, control. Reject narrow and history
for increased overall CPU. Lists reduced faults at the expense of
more comparisons. The small CPU difference for quad and the variation
in FPS warrant checking both over the full encounter. All 16 short
runs processed 5571 DSP blocks each without logged sound loss.

### Checking the recorded bytes

Rebuild step-guest with BOSS_GAME as in the full encounter section.
Use the same image, recorded input and paired savestates. Run these
checks locally from the repository root. Allow space under build/vk
for two simultaneous captures (about 15 GiB in the long check).

```sh
python3 tools/linux/vulkan/check-capture.py --late
python3 tools/linux/vulkan/check-capture.py
python3 tools/linux/vulkan/fight-report.py build/vk/results/game/{span1,span2,span3,span4,span5,span6}
```

QEMU ran the ARM guest with interpolation and no live frame or audio
consumer. This keeps the choices of extra poses independent of timing.
All four options produced byte-identical frame indices, captures and
WAV output over 1635 records. The same check passed for quad and
lists over all 9435 records and 32162 audio blocks. This checks the
producer. It does not compare the two panels or listen to the output.

### Full encounter with the same build

Use the same prefix as in the frame wait trials, with flowfight1,
quadflowfight1, listsflowfight1 and flowfight2 in that order. All
four use one guest and player binary with SPAN_TRACE off. The
additional 13401–14508 window was chosen after seeing omissions
before the third attack in the first control. It is exploratory.

| span5 | Guest CPU ms/step | Upper FPS | Slowest second | Double intervals | Extra copies | Missing poses before attack three | Attack three FPS |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Control | 17.511 | 59.61 | 54 | 61 | 201 | 39 | 58.67 |
| Quad | 17.258 | 59.69 | 52 | 48 | 178 | 17 | 56.31 |
| Lists | 17.251 | 59.89 | 54 | 17 | 23 | 3 | 60.00 |
| Control | 17.346 | 59.67 | 54 | 52 | 136 | 35 | 58.33 |

The CPU column uses 4508 matched steps across these four trials.
A record starts in local memory if all three slots are occupied at
frame_begin. It then needs a copy at publication. The two controls
had a mean reserve of 12.10 and 12.11 blocks before attack three,
against 14.78 with lists. Fewer copies and a larger reserve occurred
together. The measurements do not establish which changed first.

Lists reached 60.00 FPS in all four attack windows. Between attacks,
the low-reserve group at 15750 still lost seven poses. Publication
took 14.54 ms for this group against 7.36 ms for steps with enough
reserve. The following time to the decision was 6.49 against 5.66 ms.
Neither change eliminates the long intervals. The earlier drain2
and drain6 controls on other builds already reached 59.90 and 59.91.

Span6 repeated listsflowfight2 with the same build. It reached
59.88 upper FPS with 18 double intervals and 52 new pictures in the
slowest second. The four attack windows each gave 60.00 FPS. There
were 20 local copies, three missing poses before the third attack
and nine at low reserve in the 15750 window. Across the 4504 steps
with both poses common to all five runs, guest CPU in launch order
was 17.507, 17.254, 17.246, 17.342 and 17.278 ms per step. The mean
for lists was about 0.9% below the two controls in this build.

All five runs averaged 30.00 lower FPS in the warm window. No upper
interval spanned three refreshes. Each trial consumed 32162 DSP
blocks without logged timeouts, drops, underruns, xruns, pending
blocks or inserted silence. Peak temperature was 66.88 C. No thermal
sample showed active cooling or a CPU limit below 1992 MHz. Sound
at the speakers and performance under sustained throttling remain
unverified. Keep lists opt-in. Repeat from before 13401 with a trace
of slot release, local copies and audio reserve around the first dip.
