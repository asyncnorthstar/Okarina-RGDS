# Kernel calls, services and virtual time

[Porting wiki](README.md) · [Kernel and service experiments](../hle-services.md#kernel-and-service-experiments)

The 3DS game calls its kernel through `svc` instructions. A kernel call can act on a thread or forward a request to a service.
Okarina implements both interfaces inside the guest process. This technique is called high-level emulation (HLE).

```text
Game thread → rewritten call → dispatcher ──┬─ kernel handler → result registers
                                           │
                                           └─ SendSyncRequest → session handle
                                                │
                                                └─ service → reply in thread-local memory
```

The dispatcher must preserve the calling convention, the lifetime of kernel objects and the order in which threads become ready.
A plausible return value can hide a missing event or an invalid handle until a later call.
Stop on an unsupported operation and identify its arguments and call site.

## The dispatcher

The guest calls `svc_dispatch()` in [`svc.cpp`](../../runtime/hle/svc.cpp) with the registers of the calling thread in a `GuestCpu`.

1. Select the handler for the 3DS call or a private stub.
2. Record the number, name, arguments, link register and call site. With the app, the guest keeps recent calls in memory.
3. If the handler is missing, stop with `unimplemented svc`.
4. Advance the [virtual clock](#the-virtual-clock) and wake any sleepers that are due.
5. Call the handler. For `SendSyncRequest`, the handler writes the service reply on the calling thread.
6. Call `threads_preempt()`. A higher-priority thread that is now ready runs first.

The 3DS table has 128 entries. Numbers of `0x80` and above stop unless they identify one of the port's private stubs.

| Private number | Purpose |
| --- | --- |
| `0x100` | Yield in the movie thread's polling loop |
| `0x101`–`0x107` | Control the intermediate draw and the regular draw |
| `0x108` | Handle the boots on the D-pad for USA Rev 1 |

[`svc_list.inc`](../../runtime/hle/svc_list.inc) associates each known number with a name and, where available, a handler.
`SVC_TODO` retains the name for the diagnostic. A partial handler accepts only the operations and parameters it implements.

## The kernel calls of the game

The table describes Okarina's interfaces for this game.
Read the input registers before writing the result. For calls that return a result code, zero indicates success and bit 31 indicates failure.
`GetSystemTick` instead returns a 64-bit value in two registers.

| Number | Name | Input | Output | What the port does | Status |
| --- | --- | --- | --- | --- | --- |
| `0x01` | ControlMemory | `r0` operation, `r1` address, `r2` address 1, `r3` size, `r4` permission | `r1` address | Commits and frees pages of the heap and the linear heap with `mmap(MAP_FIXED)`. Other operations stop. | partial |
| `0x03` | ExitProcess | none | does not return | Prints `guest: EXIT ExitProcess` and exits with code 0. | done |
| `0x08` | CreateThread | `r0` priority, `r1` entry, `r2` argument, `r3` stack top, `r4` processor | `r1` thread handle | Starts a Linux thread. Processor −2, 0 and 1, priorities 0x18 to 0x3F, at most 16 threads. A stack top in read-only memory stops. | partial |
| `0x09` | ExitThread | none | does not return | Ends the thread. A thread that still holds a mutex stops. | partial |
| `0x0A` | SleepThread | `r0`, `r1` nanoseconds | none | Sleeps on the virtual clock. A time of 0 or less yields. | partial |
| `0x14` | ReleaseMutex | `r0` mutex | none | Releases one lock of the caller. The last release wakes a waiter. A mutex that the caller does not hold stops. | partial |
| `0x17` | CreateEvent | `r1` reset type | `r1` event | ONESHOT and STICKY events. PULSE stops; the game never asks for it. | partial |
| `0x18` | SignalEvent | `r0` event | none | Signals the event and wakes its waiters. | done |
| `0x19` | ClearEvent | `r0` event | none | Clears the event. | done |
| `0x1F` | MapMemoryBlock | `r0` block, `r1` address, `r2`, `r3` permissions | none | Maps a block that `gsp::Gpu` or `hid:USER` gave out, once, page-aligned in `0x10000000`–`0x14000000`. | partial |
| `0x20` | UnmapMemoryBlock | `r0` block, `r1` address | none | No handler. The process stops. | todo |
| `0x21` | CreateAddressArbiter | none | `r1` arbiter | Makes an arbiter object. | done |
| `0x22` | ArbitrateAddress | `r0` arbiter, `r1` address, `r2` type, `r3` value, `r4`, `r5` timeout | none | Types 0 (signal), 1 (wait if less than) and 2 (decrement and wait if less than). The timeout types stop. | partial |
| `0x23` | CloseHandle | `r0` handle | none | Closes the handle. The last handle of a thread that has not ended stops. | partial |
| `0x25` | WaitSynchronizationN | `r0` timeout low, `r1` handle array, `r2` count, `r3` wait-all, `r4` timeout high | `r1` index | Waits on events, threads, semaphores, mutexes and the current-thread alias. Any-of only. Timeouts on the virtual clock. | partial |
| `0x27` | DuplicateHandle | `r1` handle | `r1` new handle | Any open handle and the current thread. The current process stops. | partial |
| `0x28` | GetSystemTick | none | `r0` low, `r1` high | Returns the virtual clock, never the real time. No result code. | done |
| `0x2D` | ConnectToPort | `r1` port name | `r1` session | Only the ports `srv:` and `err:f`. | partial |
| `0x32` | SendSyncRequest | `r0` session | reply in the request buffer | Sends the request to the service of the session. | partial |
| `0x35` | GetProcessId | `r1` process | `r1` process id | The current process only. Only the `err:f` report uses the value. | partial |
| `0x38` | GetResourceLimit | `r1` process | `r1` resource limit | The current process only. | partial |
| `0x3A` | GetResourceLimitCurrentValues | `r0` output array, `r1` resource limit, `r2` name array, `r3` count | values in the array | Only name 1, the committed memory. | partial |
| `0x3C` | Break | `r0` reason | unknown | No handler. The process stops. | todo |

A missing creation call does not imply a missing object.
For example, the game obtains a mutex from `APT:U` through `GetLockHandle` and releases it with `ReleaseMutex`.
It can also wait for one object through `WaitSynchronizationN`.

## Handles and kernel objects

The game names kernel objects with 32-bit handles. One table in `runtime/hle/handles.cpp` maps
each handle to a `KObject`.

| Item | Value |
| --- | --- |
| Object kinds | address arbiter, event, mutex, thread, session, memory block, resource limit, semaphore |
| Handle slots | 1024 (`kHandleSlots`) |
| Handle value 0 | never given out |
| Current-thread alias | `0xFFFF8000` |
| Current-process alias | `0xFFFF8001` |
| Result for a handle that is not open or of the wrong kind | `0xD8E007F7` |

The game passes exactly the two aliases: `GetResourceLimit` gets `0xFFFF8001`, and
`DuplicateHandle` gets `0xFFFF8000`.

Each object counts its references: open handles, threads that wait on it, and the thread itself
until it ends. The object is deleted when the count reaches zero. A service keeps its own
reference to the objects it signals later. For example, `gsp::Gpu` keeps the relay event, and
`APT:U` keeps the lock and its two events. So these objects stay alive when the game closes its
handles.

All live objects are on one list, oldest first. A savestate counts every reference against its
holder and refuses to save if a count does not match.

## Guest pointers

Many kernel calls and service requests carry pointers into game memory. A handler never reads or
writes through such a pointer before it checks it.

| Function | Returns true when | Use |
| --- | --- | --- |
| `guest_range_ok(addr, len)` | the whole range lies in one range that the guest process mapped for the game | before any read |
| `guest_range_writable(addr, len)` | the whole range lies in one range that the game may write | before any write, after `guest_range_ok` |
| `guest_range_add(addr, len, writable)` | (registers a range) | each time the HLE maps memory for the game |

If an address check fails, follow the error contract of the specific call.
Reject unsupported requests before dereferencing any buffer or changing the object.
Check both permission and bounds. A mapped page can be read-only.

The `writable` argument of `guest_range_add` is the protection that the game will have, not the
protection during set-up. The loader maps the code read-write for the patcher but registers it as
read-only. The stub area is never registered, so no game pointer into it is accepted. The checks
compare in a way that cannot overflow at the top of the 32-bit range.

## Threads

The thread model is fixed in `runtime/hle/threads.cpp`. Its rules come from the 3DS documentation
of the scheduler of the application core. The scheduler always runs the highest-priority ready
thread and never divides time between threads. It interrupts a thread only when a higher-priority
thread becomes ready. The game code is written against these rules.

| Rule | In the port |
| --- | --- |
| One Linux thread per game thread | Each has its own `g_cpu`, its own thread-local block, its own handler stack and a 64 KiB signal stack. |
| One game thread runs at a time | The guest lock. A thread holds it while it runs game code or a handler. |
| The lock changes owner only inside a kernel call | When the owner waits, sleeps or ends, or when it made a higher-priority thread ready. |
| Priority | A lower number is a higher priority. Applications use 0x18 to 0x3F. The main thread starts at 0x30. |
| Choice of the next owner | The ready thread with the lowest priority number; with equal priority, the one that became ready first. |
| Hand-over | When a handler makes a higher-priority thread ready (an event signal, a mutex release), the caller gives the lock to it before it returns to the game. |
| Maximum | 16 threads, the main thread included, one thread-local block each. |
| Processor 1 | The sound thread of the game is made on processor 1, a helper on processor 0. Both run under the same guest lock as all others. |

The 3DS can run the sound thread on its second core. The guest serializes it with the other game threads.
This makes the order of guest memory operations explicit. It also lets a slow file read delay the mixer.

Each thread waits on a separate condition variable. The scheduler selects the new owner and signals only that thread.

A thread that gives the lock away inside a kernel call keeps its continuation as data, not on its
stack. Its `GuestCpu` holds the registers that the game will get back. The thread that ends the
wait (a signal, a timeout, an arbiter release) writes the result registers there. A savestate can
therefore store a waiting thread, and a load can continue it on a new Linux thread.

The continuation kinds are: not yet started, waiting (`WaitSynchronizationN`), waiting on an
arbiter, sleeping, ready but preempted, and parked in a poll yield.

A 3DS interrupt can preempt a running thread. The guest scheduler changes threads at calls.
A game thread that polls without making a call can prevent the next event.

The poll yield (see [Title patches](04-native-execution.md#title-patches)) adds one more state. A
thread that calls it is parked: it is not ready until the next idle event. While only parked
threads remain, the clock moves to the next VBlank, audio frame or wake time, and the parked
threads become ready again after that. If no such event can come, a parked thread continues with
the clock unchanged.

## The virtual clock

The virtual clock counts 268,111,856 ARM11 ticks per second. It starts at zero for a new game process.
A savestate load restores the saved tick count. `GetSystemTick` returns
it. The shared page holds a date and time that the game computes from the same clock.

Two operations advance the virtual clock.

1. **At each kernel call.** `svc_dispatch` adds 268 ticks, about 1 µs, before the handler runs. Due sleepers wake.
2. **At idle.** When no thread can run, the scheduler handles pending GX completions first.
   Otherwise it advances to the earliest event in the list and checks again.
   - the next VBlank grid point;
   - the next audio frame;
   - the earliest wake time of a sleeping thread or of a wait with a timeout.

Elapsed time on the handheld does not advance this clock.

| Event | Grid | Formula for event k |
| --- | --- | --- |
| VBlank pair | 60 a second, from tick 0 | tick `ceil(k × 268 111 856 / 60)` |
| Audio frame | 204.55 a second (160 samples at 32728 Hz), from tick 0 | tick `ceil(k × 268 111 856 × 160 / 32728)`, about 1 310 740 ticks apart |

At a VBlank pair, `gsp::Gpu` queues the VBlank interrupts of the top screen (PDC0) and the bottom
screen (PDC1) and signals the relay event of the game. HID writes the input of that frame. Each
VBlank pair counts as one frame for `--frames`.

At an audio frame, the DSP code mixes one block of 160 samples and signals the event that the game
registered. The audio frames start when the game starts the DSP and stop while the DSP sleeps.

While VBlank delivery is active, a jump to a wake time cannot skip a VBlank pair.
If the clock passes a grid point during kernel calls, the scheduler delivers that pair at the next idle.
Without a relay event, or when the game requests `skip PDC`, the clock can pass grid points without delivery.

For events at the same tick, the guest assumes this order.

1. Pending GX completions
2. VBlank
3. Wake time or timeout
4. Audio frame

A different order can change which event satisfies a wait. The [scheduler](../../runtime/hle/threads.cpp)
defines this order for the port. The hardware documentation does not resolve every tie.

If no thread can run and no event can wake one, the run stops with
`guest: STOP no guest thread can run: every one is waiting or has ended`. A loop that makes no calls can also hang without a STOP line.
See the [movie thread](04-native-execution.md#poll-yield).

### Why a virtual clock

A fixed guest clock lets us compare calls and frame records from runs with the same image, input and options.
The display, input arrival times and decisions to skip an intermediate picture can still differ in live play.
A host comparison must control those inputs.

If the clock advanced only when the game read it, a thread waiting for a sleeper could loop forever.
If it followed the host clock, a slow driver call could change a guest timeout.
Advancing at calls and idle events keeps the guest's time base independent of the host.

### Real time

In live play, the app reads audio and frame records. If the audio ring reaches the current target,
the guest waits before it writes the next block. The ring holds 32 blocks. Its default target is eight.
The BananaOS launcher sets 22. [Sound](07-audio.md) lists the Android settings and the temporary target after a pause.

A timed-out audio write increments `audio_timeouts`. The guest drops new blocks until the reader advances.
Frame slots can also delay the guest. The [interpolation checks](04-native-execution.md#picture-in-between-lever)
use queue depth, render time and audio reserve. None of these waits adds wall time to the virtual clock.
A host run without a boundary has no app to wait for.

## Services

The game opens a session before it sends service requests. It connects to the port `srv:` with `ConnectToPort` and
asks `srv:` for a service by name with the `GetServiceHandle` request. Then it sends requests on
the session that it got back with `SendSyncRequest`.

A request travels in the thread-local block of the calling thread, at `+0x80`. The first word is
the header: the command number and the sizes of the parameters. The handler reads the request and
writes the reply into the same place. `svc_send_sync_request()` in `runtime/hle/svc_ipc.cpp`
selects the service by the session. Each service answers its commands in its own
`runtime/hle/ipc_*.cpp` file. An unknown command stops with `guest: STOP service <name> command 0x…`.

The following handlers implement the subset required by the game. Select a service to find its implementation.

| Service | File | What the game uses it for | Status |
| --- | --- | --- | --- |
| `srv:` | [`ipc_srv.cpp`](../../runtime/hle/ipc_srv.cpp) | RegisterClient, EnableNotification, GetServiceHandle | partial |
| `err:f` | [`ipc_err.cpp`](../../runtime/hle/ipc_err.cpp) | The report of a fatal error | partial |
| `APT:U` | [`ipc_apt.cpp`](../../runtime/hle/ipc_apt.cpp) | Start-up, the APT lock, HOME and sleep | partial |
| `fs:USER` | [`ipc_fs.cpp`](../../runtime/hle/ipc_fs.cpp) | RomFS and save data | partial |
| `gsp::Gpu` | [`ipc_gsp.cpp`](../../runtime/hle/ipc_gsp.cpp) | GX commands, VBlank interrupts, VRAM | partial |
| `dsp::DSP` | [`ipc_dsp.cpp`](../../runtime/hle/ipc_dsp.cpp) | Sound | partial |
| `cfg:u` | [`ipc_cfg.cpp`](../../runtime/hle/ipc_cfg.cpp) | Console settings and region | partial |
| `hid:USER` | [`ipc_hid.cpp`](../../runtime/hle/ipc_hid.cpp) | Buttons, circle pad, touch, accelerometer, gyroscope | partial |
| `ndm:u` | [`ipc_ndm.cpp`](../../runtime/hle/ipc_ndm.cpp) | Suspends network daemons | partial |
| `y2r:u` | [`ipc_y2r.cpp`](../../runtime/hle/ipc_y2r.cpp) | YUV to RGB conversion of movie frames | partial |

### srv:

The service manager. It answers RegisterClient and EnableNotification, and gives out a session
for each service in the table above. A name that is not in the table stops with
`GetServiceHandle '<name>'`.

### err:f

The error display port. The game connects to it with `ConnectToPort`, not through `srv:`, and
only when it reports a fatal error. It sends one `Throw` request with an error type, the failed
result and the address of the caller. On a 3DS the error screen then appears and the game does not
continue. In the port, `Throw` is a STOP line with the reported type, result and address.

### APT:U

The applet manager. At start-up the game asks for the APT lock (a mutex) and two events, and it
receives a start parameter. The lock starts free, because no other applet exists in the port.

APT also carries HOME and sleep. The app process can send HOME and SLEEP over the boundary. APT gives the game the matching notification, and the game answers it. When the
game jumps to the Home Menu, the port has no Home Menu to show, so APT wakes the game again at
once.

### fs:USER

The file service. It has two archives.

**RomFS.** The guest receives a file range (`--romfs <file>:<offset>:<size>`).
BananaOS uses the RomFS range in the original card image. The Android importer copies that range to `romfs.bin`.
A game read uses `pread` on the range after the guest checks the destination buffer.
The guest reads individual files without unpacking the directory tree.

A long synchronous read can delay other guest threads. Okarina brings two frequently used actor archives into the OS page cache before play.
The reads use a temporary buffer. The kernel can reclaim the pages when memory is scarce.
A fresh start also requests read-ahead for the sound archive. Loading a state skips that hint.
[The file service](../../runtime/hle/ipc_fs.cpp) keeps the normal read path available if the data is absent or the hint has no effect.

**Save data.** Each guest file has a host file under the directory that `--save-dir` names.
The working directory is separate from the last committed copy. The game sees its own writes immediately.

A read starting at or before the end of a save file returns the available bytes and their count.
The rest of the destination buffer stays unchanged. RomFS reads must fit in the image.

A [live load](08-boundary-and-app.md#savestates) can restore an erase prompt
for a version of `saveNN.bin` that has already gone. The guest compares the
snapshot with the live file. If it is missing or different, the first erase
of the old version completes without changing the live archive. Opening
the slot again selects the current version. An unrelated delete of a
missing file still stops. The [live-load test](../../tests/guest/state_live.sh)
checks a missing file, a replacement of the same size and the original file.
The slot number also covers the uppercase spelling retained by exFAT.
If the player saves again before confirming, the [FSSTALE record](../savestate.md)
keeps the protection across further loads, even when the new snapshot
already contains the replacement or has no file for that slot.

An in-game save can contain several files. The guest must recover a complete version if the process stops between writes.

1. On the first change, copy `savedata/` to `savedata.work`. Direct further reads and changes to this working copy.
2. On `ControlArchive` action 0, copy the working files into a memory job. A helper thread processes jobs in order.
3. Before replacing files, make the previous version durable as `savedata.undo`.
4. Write and synchronize the new files. Rename the undo directory out of the way to commit the change.
5. On the next start, restore any remaining `savedata.undo` and discard the incomplete working copy.

Subdirectories and regular files with names that OpenFile cannot use
(including hidden files and desktop duplicates with spaces) belong to the host.
Files above the 1 MiB SetSize limit also belong to the host unless their name
matches `saveNN.bin` or `system.dat`. The guest leaves these host entries
out of the working copy, undo copy and savestates. In a directory with these entries,
recovery restores the game files in place. It keeps the undo copy until the restored
files and directory are durable. The [interruption test](../../tests/guest/save_kill.sh)
checks a hidden file, a nonempty backup directory, a desktop duplicate and
an oversized archive.

The game can receive a reply before the helper finishes. An interruption can lose the newest commit.
The guest waits for pending writes before making a savestate and during shutdown.
A failed commit or an archive closed with uncommitted changes stops the run by name.

### gsp::Gpu

The graphics service. The game gets the rendering rights and registers its interrupt relay event
and a shared memory block at `0x10000000`. It puts GX commands into a queue in that block.
[The GSP handler](../../runtime/hle/ipc_gsp.cpp) processes each entry.
The interrupts describe the guest's progress. They do not measure Vulkan completion.

| GX command | Work in the guest | Interrupt |
| --- | --- | --- |
| 0 RequestDMA | Copy the requested bytes into VRAM and record the changed range. | Queued DMA |
| 1 ProcessCommandList | Check rights, address, size and flags. Record the list for the renderer to decode. | Immediate P3D |
| 2 MemoryFill | Stop by name. | None |
| 3 DisplayTransfer | Check the transfer and capture the framebuffer information. | Queued PPF |
| 4 TextureCopy | Check the contiguous or strided copy and capture the framebuffer information. The renderer copies the data. | Queued PPF |
| 5 FlushCacheRegions | Record each memory range. | None |

VRAM is mapped at `0x1F000000`, zero-filled and read-only for the game, as the extended header of
the game asks. During RequestDMA the guest lock excludes game code.
Temporarily enable writes only on the destination pages.
Round the start down to a host page boundary and include the leading
bytes in the length. Restore read-only access before recording the bytes
and queuing the completion interrupt. The copy still uses the original
addresses and length, including for overlapping VRAM ranges.
The guest process draws nothing: it hands each frame record to the app. [Graphics](06-graphics.md)
explains the drawing.

For HOME, GSP also answers ReleaseRight, SaveVramSysArea, RestoreVramSysArea and
ImportDisplayCaptureInfo.

### dsp::DSP

The sound service. The DSP firmware never runs. Our C++ code in the guest process does its work
on the DSP memory once per audio frame: the voices, the filters and the mixer. The game's sound
thread waits for the DSP event every audio frame. [Sound](07-audio.md) explains it.

### cfg:u

The game reads three configuration blocks and the console region. Block `0x00070001` returns 1 for stereo sound.
Block `0x00050005` returns the eight fixed values for the stereo display.
The [title table](../../runtime/guest/title.cpp) supplies the other two answers.

| Image | `SecureInfoGetRegion` | Language block `0x000A0002` | Default |
| --- | --- | --- | --- |
| USA Rev 1 | 1 | English 1, French 2, Spanish 5 | English |
| EUR | 2 | English 1, French 2, German 3, Italian 4, Spanish 5 | English |
| JPN | 0 | Japanese 0 | Japanese |

If the requested language is unavailable, the guest uses the default for that build.
If the image has no title entry, a language or region request stops with the image hash.

### hid:USER

The input service. The game gets a shared memory block of one page and five events. It maps the
block read-only. The HLE writes the block at each VBlank pair, with `mprotect` around the write:

- the buttons and the circle pad;
- the touch screen;
- the accelerometer, once the game enables it;
- the gyroscope, once the game enables it, as ring entries with the turn of the device.

The [app](08-boundary-and-app.md#input) supplies the input state. A script can supply the same fields during replay.
With no input, the circle pad is centred and no button or touch is active.
Keep periodic sensor events separate from changes in sensor values.
A thread can wait for an event even when the device is stationary or lacks the sensor.

### ndm:u

The game sends one `SuspendScheduler` request. The guest runs no network daemons.
The request returns success and changes no state. The BananaOS launcher checks for updates outside the guest.

### y2r:u

The YUV to RGB converter. The game uses it for the movie of a Sheikah stone vision and opens it
again after HOME. For each movie picture, the game sets the formats, the size (400×240), the
coefficients and the buffers, then sends StartConversion and waits for the transfer-end event.

The port converts the whole picture before it replies, then signals the event. So the game never
sees a busy converter. It supports only YUV 4:2:0 8-bit planes to 24-bit RGB in 8×8 tiles, without
rotation, with coefficient set 2. Other settings stop. The colour coefficients (ITU-R BT.601,
limited range) and the byte order are implementation assumptions.

## Adding a handler

1. Identify the call number or service command and its contract. Check the [source rules](10-method.md#the-clean-room).
2. Determine which registers or buffer fields supply inputs, outputs, handles and lengths.
3. Validate every guest range before access. Check write permission separately.
4. Implement the supported case. Preserve unrelated registers and state. Name any unsupported operation in the STOP line.
5. Register a kernel handler in [the call list](../../runtime/hle/svc_list.inc) and [the declarations](../../runtime/hle/svc_handlers.h).
   Register a service through [the service manager](../../runtime/hle/ipc_srv.cpp) and its command dispatcher.
6. Include the implementation in the guest build. Check the call, the error paths and the resulting thread state.

For example, `GetSystemTick` uses two result registers. Writing a success code to `r0` would discard the low word.

```cpp
// svc 0x28 GetSystemTick: no arguments; returns a 64-bit tick count in r0 (low) and r1 (high).
void svc_get_system_tick(GuestCpu* cpu) {
  const uint64_t ticks = threads_system_tick();
  cpu->r[0] = uint32_t(ticks);
  cpu->r[1] = uint32_t(ticks >> 32);
}
```

Set-up that must happen before the first game instruction goes into `hle_init()` in
`runtime/hle/svc.cpp`. It runs while the system pages are still writable.

See [the native entry points](04-native-execution.md#how-a-kernel-call-travels) for register preservation
and [the service reference](../hle-services.md) for call-site details.
