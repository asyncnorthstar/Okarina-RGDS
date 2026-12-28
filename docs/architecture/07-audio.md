# Sound on the RG DS and RG DS Plus

[Porting wiki](README.md) · [Audio experiments](../experiments/07-audio.md)

The game's ARM code schedules sounds. The guest process implements the 3DS digital signal processor (DSP)
interface, mixes the voices and reports their progress. The app process converts the stereo samples
to the output rate and sends them to the device.

```text
Guest process                                    App process
  Game sound thread                                Android AAudio or Linux ALSA
    | settings and sample addresses                  ^ stereo output
    v                                                |
  DSP service and mixer --> shared PCM ring -----> Audio reader and resampler
    |                            ^                   |
    +-- status and event         +--- freed blocks --+
        to the game
```

Three different units of time cross this path. Keeping them separate lets the game logic, the DSP
and the display run at their own rates.

| Unit | Meaning | Rate or duration |
| --- | --- | --- |
| Guest frame | One pair of vertical blanking events (VBlank) | 60 per virtual second while active |
| DSP block or audio frame | 160 stereo sample frames at the 3DS rate | 160 / 32,728 s, about 4.889 ms |
| Output frame | One left sample and one right sample for the device | One per tick of the output stream, typically 48,000 per second |

## The DSP on the 3DS

The 3DS runs DSP firmware. The port provides the service commands, memory and events that
the game uses. The [DSP service](../../runtime/hle/ipc_dsp.cpp) runs inside the guest.
This keeps each voice's state next to the game buffers it reads. Only the final mix crosses the process boundary.

### The service dsp::DSP

The game uses a pipe to initialize the DSP and shared memory to configure the voices.
The startup sequence below describes the interface used by *Ocarina of Time 3D*.

1. `LoadComponent` supplies the firmware. The service maps DSP memory without executing the firmware.
2. `RegisterInterruptEvents` supplies the game's event for audio pipe 2.
3. `GetSemaphoreEventHandle` and `SetSemaphoreMask` configure notification.
4. `WriteProcessPipe` sends the four-byte start command to pipe 2.
5. The first `SetSemaphore` with `0x4000` after the write signals the pipe event.
6. `ReadPipeIfPossible` returns the structure count and DSP addresses.
7. `ConvertProcessAddressFromDspDram` converts each address for both memory areas. The game also queries `GetHeadphoneStatus`.

During playback, the sound thread waits for the event at each block boundary.
It then writes the changes for the next block.

### DSP memory

The guest maps `0x80000` bytes at `0x1FF00000` for reading and writing.
Two areas of `0x8000` bytes alternate between even and odd blocks.
Their base addresses are `0x1FF50000` and `0x1FF70000`.

The service returns 15 structure addresses in `kPipeAnswer`.
DSP addresses count 16-bit words. In this layout the byte offset of a structure is
`2 × (address − 0x8000)` relative to the selected area.
The layout belongs to the service implementation. Firmware versions can use different offsets.

| Structure | Writer | Contents |
| --- | --- | --- |
| Frame count | Game | 16-bit counter for selecting the current area |
| Input configuration | Game | 24 voices, 192 bytes each, with dirty flags, buffers, format, rate, gains and filters |
| Input status | DSP | 12 bytes per voice, including enable state, sync count, sample position and buffer identifier |
| ADPCM coefficients | Game | 16 coefficients per voice |
| DSP configuration | Game | Master volume, output mode and auxiliary buses |
| Intermediate mix | DSP and game | Two buses, each with four channels of 160 signed 32-bit samples |

### The audio frame

