# Boundary and app

[Porting wiki](README.md) · [App experiments](../experiments/03-rg-ds.md#app-and-boundary-experiments)

The app runs one guest process at a time. The guest runs the game,
kernel, services and DSP. The 64-bit app runs the Vulkan renderer, presents both
screens, plays the sound and collects input. Both platforms use the same
shared-memory protocol for frames, sound, input and control.

Follow a [frame](#the-frame-queue), a [button press](#input) or a
[save request](#save-and-load-over-the-boundary) across the two processes.
For the launcher and storage layout, see [installation](#getting-the-game-onto-the-device).

## Why two processes

Both the RG DS and the RG DS Plus can [execute the game's ARM
instructions](04-native-execution.md) in a 32-bit process. The Vulkan driver
runs in a 64-bit process. To connect them, the port separates the game from
the platform code and gives both processes a common file layout.

```text
32-bit guest                 Shared memory                  64-bit app
Game → GSP and capture   ──→ frame queue     ──→ Vulkan → upper and lower panels
Game → DSP mixer         ──→ audio ring      ──→ resampler → sound device
Game ← HID               ←── input sample    ←── buttons, stick, touch, motion
Game ← APT               ←── system events   ←── Android activity
Guest state              ←─→ control words   ←─→ menu and renderer state
```

The [app core](../../app/jni/app_core.h) uses the same protocol on both
systems. Platform code supplies the windows, sound output and input events.

| Platform | Entry point | Display | Audio | Input |
| --- | --- | --- | --- | --- |
| Android on RG DS | [Activity](../../app/src/dev/okarina/app/Main.java) and [JNI](../../app/jni/app_android.cpp) | [Vulkan swapchains](../../app/jni/vulkan_android.cpp) | [AAudio](../../app/jni/audio.cpp) | [Android events](../../app/jni/input.cpp) |
| BananaOS on RG DS and RG DS Plus | [Linux player](../../app/linux/main.cpp) | [DRM/KMS](../../app/linux/kms.cpp) | [ALSA](../../app/linux/audio_alsa.cpp) | [evdev](../../app/linux/evdev.cpp) |

### Why the HLE stays in the guest process

A game thread often needs the result of a kernel call or a service request
before it can execute its next instruction. The [high-level implementation
of the 3DS services](05-hle-kernel-and-services.md) answers in the same process.
Only the resulting batches of graphics commands, memory changes and mixed
sound cross to the app. The app can omit a picture from the display but
must consume each frame's memory changes in order.

## Starting the guest process

1. The launcher selects the game executable, the RomFS byte range and the
   player's save directory. See [Installation](#getting-the-game-onto-the-device)
   for the different storage layouts.
2. The [app](../../app/jni/app.cpp) prepares the renderer and creates the
   shared file. It sets `first_frame`, `frame_seq` and `frame_done` to zero
   for a new game or to the frame in a [savestate](#savestates).
3. The app calls `posix_spawn` with the game image, `--romfs`, `--save-dir`
   and the shared file's path after `--boundary-refs`. The guest checks the
   layout and starting frame before it publishes anything.

The [Android build](../../app/build.sh) puts the static 32-bit executable
in `lib/arm64-v8a/libguest.so`. The library name lets Android install it in
the app's executable native-library directory. The guest links the NDK's
32-bit C library for API level 34. When the APK contains both guest programs,
[guest selection](../../app/jni/guest_pick.h) tries the 32-bit executable
without arguments. Only `ENOEXEC` selects the alternative. BananaOS packages
only the native 32-bit guest.

## The boundary

Both processes map one file with `MAP_SHARED`. On Android the app creates
`boundary.bin` in the run's private files directory. On BananaOS it uses an
anonymous file (`memfd_create`) and passes `/proc/<app>/fd/<n>` to the guest.
This keeps frame traffic off the SD card.

The [protocol header](../../runtime/shared/boundary.h) defines layout
version 13. When changing this interface, keep the following properties.

- Fixed-width fields and `static_assert` checks keep offsets and sizes identical.
- References use offsets or indices. A process can map the file at any address.
- Each control word has one writer. The three futex words each have their own
  cache line. The frame counters share the first line.
- When attaching, the guest checks the magic (`OT3B`), layout version, file and
  ring sizes, audio format and starting frame.

### Regions

```
0x0000000  control page (4 KiB, offsets below)
             0x000  identity, sizes, run state, stop request, wait and timeout counters
             0x02c  frame_seq             0x030  frame_done
             0x040  guest_signal          0x080  app_signal
             0x100  input sample          0x140  input_ack
             0x180  app_event             0x1c0  reserved
             0x200  audio_written         0x240  audio_read
             0x280  audio_signal          0x2c0  audio format, high-water mark, consumer
             0x300  audio_timeouts        0x304  audio_dropped
             0x340  first_frame           0x380  app_state
             0x3c0  renderer_done         0x400  guest_state
             0x440  renderer_ask          0x444  renderer_frame
             0x480  app_busy_us           0x484  app_interp
             0x488  app_boots             0x4c0  guest_interp
             0x4c4  guest_boots           0x4c8  guest_commit
             0x500  app_state_path        0x700  renderer_path (512 bytes each)
0x0001000  frame slot 0 (8 MiB including the 64-byte slot header)
0x0801000  frame slot 1
0x1001000  frame slot 2
0x1801000  audio ring (32 entries of 640 bytes)
0x1806000  end of file
```

| Region | Writer | Reader | Content |
| --- | --- | --- | --- |
| control | both, word by word | both | run state, exit code, stop request, frame counters, wait timeout, timeout counters |
| frame queue | guest process | app process | frame records with optional LIST references for live playback |
| input | app process | guest process | the twelve buttons, two boots shortcuts, the circle pad, touch, the latch, gyroscope angles, gravity |
| audio ring | guest process | app process | mixed stereo PCM16 audio frames, 160 samples each, at 32728 samples in one second |
| events | app process | guest process | HOME, SLEEP |
| savestates | both | both | requests, answers and paths for [saving and loading](#save-and-load-over-the-boundary) |

### The frame queue

Frame `k` uses slot `k % 3`. Each slot can hold 8 MiB minus its 64-byte
header. The guest refuses an oversized record with `kTooBig`.

1. The guest reads `frame_done` to check ownership. If the slot is free,
   it can build the record there. If the slot is busy, the guest records
   into a local buffer and copies the result once it owns the slot.
2. The guest completes the header and payload before it publishes `k + 1`
   to `frame_seq` with a release store. The app reads that counter with
   acquire ordering before it reads the slot.
3. After the renderer consumes the record, the app advances `frame_done`
   to `k + 1`. The guest can then reuse that storage. When the queue is
   full, the guest waits before publishing.

The [BananaOS launcher](../../tools/linux/vulkan/launch.sh) sets
`PACE_RESERVE=14`. When at least 14 audio blocks are unread, the guest
limits publication to two outstanding records. This leaves one slot for
the next record. When the reserve drops, all three are available again.

At the 32-bit counter wrap, both `UINT32_MAX` and zero use slot zero.
The guest must wait for the app to finish `UINT32_MAX` before writing
frame zero there. At shutdown the app reads `run_state` before `frame_seq`
so that it sees the final publication even if the guest has already stopped.

On Android, if a direct recording outgrows its slot, the guest copies the
prefix to the local buffer and finishes there. A simultaneous file recording
still gets the complete frame. Publication still fails. On Linux a direct
recording stops at overflow.

#### Live LIST references

The frame queue starts with the [capture format](../pica-capture.md). Ordinary
`--boundary` and every file capture use that format unchanged. The two-screen
Vulkan player requests `--boundary-refs`. Only that live reader
also accepts a 16-byte record with four little-endian words, type 5, size 16,
guest address and byte count. It stands in for a LIST that repeats a MEMORY
payload. The boundary layout and savestate formats stay the same.

Both ends use [`live_list::Source`](../../runtime/shared/live-list.h).
Within a frame they track the last MEMORY of at least 4096 bytes since
the previous LIST. Even a one-byte overlap by
a later small MEMORY cancels it. A reference must match its address and
length exactly, both multiples of eight, wholly in the linear heap. Each
LIST consumes the candidate. The reader uses the bytes in the immutable
frame because intervening GPU work could change the renderer's copy. It
still checks the GX request and executes the list in full. An unmatched
reference fails the frame. The [recorder](../../runtime/hle/capture.cpp)
also checks that the game's bytes still agree before emitting a reference.

### Wake-ups

A waiter reads an event counter, checks the condition and calls the shared
`FUTEX_WAIT` with the counter value it read. A change before the call
prevents the thread from sleeping. A change while it sleeps wakes it.
The waiter then checks the condition again. A stop request can wake a
frame waiter even when no new frame arrived.

| Counter | Writer | What wakes the reader |
| --- | --- | --- |
| `guest_signal` | Guest | A new frame, a run state change, a renderer request or a savestate reply |
| `app_signal` | App | A free frame slot, a renderer reply or a stop request |
| `audio_signal` | App | Sound consumed, a higher audio limit or a stop request |

Both players set `wait_ms` to 1,000 ms. The boundary header's default is
100 ms. The control page counts expired frame waits in `guest_timeouts`
and `app_timeouts` and expired audio waits in `audio_timeouts`.
When [resuming after a save](07-audio.md#resuming-after-save-state), the app checks
the audio ring between shorter sleeps in the same frame wait. Only expiry of
the full wait counts as a timeout and triggers the child liveness check.

### The audio ring

The guest writes a block of 160 stereo PCM16 samples (640 bytes) when the DSP
runs. The ring holds 32 blocks at 32,728 Hz. The app resamples the sound for
AAudio on Android and ALSA on BananaOS. The sound device sets the pace because
the guest waits when the unread block count reaches the app's high-water mark.

| Player | Normal high-water mark |
| --- | --- |
| Android, RG DS | 16 blocks at 60 FPS, 8 at 30 FPS |
| BananaOS shelf launcher | 22 blocks at either frame rate, with a 40 ms ALSA buffer |
| `okarina-linux` without launcher options | 16 blocks |

Eight blocks hold 39.1 ms of sound. [Sound](07-audio.md) explains the higher
target during recovery. If the consumer stalls for a full wait, the guest
counts each new block it drops in `audio_dropped` until `audio_read` advances.
The unread blocks stay intact.

### Liveness: the app's lock

The app holds an exclusive `flock` on the shared file. Its descriptor
closes on execution of the guest (`O_CLOEXEC`). The guest opens the file
itself and tries to take a shared lock after a wait expires. If the lock
succeeds, the app has released its lock or exited. The guest ends the run.

For a normal exit, the guest publishes its exit code and `kStopped`.
The app also checks the child with `waitpid`. On Android the app creates,
locks and sizes each new file beside the old one before renaming it over
the old path. An older guest can finish using the previous mapping safely.

### Quitting during a save

The guest sets `guest_commit` to pending under the queue lock before acknowledging a commit.
The helper clears it after the last job succeeds. A failure stays visible through exit.
On a stop request the guest finishes any savestate and the normal save queue before publishing
`kStopped`. A failed commit names the failed step in a `ControlArchive` STOP and gives exit 3
instead of the usual app stop (5).

The app checks both kinds of save while waiting for the child, including a commit queued after
the stop request. Either extends the one-second wait to 30 seconds from the original request.
A failed or interrupted commit makes the run fail and warns the player even on activity teardown.

<a id="nothing-waits-for-the-card"></a>

### Storage and the frame loop

On BananaOS, writing a dirty page to the SD card can block the thread
that needs it. The player sets `core::Start::slow_files` to move frequent
writes away from the render and game threads.

| Data | Path |
| --- | --- |
| Shared frames and sound | Anonymous file in memory |
| Guest log and recorded input | One pipe per stream with an [app writer](../../app/jni/guest_file.h) on a background thread. The guest writes directly if the pipe cannot open |
| App log | [In-memory ring](../../app/linux/log_ring.h) with a writer thread |
| In-game saves on either system | [Filesystem helper](../../runtime/hle/ipc_fs.cpp) in the guest |
| Savestates on either system | Snapshot in memory at the frame boundary and a [guest writer](../../runtime/hle/state.cpp) |

The guest can warm the file cache for selected assets. A RomFS read still
waits for any pages missing from the cache.

## The two panels

The 3DS images measure 400×240 above and 320×240 below. Vulkan renders them at
the following default sizes and fits them to the panels.

| Device | Upper / lower render size | Upper / lower panel size | Top view |
| --- | --- | --- | --- |
| RG DS | 800×480 / 640×480 | 640×480 / 640×480 | 4:3 |
| RG DS Plus | 800×480 / 640×480 | 1024×768 / 1024×768 | 4:3 |

On the RG DS, a saved 5:3 view on Android puts the top image in a 640×384 rectangle
with 48-pixel bars above and below the image. [Graphics](06-graphics.md) explains how
the default 4:3 view adjusts the projection and positions the 2D layer.

On Android the RG DS uses a `SurfaceView` for each display. Each provides
an `ANativeWindow` for its own Vulkan swapchain. The `Activity` on display
0 drives the lower panel. A `Presentation` on display 2 drives the upper
panel. The frame counter uses `VK_GOOGLE_display_timing` when available.
Otherwise it counts submissions, which can differ from displayed pictures.

On BananaOS the [connector defaults](../../app/linux/cli.h) put the upper
screen on `DSI-2` and the lower on `DSI-1`. The [KMS code](../../app/linux/kms.cpp)
selects a mode and a separate compatible display controller for each panel.
The counter uses page flips. See [Vulkan presentation](12-vulkan.md#follow-one-submission).

### No single-display fallback

Both the game and the menu require two surfaces. The Android app stops with
`FAIL no presentation display: one screen has nowhere to go` if it cannot
find the second display.

## Input

The [input code](../../app/jni/input_core.cpp) combines device events into
one sample. The guest reads it once per frame for `hid:USER`. The app makes
`input_seq` odd while it writes the sample and even when it finishes. The
guest accepts a sample only if it reads the same even sequence number
before and after copying the fields. If all 64 attempts fail, it keeps
the previous sample and sends no acknowledgement.

### Buttons and the latch

The low twelve bits of the pad state represent the 3DS buttons. A, B, X,
Y, L, R, START and SELECT map directly. The hat supplies the D-pad.

A press can start and end between guest frames. The app accumulates every
pressed button in `input_pressed` until `input_ack` matches the last
published sample. The guest uses `pad | pressed` on the first frame that
takes a sample and `pad` on later frames that reuse it. This preserves a
short press even if the latest sample already shows a release.

### Circle pad

The [stick conversion](../../app/jni/input.h) maps the left stick to a
circle with radius 156 in 3DS units.

1. Centre the pad inside the radial dead zone. It defaults to 10% and can
   range from 0% to 30% in steps of five percentage points.
2. Shorten any vector longer than one to unit length, keeping its direction.
3. Scale both axes to ±156, with positive Y up. Round to integer coordinates
   and correct any point that rounding put outside the circle.

### Touch

Only the lower panel supplies touch. Reject points outside the bottom
image's rectangle. For a point inside it, use the displayed rectangle
`(left, top, w, h)` in surface pixels, independent of the render resolution.

```text
x_3ds = floor((x - left) * 320 / w)
y_3ds = floor((y - top)  * 240 / h)
```

### Aiming by motion

The RG DS supplies angular velocity and acceleration. The RG DS Plus has
no IMU and supplies zero rotation. Use the same lower-panel coordinates
for both sensors so that the game's gravity correction agrees with a turn.
The standalone Android launcher enables aiming at 100% sensitivity
without inversion.

- On BananaOS the [IIO thread](../../app/linux/motion_iio.cpp) applies
  each sensor's scale. The [orientation transform](../../app/linux/motion_iio.h)
  maps the raw axes of the RG DS to `(+X, -Y, -Z)`.
- On Android the [sensor thread](../../app/jni/motion.cpp) reads an
  `ASensorEventQueue`. It uses the lower display's `getRotation()` to
  account for the difference between natural and displayed orientation.

The [motion code](../../app/jni/motion_core.h) integrates angular velocity
and filters gravity. Positive yaw turns left and positive roll turns
clockwise. Cumulative angles preserve a turn across several sensor updates
between guest frames.

| Field | Unit | Note |
| --- | --- | --- |
| `input_gyro_yaw`, `_pitch`, `_roll` | 2⁻¹⁶ degree | each wraps modulo 2³², so the guest takes the difference of two samples |
| `input_grav_x`, `_y`, `_z` | 1/512 g | in the lower panel's frame. All three 0 means no sensor |

The guest converts the changes in angle to entries in the `hid:USER` ring.
The game assumes 0.01 s per entry, filters drift and uses a 1.8 °/s dead
zone. It multiplies yaw by 2.1 and pitch by 1.46. The writer accounts for
the dead zone and carries rounding error into the next entry.

Opening the menu or leaving the Activity pauses motion. Polling resumes
only when both pauses have ended and the run is active. The app discards
events older than the resume time and uses the first fresh gyro event to
start a new interval. This keeps the accumulated angles and excludes any
turn during the pause.

### Keys of the port

The default bindings are as follows. The RG DS Plus has no R3.

| Keys | Action |
| --- | --- |
| L2, R2 | Hold a touch on item slot I or II |
| L3 and R3 (if available) | Show or hide the frame counter |
| D-pad up, down | View / Navi, Ocarina |
| D-pad left, right | Toggle Iron Boots or Hover Boots respectively (USA Rev 1 only) |

**Controls** shows L2, R2, L3, R3 and the D-pad directions (up, down, left, right).
These eight rows have the same options. The last two rows are **Stick dead zone** and **Back**.
You can set each button to **Item slot I**, **Item slot II**, **Ocarina**, **View / Navi**,
**Quick save**, **Quick load** or **Frame counter**.
The last three shortcuts operate once per press.
On USA Rev 1, each button can also operate the **Iron Boots** or **Hover Boots**.
**Off** disables the shortcut.
The app keeps the settings in `settings.txt`. If `r_three` is missing, R3 controls the frame counter.
For compatibility, `pad_left` and `pad_right` retain values 1 and 2 for the Iron Boots and Hover Boots.
Values 3 through 9 on these two keys correspond to values 1 through 7 on the other keys.
The app sends SELECT to the game.

The RG DS can report L2 and R2 as both trigger axes and keys. The app
combines them into one press per trigger.

A mapped touch lands at the centre
of the chosen button on the bottom screen. The most recent held binding wins until released.
A real finger takes priority over all bindings. These coordinates apply on other game
screens too. Opening the port menu clears the touches until a fresh press.

Only USA Rev 1 has the [boots hook](04-native-execution.md#the-boots-on-the-d-pad).
Adult Link must have the boots and be able to use them. A second press removes
them. The d-pad still reaches the game's menus in all regions.

### The menu

The Anbernic key opens the [menu](../../app/jni/menu.h). BananaOS uses
`BTN_MODE` for this key. Holding Home for 1.5 s ends the game on BananaOS.
On Android, `KEYCODE_F10` can move focus to the other display. The second
window forwards keys and joystick events to the Activity, so either
window can receive input.

On Android and BananaOS, the in-game menu, submenus, messages and
confirmation prompts use the launcher language.
The available languages are English, German, French, Spanish and Italian.
**Game Language** in **Settings** changes only the language of the game.
The tables in this section use the English menu labels.

The render thread stops consuming frames. The guest blocks when the frame
queue fills. Sound pauses. Vulkan blends the menu over the last picture
using textures that the CPU updates when the menu changes. Both panels
use the launcher's Geist type at [display resolution](12-vulkan.md#menu-canvas-allocations).
The top screen shows the pause indicator, menu path, time, battery, available previews and messages.
The bottom screen shows groups of actions, settings and system entries. The button guide changes immediately with the selection.

The menu fades in on the two panels. After **Resume**, it fades out while the game runs.
The maximum time for each transition is 100 ms. The compositor uses the menu textures. No new full-screen buffers are necessary.
After the menu opens, only the bottom screen shows the selection animation.
The **Settings**, **Controls** and **Info** pages move horizontally by a maximum of 18 layout pixels.
The menu updates a value immediately. The new value moves up by a maximum of 6 layout pixels and changes to the accent color.
Hold **Up** or **Down** to move through a list.
On the **Save state** and **Load state** rows, hold **Left** or **Right** to move through the slots.
In the grid, you can hold a direction to move through a row or column.

| Entry | Action |
| --- | --- |
| Resume | Close the menu with A, B or the menu key |
| Save state, Load state | Choose Quick or a numbered slot. Left and Right step by one, L and R by ten. X opens the grid |
| Settings | Open the [Settings](#settings) menu |
| Save and quit | If Quick contains a state, show its date and time and the confirmation prompt. Close the game only after the guest saves to Quick |
| Back to launcher | Ask for confirmation and return to the Okarina launcher without saving. Pause automatic start for this visit |
| Quit game | Ask for confirmation and [stop the run](#quitting-during-a-save). Android removes the task from recents |

For **Save and quit**, the top screen shows **Saving Quick before exit...** until the guest
reports the result. On success, the app redraws the last picture with **Quitting game...**
before shutdown. If the save fails, the app shows the error and play continues.

For **Quit game** and **Back to launcher**, the initial selection is **Cancel**.
Press **Right** and then **A** to select **Quit** or **Return**.
**Back to launcher** is available when the Okarina launcher starts the game.
Android stops the run and scans the game folder again in the same activity.
On BananaOS, the player returns status 42 after it releases the displays.
`Okarina.sh` then starts the launcher with `--from-game`.
The regular automatic start setting does not change.

The finger can slide between rows before release. The menu uses the
same panel coordinates for drawing and touch. For a value between
arrows, the left half steps back and the right half steps forward.
Tapping an unselected state row selects it. A second tap requests the
action. Switching between play and the menu cancels the current touch
and suppresses held buttons until release.

The [PNG writer](../../app/jni/png_store.h) streams the upper panel first
and centres the narrower panel with black margins. It holds one RGB row
plus its filter byte and renames the temporary file after a successful close.

### Settings

| Settings | Function |
| --- | --- |
| Frames per Second | Select 30 or 60 FPS for the top screen. The default is 60 FPS in all regions on Android and BananaOS |
| Frame counter | Show or hide the counter immediately |
| Game Language | Select Auto or a language for the next start |
| Screenshot | Save a picture of the two screens without the menu in `screenshots/` |
| Controls | Change the button shortcuts and the stick dead zone immediately |
| Info | Show the build, render sizes and run directory |
| Back | Go back to the Settings row in the in-game menu. B has the same function |

In **Controls**, **B** and **Back** select the **Controls** row in **Settings**.
To go back to the **Info** row in **Settings**, press **B** or **A**, or tap the **Info** page.

The menu writes `settings.txt` in the run's folder. An absent `fps` line
selects 60 FPS. An explicit `fps=30` or `fps=60` persists across starts.
Both settings keep the game at 30 logic steps per second. At 60 FPS the guest
can [interpolate a top-screen picture](04-native-execution.md#picture-in-between-lever)
between steps. The app tells the guest the selection in `app_interp` and
reports render thread CPU time in `app_busy_us`. The guest reports support
in `guest_interp`. The guest checks the frame queue,
render thread load and remaining audio before drawing an extra picture. A request for
60 FPS therefore does not guarantee 60 displayed pictures each second.

The menu keeps the `render` and `view` values when saving other settings.
On BananaOS the `render` presets are `800x480`, `1024x576` and `1024x768`
for the Plus. The first uses 2×, the second keeps the bottom at 640×480 and
the third uses the panel dimensions. Explicit `--native` or `--render` options
take priority. The Android [launcher](../../app/src/dev/okarina/app/Launcher.java)
reads the saved view and counter before Vulkan setup. The in-game menu
has no size selector.

The game reads its language from `cfg:u` at startup. The guest reports
the build so the menu can offer the correct choices. USA supports English,
French and Spanish. Europe adds German and Italian. Japan uses Japanese.
An explicit choice sets `--language`. Auto uses the Android language
setting or the device language. BananaOS sends no override.

### HOME and SLEEP

When the Android Activity leaves the screen, the app sends SLEEP if the
device is no longer interactive and HOME otherwise. The low byte of
`app_event` holds the latest event. The upper 24 bits count changes.
The guest checks the word once per frame and retains the most recent event
until `apt` accepts it. The frame queue fills while the app is away, so the
guest pauses without building up a queue of obsolete events.

## Savestates

A savestate records the game and the renderer at the same frame boundary.
The game can leave registers unchanged across frames. Only the renderer
knows the contents of those registers because it executes the command lists.

| Part | Files | Contents |
| --- | --- | --- |
| Guest | `guest.bin`, `savedata/`, `meta.txt` | Guest memory, HLE state, scheduler, threads and save files |
| Renderer | `renderer.bin` | PICA200 registers, shaders, VRAM, linear heap, screen buffers and, in version 2, the panel images |
| Menu | `picture.ppm`, if present | A preview of the top screen |

Both Vulkan players read renderer version 1 and write version 2. Version 2
also preserves the colour attachments and pending VRAM ranges. A load needs
the same render layout, including both resolutions. Guest and renderer
version numbers are independent.

### What the guest's part stores

The [format reference](../savestate.md) covers guest versions 3 to 5.
`guest.bin` includes the following data.

- Address ranges and their permissions. The file stores writable memory
  and read-only ranges that the HLE writes, such as VRAM, shared pages and
  the HID block. It omits zero pages.
- Live kernel objects, references encoded as indices and the handle table.
- Thread records, saved registers, virtual clock and scheduler counters.
- State for GSP, APT, HID, DSP (24 voices), `fs:USER` (including open save
  files) and `y2r:u`.
- The memory shadow for resuming write tracking at the saved pair.
- The previous camera, models and bone matrices for interpolation when
  available (format 5).

The new process recreates `.text`, `.rodata` and the stubs. The guest checks
that the 64-bit FNV-1a hash of its game image matches the stored hash.

### The save point

`idle_vblank` finishes a VBlank pair and the previous frame record before
taking the new frame's input. At that point no thread holds the guest lock.
Threads are waiting, have yielded while polling or have just woken with their
results in their saved registers. On load the guest resumes at this point
and takes the saved frame's input.

### The refusal rule

If a save cannot reproduce the state, the guest refuses it and play continues.
The following conditions can cause a refusal.

- A thread's floating-point registers are still in a seccomp signal frame.
- The current frame record already contains data.
- The renderer could not supply its part.
- A kernel object has a reference that no module declared.
- The save folder contains a symlink or a special file.
  The guest skips [host entries](05-hle-kernel-and-services.md#fsuser).

The app logs the reason. The message at the bottom of the upper panel lasts
2.5 seconds and reads `Save refused. The game goes on.` or `Load refused. The game goes on.`

The load checks the magic, version, image hash, record sizes, indices and
stored addresses.

### Save and load over the boundary

The menu lists [slots](../../app/jni/state_slot.h) under `states/quick` and
`states/slot1` through `states/slot99`. The grid marks Quick with Q and each
occupied slot with a dot. Empty slots have lower contrast.
When the app completes a save or load without errors, it keeps the slot number in `<files>/last-slot`.
The number for Quick is 0. At the next start, the app selects this slot if it contains a state.
A short line in the grid identifies this slot. If the slot is empty or unknown, the app selects slot 1.
The line then identifies the last save state, if available.
The slot preview shows the local date and time.
The grid reads metadata for all slots and loads
only the selected preview. Saving to an empty slot needs no
confirmation. Loading or overwriting a slot requires confirmation with
**Cancel** selected by default. Quick shortcuts follow the same rules.
The app rechecks the directory identity before dispatch and closes the
menu so the guest can answer.

For both Quick and numbered slots the app and guest use the same save protocol.

1. The app sets `app_state_path` and publishes a save request in `app_state`.
2. At the next VBlank pair the guest sets `renderer_frame`, asks for the
   renderer's part through `renderer_ask` and copies its own state into memory.
3. After consuming all earlier records the app copies the renderer bytes and
   preview to a separate shared file (`--state-part-fd`) and answers through
   `renderer_done`. It accepts a shared copy only for an open save request.
   `Saving: quick` means the write is still in progress.
4. A guest thread writes the files in `<dir>.tmp`, syncs them, publishes the
   directory and syncs its parent. Only then does `guest_state` report
   `kStateSaved` and the app show `Saved: quick` or the numbered slot name.

When the app dispatches a save as it resumes from the pause for the preview,
it keeps audio paused until the first guest frame after the renderer's answer.
That frame confirms both copies have finished. The [audio recovery rules](07-audio.md#resuming-after-save-state)
also release the pause on refusal, a blocked audio writer or a 500 ms limit.
A request waiting behind a disk write does not extend the pause.

Play resumes during the background write. Quitting [waits for the writer](#quitting-during-a-save).
If the app cannot create the shared file, the guest supplies a directory
for the renderer and saves synchronously.

One further request can wait during the write. The render thread keeps the action, slot,
checked directory and picture together for the menu and mapped shortcuts. A second save to
the same slot is refused. A confirmed load of that slot waits for the new state and is
cancelled if the write fails. The app reports further requests as busy and logs any
waiting request it cancels when the run ends.

The [state writer](../../runtime/hle/state.cpp) exchanges the temporary
directory with an existing slot using `renameat2` and `RENAME_EXCHANGE`
where supported. Otherwise it moves the old slot to `<dir>.old` first.
An interruption between renames can leave the primary name missing.
If the primary name is missing, the menu reads the date and optional picture
from a backup with a regular `OOT3DSST` marker. It sends the primary name after any pending save
finishes, so only the guest restores the backup during play. After the guest exits, the app itself
restores a quick state on request before opening `renderer.bin`.

A load starts a fresh guest process.

1. The app process asks for a load.
2. The guest checks the records, pages and live save files against the requirements of a fresh
   guest. It asks the app to check `renderer.bin` against the saved frame. Either side can
   refuse the load and keep playing.
3. After both checks succeed the guest answers `kStateLoading` and ends with exit code 7.
4. The app opens the renderer session from `renderer.bin` and makes a new boundary file whose
   `first_frame` is the state's frame.
5. It starts a new guest process with `--state-load <dir> --state-saves live`.

`--state-saves live` leaves the player's save data in place. Each save file
that was open at the save point must still exist as a regular file and be at
least as large as it was when the guest saved the state.

## Getting the game onto the device

The [release packages](../../README.md#select-your-download) contain no
game data. The importer takes a decrypted `.cci` or `.3ds` card dump and
checks the product code and executable against the supported builds.
The two platforms differ in where they read RomFS during play.

| System | Package | Executable | RomFS source |
| --- | --- | --- | --- |
| BananaOS | `Okarina.sh` | `/data/okarina/<build>/code.elf` | A byte range in the original card dump |
| Android | `Okarina.apk` | Private game directory for the selected volume | An imported file on that volume |

### The rule on keys

The importer has no game decryption keys. `romtool verif` checks the exheader,
superblocks, files and hash tree of the player's decrypted dump. It refuses an
encrypted dump by name. The importer decompresses `.code` and writes `code.elf`
(see [The 3DS](02-3ds-hardware.md)). APK signing is separate.

### Launcher screens

The [software renderer](../../app/linux/launcher.cpp) draws both screens
on Android and BananaOS. The host build converts the website's Cinzel
wordmark and Geist letters into alpha masks. The installer can draw them
before it unpacks the game or starts Vulkan. The upper screen uses the
flight paths from the website to light the wordmark. The lower screen
shows Play, Continue (if available), Options and Exit.
Android uses the same row positions for touch input and text.

The top screen shows the free space on the selected volume in GiB, if available.
If less than 1 GiB is available, the unit is MiB.
The launcher and the in-game menu use local time (`HH:MM`).
Dates use `YYYY-MM-DD` in English, `DD.MM.YYYY` in German and `DD/MM/YYYY` in French, Spanish and Italian.

The start screen, **Options** and the in-game menu use the same [clock and battery data](../../app/jni/panel_status.h).
If the battery level is available, the display shows the percentage.
The value is red from 0% to 9% and orange from 10% to 19%.
At 20% or more, the display uses the accent color during charging.

In **Options**, lines identify groups of related actions.
**Check for updates** is below **Check installation**.
On BananaOS, **Uninstall** is the only row in the group above **Back**.
A tab before an action label starts a group. A tab after the label adds a second line to the same touch target.
For a destructive confirmation, the launcher puts two tabs before the second of two actions.
The initial selection is the safe action. Only the selected destructive action is red.

A triangle on the left side of the selected row points to the text.
When the selection changes, the triangle moves to the selected row in 100 ms.
D-pad Up and Down move the selection between rows. Up on the top row
selects the bottom row. Down on the bottom row selects the top row.
A confirms the selection. On Android, you can also tap the row.
In lists with five or more rows, hold **Up** or **Down** to move through the list.
Arrows identify the values for **Game**, **Language** and **Automatic start**.
**Left** selects the previous value. **Right** and **A** select the next value.
The **Language** row shows the name of the selected language.

To go back to the previous menu, press B or select **Back** and press A.
The triangle points to the row you selected.
On the start screen, B or **Exit** closes the launcher.

For **Last save**, the launcher compares file modification times in the
[savedata folder](#where-saves-live) for the selected Android volume
or BananaOS build. It uses only `saveNN.bin` files that contain data.
It does not use save state timestamps.

The start screen opens with **Play** selected. **Automatic start** is off by default.
If it is on, a thin line shows the two-second countdown.
**SELECT** pauses the countdown without a change of selection.
**Up** and **Down** also pause the countdown. **Back** is the last row in **Options**.
**Options** has no **Play** or **Continue** row. Go back to the start screen to start the game.
Automatic start stays paused. On BananaOS, the start screen uses the game selected in **Options**.
On Android, going back cancels the selection of a replacement ROM.

If the launcher finds a slot directory, it shows **Continue**.
The launcher examines **Quick** and slots **1 to 99** for `guest.bin` and `renderer.bin`.
The start screen shows the last slot with the two files, if available.
The launcher uses the modification time of the slot directory for the date and time.
When the triangle points to **Continue**, the launcher shows the picture from `picture.ppm` on the right side of the row, if available.

On BananaOS, **Continue** shows the confirmation screen with the slot from `--check-state preview`.
This command uses only file metadata. With **Back**, the player can cancel before the game file and save state checks.
If the player selects **Continue** again, the launcher examines the game file and then the [save state](../../app/jni/resume.h).
If the state is not compatible, the launcher shows the last compatible state, if available.
To load this state, the player must select **Continue** again.

On Android, the launcher finds the last compatible state before it shows the confirmation screen.
After confirmation, it examines the same state again. Android uses the installed game files without the source ROM.

Each launcher uses the guest for the device and the selected display resolution for the compatibility check.
If the state changes during confirmation or no compatible state is available, the player can select **Play** or **Back**.
See [Save states](../savestate.md#in-the-app-appjniappcpp-appjnimenuh).

Android keeps the **Automatic start** setting in the `autostart`
preference. BananaOS uses `launcher-autostart`.
With **Off**, the launcher waits for input and does not start the
automatic update check.

On Android and BananaOS, Okarina searches GitHub for stable releases only.
The launchers ignore drafts and pre-releases. They compare the numbers in
each tag and select the highest version with a package for the device.
The launcher shows an update only for a higher version.

The launcher shows the step number and instructions in the selected language.

| Step | BananaOS | Android |
| --- | --- | --- |
| Package check | 1/5 | None |
| Game check | 2/5 | 1/4 |
| Installation | 3/5 | 2/4 |
| Vulkan graphics | 4/5 | 3/4 |
| Game start | 5/5 | 4/4 |

At each step, the top screen shows the animated Okarina logo, the handheld
model, the version and the step number. The task and the progress bar
stay in the same position on the bottom screen. The launcher shows a
percentage only if the total for the task is available. If the total
is unknown, part of the bar moves.
On Android, the bottom screen also shows **Cancel** during the game check
and the storage location during installation.

On exFAT cards, the BananaOS launcher does the game file check at each start.
The game reads RomFS from the source ROM. On exFAT, the file metadata can stay the same after a change to the file.
At each start, the renderer uses the available [shader and driver caches](12-vulkan.md#separate-the-caches)
to prepare Vulkan pipelines for the new process.

### BananaOS installation

Both the dump and `Okarina.sh` stay in `BANANA/roms/3ds` on the card.
The [shelf script](../../tools/linux/banana/Okarina.sh) checks the
unpacked package size plus a 192 MiB reserve for the ELF, filesystem
overhead and caches.

1. The shelf script checks for a complete installation of its version under
   `/data/okarina`. If necessary it checks and unpacks its payload in a staging
   directory. It identifies game candidates by header. A on **Game**
   selects the next file.
2. On **Install & Play**, [`okarina-import prepare`](../../app/linux/import_cache.cpp) checks the dump and creates
   `/data/okarina/<build>/code.elf`. It can reuse this import when the dump's
   size and modification time and the ELF's size and digest match the stamp.
   It returns the RomFS offset and length in the original dump.
3. The script publishes the package files and then `VERSION`. An interrupted
   installation with no valid marker triggers another install on the next
   start. `run.sh` supplies the build directory and RomFS range to the Vulkan
   launcher. The game reads RomFS from the dump as needed.

After a successful import, the script checks for a shelf picture on each
game start. If neither `media/box/Okarina.png` nor `media/box/Okarina.jpg`
exists beside `Okarina.sh`, it reads the large ExeFS icon from the selected
dump and enlarges it with a Mitchell filter.
The launcher tints the light grey background gold from each side of the icon.
It keeps the original shading and stops at the shield.
A 40-pixel white border surrounds the 432 × 432 gold image.
The script also writes the same image to `media/label/Okarina.png` if
there is no PNG or JPG label. BananaOS 0.8.1 uses this label directly
and thus keeps the white border on the cartridge.
The picture uses the script name without
the extension. A missing icon or a write error does not block play.

The script keeps the selected file name in `launcher-game`.
If **Automatic start** is on and the installed game is available,
the launcher starts the countdown.
**Play** starts the game immediately. **Exit** on the start screen goes
to the shelf. In **Options**, **Language** changes the language of the launcher
and the [in-game menu](#the-menu).
The **Uninstall** prompt starts on **Back**. To remove the installed
program and launcher preferences, select **Uninstall** again and press A.
The build directories and saves remain. Removing the shelf entry also
requires deleting `Okarina.sh`.

### BananaOS launcher updates

For a [manual update](../../README.md#update-on-bananaos), replace `Okarina.sh` on the card.
Make sure that **Replace version** shows the correct versions.
Select **Install & Play**.

The [updater](../../tools/linux/banana/update.py) checks for
releases in the background during automatic start. Only a complete result
at the end of the countdown can interrupt play. Initial setup and developer
launches skip the check. **Check for updates** in **Options** starts
the check in the foreground.

It gets the size and SHA-256 digest from the release API
over HTTPS. There is no separate publisher signature.

The check requires a single uploaded `Okarina.sh` asset of at most 128 MiB
with a SHA-256 digest. Before download the launcher requires free space for
both scripts plus 256 MiB. The helper downloads beside the shelf entry, checks
the size, digest and version header, backs up the old script as `Okarina.sh.bak`
and replaces it by rename.
The new script runs its normal `--install-only` path before restart. If that
fails, the old script is restored and run in the same mode to repair any
partial installation. Both installations publish `VERSION` last.

### Standalone Android launcher

The standalone APK includes an [adaptive icon](../../app/ui/launcher/mipmap-anydpi-v26/ic_launcher.xml)
that shows a blue shield with a silver rim on a black background.
The vector artwork uses no ROM data.
The separate APK builder template keeps its replaceable PNG.

The [Activity](../../app/src/dev/okarina/app/Main.java) requests storage
access and resolves the shared folder name before the launcher scans
`Okarina-RGDS`. From API level 30, the [volume picker](../../app/src/dev/okarina/app/Volume.java)
can also select a mounted, writable removable volume. It stores only the
volume ID. In the picker, A on **Storage** selects the next volume.
**Confirm** saves the selection. If the volume is missing, the app returns
to the picker before creating any directories. Changing volumes leaves
each volume's saves in place.

While waiting for a ROM, the launcher scans again on resume. **Search again**
starts a scan when a USB transfer leaves the app in the foreground.

The picker reads usable space from the private files directory and the
mounted card. The import checks the staging directories again after clearing
unfinished files. The 510 MB budget covers a new import alongside any existing
game. For SD installs it is split into 500 MB for RomFS and 10 MB internally
for the executable and stamp. This excludes the original ROM and later
graphics caches. Low space does not prevent selecting an installed game.

**Choose ROM** uses `ACTION_OPEN_DOCUMENT` for local files. The Android
file picker selects the source. It does not change the installation location.
[`RomSource`](../../app/src/dev/okarina/app/RomSource.java) opens the
document in read-only mode for the header check and again for the import.
On RG DS, Android rejected `open` on the `/proc/self/fd` path with
`EACCES`. [`PinnedRom`](../../romtool/src/romsource.h) uses `F_DUPFD_CLOEXEC`
to get a copy of the file descriptor and `fstat` to find changes to the
file during import. The importer reads the ROM without a temporary copy.
The launcher compares the file metadata before and after the header check
and again before and after the import. It uses the device ID, inode number,
size, modification time and status change time from `fstat`.
If the name or one of these values changes, select **Choose ROM** again.
If the provider supplies only a stream, the player can copy the ROM to
`Okarina-RGDS` and use **Search again**.
**Choose ROM** always keeps the source file.

If the selected volume contains an installed game, **Install & Play** shows
a prompt with **Cancel** selected. The player must tap **Replace & Play**
or select it and press **A** again.

If a replacement stops before publication, the launcher removes the temporary files from `game.next`.
On an SD card, it also removes the temporary files from the game directory that is not active.
It keeps the empty `game.next` directory until it completes the [installation check](#installation-checks-and-repairs) with no errors.
If Android stops the app during the check, the launcher does the check again at the next start.
The launcher shows **Play** only if it finds no errors in the previous installation.
The countdown does not start. Without `game.next`, the launcher uses the installation stamp.

Each volume has a separate installation. Internal storage keeps the original
private `files/game` layout. For a card, the private runtime directory is
`files/card-<volume ID>`. It holds the executable, stamp, settings and caches.
The ROM file name and region in `game.next/source` move with the executable.
The importer writes RomFS directly to the matching Android app directory
on the card, in the inactive one of `game-0` and `game-1`. No full internal
copy is needed. A private symbolic link at `game.next/romfs.bin` points to
that file. Before stamping, the app checks its length against the import
result. [`GameStore`](../../app/src/dev/okarina/app/GameStore.java) publishes the link and executable together by renaming
`game.next` to `game` after moving the previous game aside. Recovery restores
the old directory if publication was interrupted. Only after publication
does it remove the previous data. A launch checks that the link targets one
of the two slots on the selected card. Uninstalling removes app data, while
shared saves stay intact.

#### Source file removal after a folder import

Only **Install & Play** and **Replace & Play** can show **Delete ROM...**.
During a repair, the launcher keeps the source ROM.

Before native import, the import thread records the file identity, size,
modification time and SHA-256 digest in memory. It reads the whole source
because the native checks cover only selected regions. Only a successful
publication offers removal.
**Keep and play** keeps the ROM. **Delete ROM...** opens a prompt.
The prompt selects **Back** on the same row as **Delete ROM...**.
**Delete and play** deletes the source ROM. Before deletion the app checks
storage access, the selected volume, the installed game stamp and the original
file attributes again. A worker reads the whole source again and compares
the digest, then rechecks the file identity, size and modification time.
Where the file system exposes Unix change time, the worker also checks
that it stayed constant during each read. A read failure or interruption
keeps the source. A missing file key or a
symbolic link skips the offer. No delete request survives a restart.

### Installation checks and repairs

On BananaOS, [**Check installation**](../../tools/linux/banana/check.py)
compares the app files with the files in `Okarina.sh` after a SHA-256
check of the package.
The launcher compares `code.elf` and `rom.txt` with a new import of the
selected ROM. Before a repair, it makes a backup of the files it must
replace. After the repair, it compares the SHA-256 values again.

On Android, [`Installation`](../../app/src/dev/okarina/app/Installation.java)
compares the size and CRC-32 of each file in the APK with its ZIP entry.
It does the same check for the three installed native libraries.
The SHA-256 values of `code.elf` and `romfs.bin` must
agree with the values for the same game version. During a repair, the
app does this check in `game.next` before it replaces the previous
installation. If the repair stops, the app does the usual start checks
on the previous installation.

On Android and BananaOS, **Reset graphics cache** removes `vulkan.bin`,
`vulkan-driver.bin` and their `.bin.tmp` files for the selected
installation. On BananaOS, it also removes `mesa-cache`.

### Where saves live

On Android the selected volume holds `Okarina-RGDS/saves/savedata/` and
`Okarina-RGDS/states/`. The in-game menu saves PNG files in `Okarina-RGDS/screenshots/`
on the same volume. Android scans each completed file for the gallery.
The launcher copies earlier screenshots from the private directory for that volume.
It marks each exported file in private storage and keeps the original.
The internal volume starts at `/storage/emulated/0/`.
An uninstall preserves these shared directories. Reinstalling with another
signing key can still recover them once the app has access. Other apps with
all files access can change these files, so private directory checks such as
mode 0700 and ownership cannot apply here.

An uninstall removes private recordings, caches and imported game files.
[SharedFolder](../../app/src/dev/okarina/app/SharedFolder.java) handles migration from the old `OoT3D-Native/` folder.

On BananaOS, `/data/okarina/<build>/` holds `save/savedata/`, `states/`,
`settings.txt`, shader caches and recordings. The launcher leaves this data
in place during an update or uninstall.

The two launchers use [the same code](../../app/jni/progress.h) for backups.
Each location has a directory for backups of in-game saves (`backups/saves`) and one for save states (`backups/states`).
Each backup contains the files in `data` and a checksum in `sha256`.
The launcher examines the source and destination again after confirmation.
It makes a temporary copy and compares the SHA-256 checksums before it replaces the destination.
Before a copy to the active game, the launcher examines each state for compatibility.
If the app stops between the two directory renames, it puts the previous directory back before the next guest start.

## Play recordings

The [app](../../app/jni/record.h) records runs that start from boot without
an input script. If it cannot prepare the recording, play can continue. The run's
`recordings/` folder keeps the latest recordings with a copy of the save
from before each run. The guest uses `--record-input <file>` to record the following data.

- changes to buttons, circle pad, touch, gyroscope turn and gravity
- HOME and SLEEP at the frame where `apt` took them
- each save file open as a replay anchor
- a GX fingerprint every 600 frames, with the cumulative command list count
  and FNV-1a hash.
