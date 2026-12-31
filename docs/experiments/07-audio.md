# Audio experiments and measurements

[Experiment index](index.md) · [Sound architecture](../architecture/07-audio.md)

These notes preserve observations, equipment settings and comparison procedures.
Each setting belongs to the build in that experiment. For the playback defaults,
see [pacing the game and the displays](../architecture/07-audio.md#pacing-the-game-and-the-displays).

| Question | Record |
| --- | --- |
| Did the DSP decode and finish the right voice? | [Voice protocol](#voice-protocol) and [trace output](#tracing-the-voices) |
| Could the guest keep up with the output device? | [Silence counters](#measuring-silence) and [clock choices](#clock-choices) |
| Did extra draws affect audio? | [RG DS at 60 FPS](#lightning-on-the-rg-ds) and [Plus at 30 FPS](#earlier-buffer-and-rendering-trials-on-the-plus) |
| Did batching change the samples? | [ALSA reads](#reading-a-period-at-a-time-on-the-plus) |
| What delayed audio after a pause? | [Power transitions](#the-sound-gap-after-a-wake), [menu pauses](#short-menu-pauses-on-the-plus) and [savestates](#resuming-after-save-state) |

## Voice protocol

A capture of both DSP areas during 3,000 title frames established the following details.

- The 32-bit address fields have their two 16-bit halves swapped. The dirty-flag word does not.
- Buffer addresses are physical FCRAM addresses. The game's virtual address is the physical
  address minus `0x20000000` plus `0x14000000`. Check the physical start
  and the full 64-bit end against FCRAM before translating. Otherwise
  an out-of-range address could translate to unrelated mapped memory
  (`s_dsp_mix_fcram` tests the thread-local area).
- In the title sequence every voice was mono DSP ADPCM. Up to 20 voices played at once.
- The rate is a multiplier of the native rate, between 0.37 and 1.23 in that run.
- While nothing wrote the voice status, the game sent the same voice starts again every second
  frame. The game reads the status back. Without it, every sound would restart.

We mapped the dirty flags to the game's setters, one setter address per bit.
The [input decoder](../../runtime/hle/ipc_dsp.cpp) contains the table.

The game checks for a change in the buffer identifier at `0x004A05D4` and
`0x004A3BB4` in USA Rev 1. Without a final change flag, finished sounds
could retain their slots. See the [voice buffer investigation](../open-points-history.md#20-voice-buffers).

The PCM comparison used a rate of `0.75 + 2^-17`. The fixed-point advance
has a remainder of 80 after division by 160. Comparing samples revealed
differences that the integer position in the status could hide.

Under water the game enabled the simple low-pass filter with a gain of
1.0 at 0 Hz. The filter coefficients confirmed the sign of the feedback term.
An impulse in one word of the auxiliary mix returned from the game's effect
in adjacent words at least 13 blocks later. This helped identify the
channel layout. The [aux bus description](../architecture/07-audio.md#the-aux-buses)
distinguishes the time to exchange the samples from the effect's own delay.

### --audio-out for tests

On the host, `--audio-out <file.wav>` writes every audio frame of the mixer into a WAV file:
32728 Hz, stereo, 16 bits, 640 bytes per frame. It changes nothing else in the run. The header's
sizes are written again after each frame, so the file is complete whatever ends the process.

For this comparison the host used fixed inputs and options. With 60 frames from
boot the file held 204 audio blocks, just under a second of sound. The mixer's tests use synthetic tones that we
encoded ourselves.

## Tracing the voices

`OKARINA_DSP_TRACE` in the guest's environment (any value) prints which sounds the game starts.
The extra log writes can affect a timing comparison.

- `dsptrace <frame> in <input> dirty <flags> active <before>-><after> had <buffer> reset <0|1>
  emb <address> n <samples> fmt <format> q <bitmap>`: an input whose configuration starts,
  stops, queues or switches it, at the audio frame counted from the DSP's start. `emb` is the
  physical address of a new embedded buffer, 0 if there is none. Use the address to follow a buffer until the game reuses that memory.
- `dspgain <frame> in <input> addr <address> gain <l a> <r a> <l b> <r b> aux <bus 0> <bus 1>`:
  after an input's gains or embedded buffer changed, the mix-0 gains as the mixer will use
  them and the first gain of each aux bus. A sound that starts but is not heard shows here.
- `dspbusy <frame> active <n> playing <n> looping <n> <input>:<address>[L] ...`: once every
  205 audio frames (about a second), the inputs playing and their buffers, `L` for a looping one.

A sound can be tied to a button by its starts in the frames after the button's presses. That is
how the [voice buffer fix](../open-points-history.md#20-voice-buffers) was measured.

## Measuring silence

An **underrun** is one AAudio callback or ALSA period short of sound.
**Silence** counts the missing stereo output frames that the app fills
with zeros. Divide by the output rate to get seconds. A DSP block of
zeros from the game counts as delivered sound. The device's own
**xruns** have a separate counter. A run can have audible gaps with
zero xruns, as in the [RG DS lightning replay](#lightning-on-the-rg-ds).

Counting starts after the first ring read and requires a running guest
and an app request to run. The pause fade and the time with the stream
paused do not count. To measure a save or a wake, also time the first
nonzero write from the start of the pause and from resume.

The [30 FPS gate](09-performance.md#what-is-counted) divides silent
output frames outside transition seconds by **all** output frames in
the measurement. It allows at most 0.15% and requires every underrun to
fall in a transition second. For a dropout investigation report the whole
loss as well. Use `WINDOW` to locate it and `MEASURE audio` for the total.
The original limit was 0.1%. The maintainer raised it after the thread
placement changed.

An early estimate put the cost of the mixer at well under
5 % of one core. A profile of 2026-12-01 put the DSP handler at 2.1 ms of the guest process's CPU time per
VBlank. That was about 12 % of the guest process's samples in that scene (measurement log).
The [Plus mixer measurements](09-performance.md#cpu-time-in-the-audio-mixer) cover
the cost of auxiliary sends and decoding.

## Clock choices

The first form of the port raised one audio frame per VBlank pair: 60 a second instead of 204.55.
The game's sound then played at the wrong speed. A spike found the rate on a saved page that
nobody had connected to the code. We moved the audio frame onto its own grid of the virtual
clock.

We looked at other clocks first:

| Option | Why not |
| --- | --- |
| the AAudio callback raises the audio frame | a real-time thread enters the guest process's scheduler; runs are no longer deterministic |
| the display paces VBlank | the display (about 60 Hz) and the audio crystal drift apart; the ring overruns or underruns within minutes without drift control |
| a timer on the host | a third clock, with both problems above |

## Playback on Android

The RG DS mixer in this test ran at 48000 Hz with 960-frame bursts (20 ms). It had no fast mixer, so AAudio
took its normal path. The test did not measure the total output latency.

### Lightning on the RG DS

At 60 FPS the guest can draw an extra picture between game steps. During
Ganondorf's lightning the extra work can delay the next DSP writes until
AAudio runs out of samples. With Vulkan on the RG DS, selecting 60 FPS now
raises the audio target from 8 to 16 blocks. This gives the ring up to
39.1 ms more queued sound and enables the [reserve check](09-performance.md#sound-during-the-lightning-at-60-pictures-on-the-plus).
At ten blocks or fewer the guest skips the extra picture. The game's own
steps and the sample rate stay the same.

Selecting 30 FPS restores the eight-block target after the menu refill.
An explicit `--ei audiohw` fixes the target across menu changes.

On 2026-12-25 the RG DS replayed `20261221-014917-dev60-played` from boot
once per target with fresh copies of the same save, Vulkan 2× and
`--ei lever 1048 --ei profile 1 --ei warmup 145 --ei measure 105`.
The first run used `--ei audiohw 8`, the second the new default.
Both windows covered all four attacks and recovery. The second launch
restored the Vulkan driver cache. Preparation finished before warm-up.

| 105 s window | 8 blocks | 16 blocks |
| --- | ---: | ---: |
| Guest frames | 8704–14833 | 8710–15010 |
| Callbacks short of sound | 838 | 0 |
| Silent output frames at 48 kHz | 137830 (2871 ms) | 0 |
| AAudio xruns | 0 | 0 |
| New upper pictures per second | 58.3 | 57.4 |

The one-second log windows overlapping the four attacks starting at guest
frames 9775, 11375, 12445 and 14035 accounted for 723, 766, 666 and 717 ms
of silence with eight blocks. With 16 blocks the guest reported 126 steps
limited by audio alone over the full run. One short callback (790 missing
output frames) remained in the first ten seconds of warm-up.

## Linux (BananaOS)

The [BananaOS launcher](../architecture/07-audio.md#linux-bananaos) requested
22 source blocks and a 40 ms ALSA buffer. Those capacities alone do not measure
the delay between a picture and the sound at the speaker.
In [paired Plus replays](../../tools/linux/vulkan/README.md#adaptive-poses-and-audio-reserve)
raising the target to 24 or 26 did not improve the upper frame rate.
Keeping 22 and raising the minimum for an extra picture from 11 to 16
increased the fifth percentile of the reserve from 8 to 14 blocks.
The [15-block exception](09-performance.md#an-isolated-dip-in-the-audio-reserve)
covers a brief dip after two ready steps.

The launcher sets `PRIME_AUDIO=1`. Before the first ALSA write the thread
waits for the reserve for up to 750 ms from the first block. The
[slow first upload test](12-vulkan.md#the-first-upload-and-the-sound-reserve)
needed 523–531 ms with an injected stall. The limit has no effect on
the target or on the sink once playback starts.

At the end of a bounded `--frames` run (exit code 4) the Linux player finishes the partially
resampled block and reads the remaining ring entries if playback is
healthy and has not faded out. The `AUDIO tail` line shows how many
additional blocks it read and whether sound remains pending. Include
the tail when comparing produced and consumed block counts.

### Earlier buffer and rendering trials on the Plus

The following December 14–18, 2026 trials used the earlier renderer at 30 FPS.
Before the flip thread, the player used 24 source blocks and an 80 ms
ALSA buffer (24 / 80 ms). The smaller setting was 16 / 40 ms.

Replays on the device on 2026-12-14 (`tools/linux/play.sh replay`, silence counted after the
first 10 seconds):

| Scene | 24 / 80 ms | 16 / 40 ms | 12 / 40 ms | 8 / 40 ms |
| --- | --- | --- | --- | --- |
| boss fight, 220 s | 27 ms | 78, 82 ms | 192, 220 ms | 273 ms |
| Hyrule field, 230 s | 0 ms | 0 ms | 18 ms | |
| village, 330 s | | 0 ms | | |

Most of the boss fight's silence falls in its scene change at about 150 seconds. With 16 / 40 ms
the boss fight had 0.04 % silence after warm-up. With 12 / 40 ms it reached 0.1 %.

The maintainer played the last fight against Ganondorf with 16 / 40 ms on 2026-12-14. The sound
matched the picture, but crackled where many effects were on screen: the lightning ball, the
spin attack, Ganondorf hit by his own lightning. That run's replay counted 1418 ms of silence
(0.49 %), and 1070 ms (0.37 %) with 24 / 80 ms. In both, the worst ten seconds held 475 ms. There
the game ran at down to 95 % of real time, a stall longer than either setting covers. The smaller
setting adds about 350 ms in shorter gaps around it.

In those seconds a replay with `--profile 1` showed that the render
thread never waited for a frame and spent about 430 ms a second in the swap. The guest
process waited for a free frame slot, not for the sound. It made 52-54 guest frames a second
instead of 60, so it made too little sound. The same replay with 16 / 40 ms and one change:

| Run | Silence after 10 s |
| --- | --- |
| as played: 2x, `--smooth 1` | 1418 ms (0.49 %) |
| 2x, `--smooth 0` | 536 ms (0.19 %) |
| 1x (`--native 0`), `--smooth 1` | 0 ms |

Reducing the rendering work helped the guest keep up with the speaker.
The wait in the swap alone could not tell us whether the GPU was busy.
The [later profile](09-performance.md#the-lightning-on-the-rg-ds-plus)
identified the render thread's CPU cost in the seconds with the most draws.

### The fight against Ganondorf without the crackle

Three changes of 2026-12-14 took the cost out at 2x. Each row is the same replay
(`build/plus-runs/20261214-190634-audio-16-40`, 16 / 40 ms, 2x, `--smooth 0`, `--profile 1`),
with nothing else measuring on the device and a start at 56 °C or cooler. "Slow seconds" are
the seconds of the heavy stretch, 225 to 300, in which the guest made fewer than 59 VBlanks.

| Build | Silence after 10 s | Silence, seconds 225-300 | Slow seconds of 75 | Wait for flips, ms a second |
| --- | --- | --- | --- | --- |
| `main` (cd69b92), 2 runs | 580, 781 ms | 445, 598 ms | 15, 16 | 311, 314 |
| the flip thread and the transfer's pass, 3 runs | 547, 133, 175 ms | 196, 112, 133 ms | 6, 3, 4 | 54, 115, 66 |
| and the present's sampler, 4 runs | 0, 0, 0, 0 ms | 0, 0, 0, 0 ms | 1, 2, 0, 1 | 105, 73, 120, 71 |

The first run of the second row has 309 of its 547 ms in one second outside the stretch (second
60): the guest made 40 VBlanks there while the render thread waited for frames, so that pause
was not the picture's.

1. **A separate thread handled flips** ([KMS](../../app/linux/kms.cpp)).
   The render thread used to wait at each present for the event of the panel's previous flip.
   A picture whose GPU work missed its refresh came one refresh later, and the render thread,
   which needed 22–34 ms of CPU time per picture, lost that time. The new thread allowed one
   flip in flight, held the next one and read the events.
2. **The DisplayTransfer copy used one read per pixel.**
   Without the 2×1 downscale the pass copied one texel. Clearing the destination first
   let the GPU overwrite the texture without loading the old picture.
3. **The sharp present used one read per panel pixel** ([blit](../../app/jni/blit.h)). The fragment
   had computed its texel with integer arithmetic. The new version used a nearest
   sampler at a coordinate from the vertex shader. Both panels' captures of frame 16300, in the
   lightning, were equal byte for byte before and after. This pass covered both panels,
   1.57 million pixels a picture.

With all three the lightning's seconds (271-275) held at least 57.9 guest VBlanks a second in
the four runs, against as few as 54.8 before the third. The render thread still spent 248–361 ms
per second waiting for presentation in seconds 272–274, and 348–430 ms in second 113.
The [profile of 2026-12-18](09-performance.md#the-lightning-on-the-rg-ds-plus)
showed that GPU jobs took under half of such a second. The render thread's own work
was the limit in the seconds with the most draws. The guest made 57.3–58.8 VBlanks
in those seconds and the ring did not run empty.

We removed "Smoothing" from the menu. The same replay with all three changes and
`--smooth 1` counted 792 ms of silence, 668 ms of it in seconds 225-300 (one run, throttled to a
mean of 1690 MHz in that stretch). The test build still accepted `okarina-linux --smooth 1`.

The other recordings with all three changes, one run each (`--profile 1`, the default
`--smooth 0`): the boss fight counted 0 ms of silence after the first 10 seconds (78 and 82 ms
in the table above), Hyrule field 0 ms and the village 0 ms, with 52 of 1965, 7 of 6578 and
13 of 9556 top pictures late.

The maintainer played the fight with the three changes on 2026-12-15 (312 seconds, 44 °C at
the start and 65 °C at the end, never throttled): no crackle, and the game ran smoothly. The
run's log counts 25 ms of silence after the first 10 seconds, in four underruns between seconds
110 and 120, and none in the 190 seconds after. A replay of that run (`--profile 1`, one run)
counted 24 ms, in seconds 187 and 188 of the lightning, where the guest made 57.2 VBlanks and
the render thread waited 351 ms waiting for presentation. So the heaviest second can still cost
about 25 ms of sound; nobody heard it.

What we tried on the device and dropped, each with the same replay: Bifrost without IDVS
(`BIFROST_MESA_DEBUG=noidvs`) changed nothing; clearing the scene's buffers after each transfer,
so that the next frame loads nothing, left the lightning's seconds as they were; a CPU clock
held at 1800 MHz reached the thermal trip all the same.

**When the device throttles.** BananaOS lowered the CPU's clock once the SoC reached
[70 °C](09-performance.md#heat-power-and-battery). The fight ran at 66–70 °C, so
some runs throttle and some do not. The second run of the last row throttled for most of the
stretch (mean clock 1635 MHz) and still counted no silence. A run started hot, at a mean of 1509 MHz
and down to 1104 MHz, counted 234 ms in seconds 237-239: 11500-12800 draws a second there take
all of the render thread's core at that clock. That is the CPU's cost per draw, not the GPU's.

## Audio ring reads

The comparison checked whether each fill produced the same samples and
freed the same number of blocks with both readers.
Set `AUDIO_SINGLE_BLOCK=1` before opening the stream to compare the
same reader with a limit of one block per read.

On the Plus, `RESERVE_WAKE` also asks the reader to wake `app_signal`
once after a successful read leaves fewer than 14 blocks. With
`STEP_WAKE` that hint is sent only at an even frame sequence number.
It lets a guest waiting to publish a picture recheck the reserve.
Raising the high-water mark and requesting a stop still wake the
audio writer independently of reads.

### Reading a period at a time on the Plus

On 2026-12-28 one instrumented build of `ecd3258` selected the original
ALSA loop (A) or the shared reader (B) at startup. After one warm-up run
we replayed `short27/host232/old2` from frame 11601 through 13600 in order
A1 B1 B2 A2 A3 B3. Each run used the same warm Vulkan snapshot, 2×,
lever 1080, a 22-block target and a 40 ms ALSA buffer. Each period was
480 stereo frames at 48 kHz. Logs are in
`build/plus-runs/i25-ring-20261228-150844/series`.

We timed the fill before the blocking write, with the thread CPU clock
and the monotonic clock. For each run we skipped 200 periods and measured
the next 3000 (30 s, guest sequences 11726–13526). Ranges cover three runs.

| Per run | Single block | Batched |
| --- | ---: | ---: |
| Successful reads and audio wakes, including start and tail | 6815 | 3332 |
| Audio wakes/s in the window | 204.53 | 100.00 |
| Mean CPU per fill, µs | 34.79–35.11 | 34.08–34.74 |
| p95 elapsed per fill, µs | 44.92–49.58 | 46.38–49.58 |
| Minimum unread blocks after a fill in the window | 13 | 13 |
| Longest top / bottom flip gaps in the window, ms | 33.34–33.40 / 33.42–50.01 | 33.38–33.46 / 33.41 |

Across 9000 fills per mode, mean CPU fell from 34.90 to 34.48 µs and
p95 elapsed moved from 47.54 to 47.83 µs. Every period including the tail
had the same stereo PCM hash and cumulative block count in all six runs.
Both modes reached a minimum of 11 blocks during startup and had zero
silent frames, xruns, drops and guest timeouts. The app timed out twice
in B1 and once in B2 waiting for the first picture, before the first
audio read. All later picture waits were below 1 ms. Over each whole run
the top had 9–10 gaps over 25 ms in both modes. The bottom had 1–2 gaps
over 41.67 ms in A and 0–1 in B. Keep batching for the 51% fewer wakes.
It adds no period of buffering.

## The sound gap after a wake

After a power off and on, the RG DS lost about 0.4-0.6 s of sound. A spike measured why:

- The presents of the pictures were not the cause. They cost the same before and after.
- The replay of frame records was slow for 0.5 to more than 1.5 s. Each stage cost 1.2-1.3
  times its normal time, and the threads waited in the run queue. The same slowdown came in the
  0.3 s before the power key went down. The CPU frequency did not change.
- So the cause is the system around a power transition, not our restart.

The [resume sequence](../architecture/07-audio.md#the-sound-gap-after-a-wake)
raises the high-water mark to 32 blocks and wakes a guest that might be
waiting at the previous mark. The output stream stays paused during refill.

The RG DS power transition measurements gave the following results.

| | Silence in the 10 s around the wake (4 runs) | Underruns |
| --- | --- | --- |
| before | 0.40-0.59 s, mean 0.477 s | 52-90 |
| after | 0.05-0.11 s, mean 0.087 s | 5-18 |

Sound started 243–314 ms after the wake in those runs. The system's
slow phase lasted longer than the reserve.

### Short menu pauses on the Plus

On 2026-12-20 two instrumented runs of the same Kokiri recording on the Plus opened the
menu at frames 150, 156, 300 and 450 for 76–88 ms. Both ran through frame 540. The probe
timed the first completed ALSA write containing a nonzero sample after resume. This excludes
the time from submission to sound at the speaker.

| Build | Guest audio timeouts | Dropped frames | Time to first nonzero write, in pause order |
| --- | ---: | ---: | --- |
| c80a668 | 4 | 0 | 917.8, 930.1, 937.4, 929.8 ms |
| With the wake | 0 | 0 | 7.9, 10.6, 0.7, 0.7 ms |

The first two resumes raised the mark from 16 to 32 in both runs. With the wake, the last
two found 32 frames already queued at a mark of 32.

### Resuming after Save state

The [save hold](../architecture/07-audio.md#resuming-after-save-state) delays the restart of audio during a savestate copy.

In the host test `menu-save-audio-guest` the guest waits another 180 ms
after a successful renderer copy. Starting on the renderer answer
produced 12 underruns and 2,769 silent frames in one run. Waiting for
the next guest frame kept playback clean beyond the initial reserve.
At exactly 32 blocks, treating a full ring as a blocked writer produced
8 underruns and 1,852 silent frames in `menu-save-audio-packed`.
Checking for a waiting writer instead kept this case clean too.
The 500 ms escape still allows underruns if the guest stalls longer.

The host test `menu-save-audio-quick` covers the same delayed guest
copy with Quick selected. The [earlier Quick trials](09-performance.md#a-savestate-on-the-rg-ds-plus)
on the Plus predate this change. The measurements below used a numbered
slot. The [Quick shortcut comparison on the Plus](09-performance.md#quick-save-at-frame-9779)
also reproduced the early restart. With the hold, both stress trials
kept playback continuous after the pause.

On 2026-12-28 the Plus replayed the same input from frame 9641 through
10740 with Vulkan, lever 1080, a 22-block target and a 40 ms ALSA buffer.
Opening the menu at 9776 first left only 19 blocks at close. Both builds
waited for the copy and stayed clean in all four measured runs.
To reproduce the immediate restart, both instrumented builds paused ALSA
at 9774, with two frames already published, and consumed those frames
before opening the menu at 9776. This added 79–80 ms to the pause.
The probe selected Save state with the normal menu keys. All four saves
had 22 blocks ready at selection and close and saved frame 9779.
The shipping code has no early pause.

After warming both players we ran `ecd3258` (A) and the hold (B) in the
order below. Times in ms include the early pause, the menu and the
preview unless marked from close. Sound is the first completed ALSA
write containing a nonzero sample, excluding speaker latency. Pictures
are the first upper-panel flip after menu close and the first flip of a
frame published after the copy. The guest copy time includes waiting
for the renderer. Logs are in `build/plus-runs/i24/c/logs`.

| Run | Guest / renderer copy | Sound from pause / from close | First / post-copy picture | Underruns / silent frames | Saved from close |
| --- | ---: | ---: | ---: | ---: | ---: |
| A1 | 183 / 150.8 | 306.9 / 0.9 | 340.9 / 540.9 | 12 / 5,395 | 9,194 |
| B1 | 185 / 153.4 | 505.5 / 199.9 | 340.9 / 540.9 | 0 / 0 | 8,794 |
| B2 | 191 / 159.7 | 511.2 / 205.3 | 340.9 / 540.9 | 0 / 0 | 7,978 |
| A2 | 189 / 156.1 | 306.5 / 1.0 | 340.9 / 541.0 | 13 / 5,875 | 8,911 |

Both B runs restarted with 29 blocks. The first nonzero writes came
8.5–8.9 ms after the renderer copy. The extra initial silence kept
playback continuous without delaying either measured flip by a refresh.
There were no xruns, dropped blocks or timeouts in either queue.
Both B slots loaded at 9779 and ran through 10082, each playing all
1,033 blocks without an underrun. All four guest files and previews
matched byte for byte. Only A2's renderer file differed, in the four
bytes of tail padding of `pica::Gpu` (AArch64 data size 35,388,
object size 35,392).

## Sources

- [DSP voice tracing](../../runtime/hle/ipc_dsp.cpp) and [service requests](../hle-services.md)
- [Guest options and logs](../guest-process.md) and [shared counters](../../runtime/shared/boundary.h)
- [AAudio stream](../../app/jni/audio.cpp) and [resampler](../../app/jni/resample.h)
- [Shared ring reader](../../app/jni/audio_ring.h) and [Linux ALSA output](../../app/linux/audio_alsa.cpp)
- [Pause and save handling](../../app/jni/app.cpp) and [host playback tests](../../tests/app/t_app.cpp)
- [Silence and underrun accounting](../../tools/perf-attribute.py)
- [DSP memory](https://www.3dbrew.org/wiki/DSP_Memory_Region), [DSP services](https://www.3dbrew.org/wiki/DSP_Services), [hardware](https://www.3dbrew.org/wiki/Hardware) and Retro Modding Wiki “DSP (File Format)”