The [guest scheduler](../../runtime/hle/threads.cpp) schedules DSP blocks on the
[virtual clock](05-hle-kernel-and-services.md#the-virtual-clock). Block `k` is due at
`ceil(k × 268111856 × 160 / 32728)` ticks.
That gives 204.55 blocks per virtual second, independently of the display rate.
Scheduling one block per VBlank would produce only 9,600 sample frames per second.

The scheduler calls `dsp_audio_frame` at idle, when no guest thread is running.
The game cannot change a voice configuration during the mix.
Once the guest publishes the block, the scheduler signals the game's event.

## What the game writes

The game's sound library reads the sound archive from the RomFS.
It sets a dirty flag for each voice parameter it changes. Either memory area can contain
stale values for the other parameters. Keep a persistent state for each voice and apply
only the fields selected by the flags. Clear the flags and the queue bitmap after applying them.
Otherwise the old commands repeat when the game reuses that area.

The 32-bit buffer addresses use two 16-bit halves in reverse order. The dirty word uses normal word order.
The [input decoder](../../runtime/hle/ipc_dsp.cpp) implements these field formats in `dsp_swapped` and `dsp_input_apply`.

For each new source buffer, validate the address before reading samples.

1. Calculate the byte length from the codec and sample count.
2. Check the physical start and the 64-bit end against the FCRAM range `[0x20000000, 0x28000000)`.
3. Convert the physical address to a guest address with `address − 0x20000000 + 0x14000000`.
4. Check the entire translated range with `guest_range_ok`.

The physical check prevents an address outside FCRAM from selecting a different mapped guest region.

## What the port does

### When an audio frame happens

The mixer in `dsp_voices_frame` performs the following operations for each block.

1. Compare the two frame counts modulo 65,536. Equal counts at startup produce a silent block.
2. Read the master volume and bus settings from the newer area.
3. Apply the dirty fields and coefficients for each voice. Clear the flags after use.
4. Decode, interpolate and filter each active voice. Add its contributions to the main mix and enabled buses.
5. Add the processed bus returns, apply the master volume and saturate the output to signed 16-bit samples.
6. Write the voice status into both areas. The game can read either copy.

A voice starts with an embedded buffer. At the end of a buffer the mixer either loops
or takes the next queued buffer in 16-bit identifier order. It retains the fractional playback position.
The game releases an old buffer when the reported identifier changes and the status flag is set.
After the final buffer, the port reports a disabled input and flags identifier zero for one block.
This convention works because the game reserves zero. Missing that notification can leave a voice occupied after playback ends.

### The mixer

| Stage | Implementation |
| --- | --- |
| Decode | Mono PCM8, PCM16 or DSP ADPCM. Each 8-byte ADPCM group contains a predictor and scale byte and 14 encoded samples. |
| Voice rate | Position in source samples with 16 fraction bits. The rate multiplier can range from 0 to 64. |
| Interpolation | Linear interpolation between samples `n − 1` and `n`. This approximates polyphase selections 1 and 2 in mode 0. |
| Filters | A one-pole filter followed by a biquad filter. Both use integer arithmetic and saturation. |
| Main mix | Four gains per voice. Channels 0 and 2 contribute to the left output. Channels 1 and 3 contribute to the right. |
| Auxiliary mixes | Two independent buses with four gains per voice on each bus. |
| Output | Interleaved stereo PCM16 after the master volume. |

For a block, set `d = floor(rate × 160 × 65536)`. At output position `k`, add
`floor(d × k / 160)` to the starting position. Carry the remainder between samples
so that the total advance at `k = 160` is exactly `d`.
Rounding the increment separately at each sample would accumulate an error.

When a whole block fits in a short source window, the decoder can process consecutive samples together.
It uses one predictor and scale for each group of 14 ADPCM samples.
The sample immediately before the window can belong to a different buffer.
Preserve that sample separately from the ADPCM predictor history.
Decode only through output position 159. At 160 advance the position without fetching the next header.
The game can still replace the next buffer. Longer spans and buffer changes use on-demand decoding.

The one-pole equation is `y[n] = b0 × x[n] + (−a1) × y[n−1]`.
The biquad uses direct form I with two previous inputs and two previous outputs.
The one-pole filter shifts its sum right by 15 bits and the biquad by 14 bits. Each saturates its result to 16 bits.
The DSP stores negated feedback coefficients, so the mixer adds the feedback terms.
The implementation assumes that filter history starts at zero and survives a coefficient change.

### The aux buses

The game applies its own effects to the auxiliary mixes. The exchange uses two successive DSP blocks.

1. For each enabled bus, write the new mix to the other area's intermediate buffer.
2. Let the game's sound thread process that buffer in place.
3. When the area becomes current, add the returned samples to the main mix at the bus volume.

Each channel occupies 160 consecutive words. The port adds the returns before applying the master volume.
This order is an implementation assumption. The exchange adds one block of delay to the effect's own processing.

If all four gains for a voice on a bus are zero, omit only that contribution.
The voice position and filters must advance. The bus can still contain other voices and a return from the game.

### What stops

The service reports a named `guest: STOP` for unsupported requests. Examples include stereo source
buffers, the IMA codec, voice fades, unknown filter bits, nonzero interpolation modes and non-stereo output.
It rejects invalid rates, gains and volumes, unsupported DSP effect data and playback before the game sets the master volume.

Two fields use the name *front bypass*. The port ignores bit 4 of the voice format because its effect is undocumented.
A nonzero front bypass setting on an auxiliary output stops the guest.

### Sleep and wake

For 3DS sleep the game sends state 3 on pipe 2, reads reply 1, unregisters the event and calls `UnloadComponent`.
The scheduler stops issuing audio blocks while the DSP sleeps. On wake the game calls `LoadComponent`,
registers an event and writes state 2. A [pause of the output stream](#the-sound-gap-after-a-wake)
has a separate recovery sequence.

## The audio ring in the boundary

The [shared boundary](../../runtime/shared/boundary.h) has one writer, the guest, and one reader,
the app's audio thread. A block holds `160 × 2 × 2 = 640` bytes.
The 32 entries can hold about 156 ms of source audio. The high-water mark sets the normal fill target.
The reserve is the number of unread blocks actually present.

| Field | Writer | Meaning |
| --- | --- | --- |
| `audio_consumer` | App | Enables writes and waiting for playback |
| `audio_high_water` | App | Target of 1–32 blocks |
| `audio_written` | Guest | Number of complete blocks published |
| `audio_read` | App | Number of blocks copied out |
| `audio_signal` | App | Futex word for reads, increases in the target and stop requests |
| `audio_timeouts` | Guest | Expired waits |
| `audio_dropped` | Guest | New blocks discarded while the reader was stalled |

The boundary initializes the target to eight blocks. The read and write counters occupy separate cache lines.
The writer copies a block and publishes `audio_written` with release ordering.
The reader loads that count with acquire ordering and copies the data.
It publishes `audio_read` only after the copy. The writer can then reuse those entries.
Unsigned subtraction gives the unread count across counter wrap. A difference greater than 32 indicates a broken protocol.

### Back-pressure

At the target, the guest waits on `audio_signal`. A read, a higher target or a stop request wakes it.
After a timeout the guest checks the app's lock on the boundary file.
If the app has ended, the guest exits. If the reader is still present but stalled, the guest discards
new blocks while the count remains at the target. Overwriting the oldest unread block could corrupt an active read.
Once the reader advances, normal waiting resumes.

Once playback starts, the reader never waits for the guest to produce more samples.
If playback needs more than the ring can supply, the app fills the missing part with silence.
Playback resumes at the original rate. The app does not stretch the samples to cover gaps.

## Pacing the game and the displays

The audio device consumes samples at its own rate. Limiting the amount of unread audio keeps the guest near real time.
The two panels refresh independently of this feedback. A busy renderer can hold a guest frame slot long enough to delay the next mix.

The guest checks the reserve when deciding whether to draw an [intermediate picture](04-native-execution.md#picture-in-between-lever).
The target and the minimum reserve have different functions.

| Platform | Target at 30 FPS | Target at 60 FPS | Normal minimum reserve for an extra picture |
| --- | ---: | ---: | ---: |
| Android on RG DS | 8 blocks | 16 blocks | 11 blocks |
| BananaOS launcher on RG DS and RG DS Plus | 22 blocks | 22 blocks | 16 blocks |

On the RG DS, [Android](../../app/jni/app.cpp) adjusts the normal target when the player changes
the frame rate. An explicit `--ei audiohw` value fixes the target across menu changes.

The [reserve check](../../runtime/hle/capture.cpp) starts after the first read.
It stays inactive during the temporary 32-block refill and while the excess drains.
The [BananaOS scheduling rule](../../tools/linux/vulkan/game-steps.h) can accept an isolated dip to 15 blocks
after two ready steps if the queue, CPU and time checks pass.

The [BananaOS launcher](../../tools/linux/vulkan/launch.sh) also limits the guest to two outstanding frame records
while at least 14 blocks remain. Below that level, the guest can use the third slot to reach the next mix sooner.
The app processes every frame record because later records can depend on its state.
It can omit a presentation if it has a newer picture or the output is unchanged.

## The app's sound output

### The callback

On Android the [AAudio stream](../../app/jni/audio.cpp) requests 48 kHz, stereo PCM16, shared access,
low latency and game usage. The device mixer calls the data callback when it needs output.
This callback uses fixed storage. It must not allocate, lock, sleep or write files.
It publishes counters for other threads and wakes the guest after a successful ring read.

A change of audio route can disconnect the stream. The error callback starts a separate thread
to close and reopen it. The reader initializes the resampler with the actual stream rate.

### Linux (BananaOS)

A dedicated [ALSA thread](../../app/linux/audio_alsa.cpp) fills one period at a time.
The blocking write to the playback device controls when the next period starts.
The [requested format](../../app/linux/audio_linux.h) is 48 kHz stereo PCM16 with a 480-frame period (10 ms).
The app uses the period and rate returned by ALSA.

| Setting | BananaOS launcher | [Direct executable](../../app/linux/cli.h) | [Option and range](../../app/linux/cli.cpp) |
| --- | --- | --- | --- |
| Ring target | 22 blocks | 16 blocks | `--audio-hw` (1–32 blocks) |
| Requested ALSA buffer | 40 ms | 40 ms | `--audio-buffer` (10–500 ms) |

The launcher enables `PRIME_AUDIO`. Before the first write, the thread waits for the target reserve.
The wait ends at most 750 ms after the first block arrives. Pause, stop and shutdown can also end the wait.
This protects startup without adding a delay to every write.

### The resampler

The [shared reader](../../app/jni/audio_ring.h) uses leftover samples before it reads another block.
It fetches up to eight blocks at once and only enough for the current request.
Freeing blocks for a later request would let the guest run ahead.

The [output resampler](../../app/jni/resample.h) converts the mixed stereo stream.
This is separate from changing the playback rate of an individual voice.
For output frame `j`, the input position is `j × 32728 / output_rate`.
An integer part and a remainder preserve that position across calls.
The resampler interpolates each channel between adjacent input frames and rounds to the nearest signed 16-bit value.

For `n` remaining output frames, the reader calculates the source demand as follows.

```text
left  = owed + floor((frac + (n - 1) × input_rate) / output_rate)
need  = left + 1
```

`owed` counts the input frames still needed for the next left sample. `frac` is the fractional position in units of `1 / output_rate`.
The extra input frame supplies the right sample even at a whole position.
During a pause the reader requests only the remaining fade. Both platforms use a 5 ms fade to suppress clicks.

## The sound gap after a wake

A paused stream frees no blocks. The [app's resume logic](../../app/jni/app.cpp)
temporarily increases the reserve so the guest can produce sound before the output restarts.

| Phase | Action | End condition |
| --- | --- | --- |
| Fill | Raise the target to 32 blocks and signal the writer. Keep playback paused. | At least 20 unread blocks or 500 ms since resume, subject to the save hold below |
| Drain | Restart playback and retain the raised target. | Fewer unread blocks than the normal target |
| Guard | Restore the normal target. Watch the reserve and underruns. | 30 consecutive checks with at least half the normal target and no new underrun |

A three-second limit from resume ends recovery and restores the normal target.
During recovery the app can skip a presentation when the reserve is low and a newer record is ready.
Pictures that must be shown remain eligible for presentation.

### Resuming after Save state

The guest's `dsp_state_save` preserves each voice's four queue slots, current buffer, fractional position,
decoder and filter histories, gains and pending status changes. The temporary decode window expires at the end of each block.

Both Quick saves and numbered slots pause for a preview. When the app dispatches a save during refill,
it can keep the output paused while the guest and renderer copy the [savestate](../savestate.md).

```text
App       pause → request save → finish queued records → copy renderer → reply
Guest             receive request → copy guest state ────────────────→ next record
Audio     paused ───────────────────────────────────────────────────→ refill rule
```

The two copies can overlap. A renderer reply alone cannot establish that the guest copy finished.
The first guest record after the reply confirms that both copies are complete.
The app then applies the normal refill rule. The background file write can continue during playback.

A refusal, renderer failure, blocked audio writer or the 500 ms refill limit releases the hold.
A full ring alone does not prove that the writer is blocked. The guest can finish copying after filling the last slot.
The app checks whether a futex wake on `audio_signal` actually woke a waiting writer.
This prevents a deadlock when the guest needs to publish one more block before the next video record.
Loads, queued requests and saves without shared memory do not start a hold.

## Measuring silence

| Signal | Interpretation |
| --- | --- |
| Underrun | The app lacked samples for one callback or ALSA period during playback. |
| Inserted silence | The number of missing stereo output frames that the app filled with zeros. Divide by the output rate to get seconds. |
| Device xrun | The underlying audio stream reported a timing failure. The app can supply silence on time without a device xrun. |
| Dropped block | The guest had a block ready but could not publish it because the reader stalled. |

A silent block produced by the game counts as delivered sound. An intentional pause and its fade are excluded from underruns.
A growing frame queue together with a shrinking audio reserve can indicate that the renderer is delaying the mixer.
Check both [processes](08-boundary-and-app.md) before changing buffer sizes. A larger reserve can cover a short delay but also increases potential playback latency.

## Sources

- [3DS DSP memory](https://www.3dbrew.org/wiki/DSP_Memory_Region), [DSP services](https://www.3dbrew.org/wiki/DSP_Services) and [3DS hardware](https://www.3dbrew.org/wiki/Hardware)
- [DSP service, voice protocol and mixer](../../runtime/hle/ipc_dsp.cpp) and [guest scheduler](../../runtime/hle/threads.cpp)
- [Audio ring protocol](../../runtime/shared/boundary.h), [shared reader](../../app/jni/audio_ring.h) and [output resampler](../../app/jni/resample.h)
- [Android audio](../../app/jni/audio.cpp), [BananaOS audio](../../app/linux/audio_alsa.cpp) and [resume logic](../../app/jni/app.cpp)
