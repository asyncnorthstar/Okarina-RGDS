# Timing and resource use

[Porting wiki](README.md) · [Performance experiments](../experiments/09-performance.md)

The game updates the scene, each panel displays pictures and the sound device plays samples at different rates.
A game step can supply two upper pictures, one lower picture and several blocks of sound.
To locate a delay, follow each item from its producer to its consumer.

## Four clocks

| Clock | Unit | What advances it |
| --- | --- | --- |
| 3DS display | One guest frame per pair of VBlank interrupts, 60 pairs per virtual second | The [guest scheduler](05-hle-kernel-and-services.md#the-virtual-clock) advances virtual time. Both screens receive an interrupt. |
| Game | Normally one logic step per two VBlanks | The game samples input and updates the scene. The guest can draw twice from one step. |
| Audio | 160 stereo samples at 32,728 Hz per DSP block | A DSP event occurs about every 4.89 ms of virtual time. The app resamples the blocks for the sound device. |
| Physical display | One refresh per panel about every 16.67 ms at 60 Hz | Each display controller scans out its current image, even if the image has not changed. |

At 30 steps per second, the time available per step is about 33.33 ms.
The time between adjacent upper pictures at 60 FPS is half that.
These are deadlines for a sequence of operations that can overlap.
The CPU can prepare one picture while the GPU renders another.

The diagram shows steady play with an intermediate picture on each step.
It shows guest order. The physical display can lag behind this sequence.

```text
Guest VBlank pair       n        n+1       n+2       n+3       n+4
Upper picture           A       A to B      B       B to C      C
Lower picture           A        hold       B        hold       C
Logic state shown       A                   B                   C
```

A frame record describes the work up to a guest VBlank pair. It can contain work that changes neither screen.
Counting records, Vulkan submissions or panel refreshes as new pictures would overstate the rate visible to the player.

## Adaptive 60 FPS

Okarina requests 60 FPS on first start. The saved frame rate takes precedence.
At 30 FPS the game draws the regular poses. At 60 FPS the guest can insert an
[intermediate pose](04-native-execution.md#picture-in-between-lever) on the upper screen.
The game still advances its simulation once per step.

The extra draw needs two compatible poses, a continuous camera view and time before the next VBlank.
For example, blending across a camera cut would show a view that belongs to neither scene.
If the first VBlank has already passed, the guest keeps the remaining time for the regular draw.

### When to omit work

The [interpolation controller](../../runtime/hle/interp.cpp) checks three independent signals.

| Signal | Reason to enter recovery |
| --- | --- |
| Three outstanding frame records | The next publication can block until the app releases a slot. |
| Render thread uses at least 90% of a CPU over four steps | The app has little time to process an extra record. This measures thread CPU time, independent of GPU use. |
| Low sound reserve | The guest must reach the next mix before the sound device runs out of samples. |

After eight consecutive steps without these signals, the guest leaves recovery.
During recovery, the app's CPU share and the supply of sound determine whether an extra draw is possible.
A full queue alone can mean that the renderer is waiting for a display.

| Policy at 60 FPS | RG DS on Android | RG DS and RG DS Plus on BananaOS |
| --- | --- | --- |
| Target unread blocks | 16 | 22 with the packaged launcher |
| Normal reserve for recovery draws | 11 blocks | 16 blocks |
| Opportunity during recovery with CPU time available | Even steps | Consecutive steps when the reserve is ready |

The [BananaOS policy](../../tools/linux/vulkan/game-steps.h) permits an isolated dip to 15 blocks in play.
Both preceding steps must have had sufficient sound. There must be two outstanding records and a known render CPU share below 70%.
The last step must have used less than 18 ms of guest CPU time and less than 38 ms of elapsed time.
The two preceding steps together must have taken less than 72 ms.
These limits are scheduling choices for this port. Other devices can have different costs for the same work.

## Queue depth and latency

Both rendering and sound depend on the guest thread. If the guest waits too long for a free frame slot,
it also stops supplying sound. If it gets too far ahead, a button press takes longer to reach the display.

The [boundary](../../runtime/shared/boundary.h) has three frame slots and a separate ring of 32 sound blocks.
The ring capacity, fill target and number of unread blocks are different quantities.
For example, 16 unread blocks hold about 78 ms of source sound.
The audio device has its own output buffer, so this value alone cannot give total input-to-sound latency.

The [Linux launcher](../../tools/linux/vulkan/launch.sh) uses a separate threshold for publication.
With at least 14 unread blocks, the guest limits itself to two outstanding records.
Below that threshold, the third slot lets the guest publish and continue toward the next mix.
The [audio chapter](07-audio.md) explains startup, refill, resampling and the change of target with the frame rate.

## What reaches each panel

Track each screen separately from the point where the game changes its image.

1. Identify the guest frame that contains the change.
2. Follow the [Vulkan submission](12-vulkan.md#follow-one-submission) to completion.
3. Identify the refresh that first shows the new image. On BananaOS use the KMS page flip.
   On Android use actual presentation times when the driver supplies them through `VK_GOOGLE_display_timing`.
   Without those timestamps, report submission timing separately. A queued image can still miss its refresh.
4. Compare the interval between displayed pictures with the distance between their guest frames.

The [interval classifier](../../app/jni/ontime.h) rounds the display interval to refresh periods.
Equal intervals mean the picture arrived on time. More refreshes mean it arrived late. Fewer mean it arrived early.
A gap of at least four guest VBlanks between the game's own changes counts separately as a pause.
Use the game's changes for this check, including changes that the app did not show.
Otherwise, several missed presentations could look like a pause in the game.

An omitted intermediate picture can leave the regular picture on time.
To describe smoothness, include the rate of new pictures on each screen, the longest intervals and any sound loss.
Keep load transitions visible when describing a complete session.

## Memory, storage and heat

The [two devices](03-rg-ds.md#memory-and-storage) share a CPU and GPU design.
The Plus has larger panels and less memory available to the OS.
Budget for both processes, the kernel, image queues, driver allocations and the desktop or menu.
Count a shared allocation once when estimating total memory. Summing both processes' resident sizes can count it twice.

| Resource | Design rule |
| --- | --- |
| Shared records | Use memory-backed storage for frequent writes. A dirty page on the storage card can delay both rendering and sound. |
| Read-only game files | Use bounded [RomFS reads or read-ahead hints](../../runtime/hle/ipc_fs.cpp) to bring selected data into the reclaimable file cache. A hint can fail. The normal read must still work. |
| GPU objects | Keep resources alive through the last submission that uses them. Bound the [caches](12-vulkan.md#separate-the-caches) independently of the size of the game. |
| Processor time | Distinguish time spent running from time waiting on another thread, I/O or a fence. Check sustained clock rates as the handheld warms up. |

The Plus has no swap on BananaOS. An extra image allocation can displace useful file pages and cause later card reads.
A reduction in CPU work per draw can also reduce heat and help the CPU maintain its clock during a longer session.

## Locating a delay

| Symptom | First distinction to make |
| --- | --- |
| Upper motion is uneven while the lower panel stays regular. | Did the guest omit a pose, or did the app miss a refresh after receiving it? |
| Both panels stall and the audio reserve falls. | Was the guest blocked on a full queue, reading a file or using the CPU? |
| A scene is slow only on first entry. | Separate file reads, texture uploads and Vulkan pipeline creation. Each has a different cache. |
| The first picture after resume is wrong. | Check restored image contents, resource ownership and display timing before changing the game clock. |
| The same scene slows down later in a session. | Check memory pressure and clock limits before attributing the change to the scene. |

### Short replays from a savestate

For a repeatable delay, save before it starts. Restore the same state and input for each comparison.
Allow the renderer to warm up after the restore. Compare the same guest frames through the delay and recovery.
Use fixed poses for a pixel comparison and adaptive drawing for a timing comparison.
A longer run is necessary if the cause precedes the saved state or the problem appears only after sustained play.

See the [replay procedure](../experiments/09-performance.md#short-replays-from-a-savestate)
and [savestate commands](../savestate.md#replaying-recorded-input-from-a-savestate-on-the-plus).
