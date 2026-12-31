# HLE — kernel calls and services

[Experiment index](experiments/index.md) · [Technical reference](architecture/05-hle-kernel-and-services.md) · [Adding a handler](architecture/05-hle-kernel-and-services.md#adding-a-handler)

[Call sites](#the-kernel-calls-of-the-game) · [Service requests](#2-services-reached-through-connecttoport-and-sendsyncrequest) · [Experiments](#kernel-and-service-experiments) · [Loader tests](#tests-inside-the-loader)

Update the call sites and requests here when a handler changes. Run `python3 tools/hle-status.py`
for current handler status. The script reads the `SVC(...)` comments in
[`svc_list.inc`](../runtime/hle/svc_list.inc) and the `// HLE-STATUS [<service>] <status>: <limits>`
lines in `runtime/hle/ipc_*.cpp`. The [documentation tests](../tests/docs/run.sh) check these lines.

A `todo` call has no handler. A `stubbed` handler returns a fixed answer. A `partial` handler
implements the main path and stops by name on unsupported requests. The remaining status is `done`.
The historical identifier for the previous status table and its test names is `31befb3`.

## 1. Kernel calls (`svc`)

The **In** and **Out** columns show the registers the game writes before a call and reads afterwards.
**Verified** means that the instructions at the listed site confirm the register use.
For calls that return a result code in `r0`, zero means success and bit 31 indicates failure.
The names and C signatures follow the [saved 3dbrew SVC page](reference/SOURCES.md).

### The kernel calls of the game

On 2026-11-25 the USA Rev 1 image scan found 23 distinct call numbers at 326 sites in `.text`.
The **Sites** column counts 322 unconditional calls. Four more are conditional, three for
`CloseHandle` and one for `ExitProcess`. A site in the image does not prove that the game reaches it in play.
The final row covers a test-only call. See the [handler table](architecture/05-hle-kernel-and-services.md#the-kernel-calls-of-the-game)
for the implementation of each game call.

| Nr | Name | Sites | In | Out | Register evidence |
| --- | --- | --- | --- | --- | --- |
| `0x01` | ControlMemory | 1 | `r0` operation, `r1` addr0, `r2` addr1, `r3` size, `r4` permissions | `r0` result, `r1` address | verified, site `0x00301A18` |
| `0x03` | ExitProcess | 2 | none | does not return | — |
| `0x08` | CreateThread | 1 | `r0` priority (0x18–0x3F for applications, lower is higher), `r1` entry point, `r2` argument, `r3` stack top, `r4` processor id (−2 = the process's default core) | `r0` result, `r1` thread handle | verified, site `0x0042218C`; processor 1 from `0x004660A0` (the sound thread), 0 from `0x0046624C` (its helper); the same register list is stated in the reference (Multi-threading) |
| `0x09` | ExitThread | 1 | none | does not return | verified, site `0x00447F84` |
| `0x0A` | SleepThread | 14 | `r0` nanoseconds low, `r1` nanoseconds high | none | two registers verified, site `0x00208CF4` (both zero there, so which is low and which is high is from memory) |
| `0x14` | ReleaseMutex | 21 | `r0` mutex handle | `r0` result | verified, site `0x002C32BC` |
| `0x17` | CreateEvent | 1 | `r1` reset type | `r0` result, `r1` event handle | verified, site `0x0030DD68`; its seven callers pass reset type 1 (`0x002FA2C4`) or 0 (`0x004019CC`, `0x004182C8`, `0x0041832C`, `0x00418388`, `0x00497464`, `0x004974A4`), never 2 (PULSE) |
| `0x18` | SignalEvent | 11 | `r0` event handle | `r0` result | verified, site `0x002135E8` |
| `0x19` | ClearEvent | 8 | `r0` event handle | `r0` result | verified, site `0x002C34FC` |
| `0x1F` | MapMemoryBlock | 1 | `r0` block handle, `r1` address, `r2` my permissions, `r3` other permissions | `r0` result | verified, site `0x0030DD34` |
| `0x20` | UnmapMemoryBlock | 1 | `r0` block handle, `r1` address | `r0` result | `r0`/`r1` from memory; result test verified, site `0x0030E360` |
| `0x21` | CreateAddressArbiter | 1 | none | `r0` result, `r1` arbiter handle | verified, site `0x0041A4A8` |
| `0x22` | ArbitrateAddress | 48 | `r0` arbiter handle, `r1` address, `r2` type, `r3` value, `r4`/`r5` timeout ns low/high | `r0` result | `r0`, `r2`, `r3` verified, site `0x002135E0`; type 1 seen at site `0x002DF2E4`; `r1`, `r4`, `r5` from memory. Types (reference, Multi-threading): 0 signal, 1 wait-if-less-than, 2 decrement-and-wait, 3 and 4 the same with a timeout |
| `0x23` | CloseHandle | 64 | `r0` handle | `r0` result | verified, site `0x002C136C` |
| `0x25` | WaitSynchronizationN | 1 | `r0` timeout ns low, `r1` pointer to handle array, `r2` handle count, `r3` wait-all flag, `r4` timeout ns high | `r0` result, `r1` index of the handle that woke it (on a timeout `r0` = `0x09401BFE`, `r1` as passed) | verified, site `0x0030DBE0` |
| `0x27` | DuplicateHandle | 1 | `r1` original handle | `r0` result, `r1` new handle | verified, site `0x00100068` |
| `0x28` | GetSystemTick | 36 | none | `r0` ticks low, `r1` ticks high (no result code) | verified, site `0x002CE514` |
| `0x2D` | ConnectToPort | 1 | `r1` pointer to the port name (a C string) | `r0` result, `r1` session handle | verified, site `0x002FA7BC` |
| `0x32` | SendSyncRequest | 104 | `r0` session handle; the request is in the thread-local block at `+0x80` | `r0` result; the reply is in the same place | `r0` verified, site `0x002C48A4`; the `+0x80` buffer per reference (Thread Local Storage) |
| `0x35` | GetProcessId | 1 | `r1` process handle | `r0` result, `r1` process id | verified, site `0x00307950` |
| `0x38` | GetResourceLimit | 1 | `r1` process handle | `r0` result, `r1` resource-limit handle | verified, site `0x00416CB0` |
| `0x3A` | GetResourceLimitCurrentValues | 1 | `r0` pointer to the output array of 64-bit values, `r1` resource-limit handle, `r2` pointer to the array of limit names (32-bit each), `r3` count | `r0` result | verified, site `0x0041659C` |
| `0x3C` | Break | 1 | `r0` reason | unknown — a return instruction follows the call site, so do not assume it never returns | `r0` passed through unchanged, site `0x002FB92C` |
| `0x3D` | OutputDebugString | 0 in the game; used by our test programs | `r0` pointer to text, `r1` length | none | signature per reference (SVC) |

### Calls the game never makes

- **`CreateMutex` (`0x13`).** The image contains 21 sites that release a mutex and none that create one.
  The handles come from service replies. A trace shows the game waiting on the lock handle
  from `APT:U` GetLockHandle. Require evidence of a creation call before adding a handler.
- **`WaitSynchronization1` (`0x24`).** Every wait goes through a single `WaitSynchronizationN` site in a shared wrapper.
  No word at any offset in `code.elf` is an ARM `svc 0x24`. The image has no Thumb code.
  Of the three `0xDF24` halfwords, the one in `.text` is the low half of the ARM `bl` at
  `0x004810DC`. The other two are in `.data` and the symbol table. The saved SVC page gives
  only the C signature `Result WaitSynchronization1(Handle handle, s64 timeout_nanoseconds)`.
  [The test](../tests/guest/s_wait_sync1.c) expects a named STOP until a call site
  or a reference establishes which registers the call uses.

### Handle values

- The SVC reference defines `0xFFFF8001` as an alias for the current process and `0xFFFF8000`
  for the current thread. The game passes `0xFFFF8001` to `GetResourceLimit` and `0xFFFF8000`
  to `DuplicateHandle` (measured).
- The result code for a handle that is not open, or is of the wrong kind, is `0xD8E007F7`
  (reference, SVC).

## 2. Services (reached through `ConnectToPort` and `SendSyncRequest`)

Add a service to the table only when a log from a build in the tree shows the game asking for it.
The [startup trace](#first-calls-during-startup) records the first requests to `srv:`.

| Service | Requests seen and where |
| --- | --- |
| `srv:` service manager | requests `0x00010002`, `0x00020000`, `0x00050100` seen |
| `fs:USER` (RomFS + saves) | requests `0x08010002` (Initialize), `0x08030204` (OpenFileDirectly) twice, file `0x080200C2` (Read) and `0x08080000` (Close) seen; `0x080C00C2` (OpenArchive SaveData, site `0x00435D44`), `0x080E0080` (CloseArchive, site `0x004000EC`) and `0x080201C2` (OpenFile of a root file, read, not found, site `0x00400034`) seen; with `docs/input/save-files.input`: OpenFile flags 6 of `/save00.bin`-`/save02.bin`, file `0x08050080` (SetSize 0x14DC), `0x08030102` (Write, 0x14DC bytes, option 0x101), Close, `0x080D0144` (ControlArchive action 0, site `0x00435E4C`, from `0x002FC0B0`), then OpenFile flags 1 and Read of the file; from the owner's recording of the file select, `0x08040142` (DeleteFile of a save file in the open SaveData archive, wrapper `0x004001A8`): answered with result 0 for a closed, existing file; a missing or still open file stops except for [an erase repeated after a live load](architecture/05-hle-kernel-and-services.md#fsuser); the same replay with `--svc-trace` shows DeleteFile, then `0x080D0144` (commit), then CloseArchive: every change the game makes is committed before it closes the archive |
| `hid:USER` | GetServiceHandle `hid:USER` (from `0x0041B5A8`), request `0x000A0000` (GetIPCHandles, site `0x00423250`), MapMemoryBlock of its block at `0x10002000`, read-only (site `0x0030DD34`), `0x00110000` (EnableAccelerometer, site `0x004370CC`), `0x00130000` (EnableGyroscopeLow, site `0x004232B4`); `0x00160000` (GetGyroscopeLowCalibrateParam, site `0x0044A548`), `0x00150000` (GetGyroscopeLowRawToDpsCoefficient, site `0x0044A590`); later also `0x00120000` (DisableAccelerometer) and `0x00140000` (DisableGyroscopeLow) |
| `gsp::Gpu` (framebuffers, command lists, vblank) | requests `0x00160042` (AcquireRight), `0x00130042` (RegisterInterruptRelayQueue), `0x000C0000` (TriggerCmdReqQueue: GX command 5 FlushCacheRegions, then GX command 1 ProcessCommandList) seen; after the P3D the game asks for `dsp::DSP`; after the processor-1 thread, `0x001E0080` (SetInternalPriorities, site `0x004236FC`) and `0x00080082` (FlushDataCache, site `0x004663A8`); the game then asks `cfg:u` for `0x00020000`; the frame wait `0x003101DC` ends after an idle VBlank (interrupts 2 and 3, handlers `0x00415B24` and `0x00415B68`); after two the game queues GX command 3 (DisplayTransfer from VRAM to the linear heap: the top screen twice, then the bottom); after the third, with its three PPFs still pending (no idle), the game asks `fs:USER` for `0x080C00C2`; after it, `0x000B0040` (SetLcdForceBlack, flag 0, site `0x003FD3FC`) and DisplayTransfers with a 2x1 downscale (flags `0x01001000`) each frame; then GX command 0 RequestDMA (header `0x01000100`, flush 1, from the linear heap into VRAM, 537 in the run) and direct reads of VRAM (`0x0045924C`); for HOME and sleep also `0x00170000` (ReleaseRight), `0x00190000` (SaveVramSysArea), `0x001A0000` (RestoreVramSysArea) and `0x00180000` (ImportDisplayCaptureInfo) |
| `APT:U` (lifecycle, lid) | requests `0x00010040` (GetLockHandle), `0x00020080` (Initialize), `0x00030040` (Enable), `0x00430040` (NotifyToWait), `0x000D0080` (ReceiveParameter), `0x004B00C2` (AppletUtility 7, then 4) seen; for HOME and sleep also `0x000B0040` (InquireNotification), `0x003E0080` (ReplySleepQuery), `0x003F0040` (ReplySleepNotificationComplete), `0x00090040` (IsRegistered), `0x00050040` (GetAppletManInfo), `0x002B0000` (PrepareToJumpToHomeMenu), `0x000C0104` (SendParameter), `0x002C0044` (JumpToHomeMenu), `0x00400042` (SendCaptureBufferInfo) and `0x000E0080` (GlanceParameter) |
| `cfg:u` (console configuration) | request `0x00010082` (GetConfigInfoBlk2, block 0x00070001) seen, then CloseHandle of the session; the game next creates a thread on processor 1. Later `0x00020000` (SecureInfoGetRegion, site `0x00435FF8`, from `0x00422D04`), block 0x000A0002 (from `0x0041B4F8`) and, in a second session, block 0x00050005 (from `0x004180D0`); the game then asks `srv:` for `hid:USER` |
| `ptm:u` / `ptm:s` | — |
| `ndm:u` | GetServiceHandle `ndm:u` (`0x00417DD0`, from `0x00416B18`), request `0x00080040` (SuspendScheduler, site `0x0041BB58`, from `0x00416B48`); the game then waits for a VBlank (`0x003101DC`: GSP interrupts 2 and 3, counted by `0x00415B24` and `0x00415B68`), which GSP raises when no thread can run |
| `y2r:u` | only on the wake-up from the Home Menu: GetServiceHandle `y2r:u` (through `0x002DB3B8`, from the HOME handler `sub_0031BEBC`), `0x002A0000` (PingProcess, Connected Number 1), `0x002B0000` (DriverInitialize); at the next HOME `0x002C0000` (DriverFinalize) and the session's close (`0x002DB500`). At a Sheikah stone (the owner's recording 20261204-105437): the movie player opens it (`sub_004934D0`), `0x000D0040` (SetTransferEndInterrupt 1, site `0x004A410C`), `0x000F0000` (GetTransferEndEvent, site `0x004A07DC`; STICKY, y2r keeps it), ClearEvent; it then creates its movie thread (priority 0x34, entry through `0x00447F48`), whose state loop `sub_004946B4` polls its state byte under a lock without a service call (`0x00494BC8`-`0x00494BE4`), which the guest rewrites into a [poll yield](architecture/04-native-execution.md#poll-yield). Per conversion (`sub_0049FD00`, from `sub_004983EC`): StopConversion (`0x00270000`), IsBusyConversion (`0x00280000`, never busy: a conversion is done within StartConversion) until 0, ClearEvent, SetInputFormat 1 (`0x00010040`), SetOutputFormat 1 (`0x00030040`), SetRotation 0 (`0x00050040`), SetBlockAlignment 1 (`0x00070040`), SetTransferEndInterrupt 1, SetInputLineWidth 400 (`0x001A0040`), SetInputLines 240 (`0x001C0040`), SetStandardCoefficient 2 (`0x00200040`), SetAlpha 0xFF (`0x00220040`), SetSendingY/U/V (`0x00100102`-`0x00120102`: planes of 400x240 and 200x120 in rows 512 apart), SetReceiving (`0x00180102`: 8 rows of a 512-wide RGB8 texture at a time); the settings are stored and checked (values in their enums, buffers in guest memory), saved in the Y2RCONV record; then StartConversion (`0x00260000`: converted whole before the reply, ITU-R BT.601 limited-range coefficients, B, G, R bytes in Morton-ordered 8x8 tiles, then the transfer-end event signalled; both colour facts are ASSUMPTIONs for the owner's eye); then a wait on the event, which returns at once. The vision runs to its end and the game returns to its Visions menu (host replay to frame 6200, 482 conversions, no STOP) |
| `err:f` (ErrDisp, a port) | only on a fatal error of the game: ConnectToPort `err:f` (site `0x002FA7BC`, from the handler `0x00422E80`, entered from `0x003351B4`), GetProcessId of the current process (site `0x00307950`), request `0x00010800` (Throw, type 0 Generic, site `0x004360B4`); seen in the cutscene-setup sweep (item 153), result `0xE0E046BC` from `0x0042C938` |
| `ndsp` / `dsp::DSP` (audio) | requests `0x001100C2`, `0x00150082`, `0x00160000`, `0x00170040`, then `0x000D0082` (WriteProcessPipe, channel 2), `0x00070040` (SetSemaphore 0x4000, twice), `0x001000C0` (ReadPipeIfPossible, twice), `0x000C0040` (Convert, 30 times), `0x001F0000` (GetHeadphoneStatus) seen; the game then asks srv: for `cfg:u`. Later its sound thread (priority 0x18, processor 1) waits for the event every audio frame (`0x002E1C40`, from `0x00489A8C`); without the audio frame the run stopped after the VBlanks woke only the interrupt thread; with it the game runs its main loop (60 frames end with `guest: END after 60 frames`). After HOME or SLEEP: WriteProcessPipe state 3 (sleep; the event once, no audio frames), `0x00020040` RecvDataIsReady and `0x00010040` RecvData of register 0 (1), `0x00150082` with handle 0 (unregister), `0x00120000` UnloadComponent; waking (HOME), LoadComponent, a new event, GetSemaphoreEventHandle again, state 2. Sound works with the debug statistics (structure 10, 0x260 bytes) left at zero. The game copies them every frame, but no page names a field and no reader was found; the byte `0x005B76DD` picks one of two status areas, so both are written; buffers reach state 3 also without the voice protocol, so a count of state 3 does not measure it; also `0x00130082` (FlushDataCache) and `0x00140082` (InvalidateDCache) |
| `mic:u` / `ir:u` / `cam:u` | — |
| `soc:U` / `ssl:C` | — |
| `cecd:u` / `boss:U` / `news:u` / `ac:u` | — |
| `am:net` / `am:u` (title/save data) | — |

## Kernel and service experiments

These traces cover the USA Rev 1 image and the paths exercised in the recorded runs.
The [call-site table](#the-kernel-calls-of-the-game) lists the counts by call number.
The HLE implements 21 of the 23 game calls. No run has reached `UnmapMemoryBlock` or `Break`.
A return instruction follows the `Break` site, so the handler cannot assume it never returns.
The test-only `OutputDebugString` (`svc 0x3D`) prints `debug: …` and brings the total in
`python3 tools/hle-status.py --check` to 22.

### First calls during startup

Inside a handler, an unsupported operation, command or parameter value calls
`hle_stop("…")`, declared in `runtime/hle/svc_handlers.h`.
The first line below comes from the initial run, before the handler existed.
The other lines show the format of later stops.

```
guest: STOP unimplemented svc 0x21 CreateAddressArbiter at site 0x0041a4a8
guest: STOP service srv: command 0x…
guest: STOP GetServiceHandle '…'
guest: STOP ConnectToPort '…'
guest: STOP no guest thread can run: every one is waiting or has ended
```

On 2026-11-25 the first STOP named `CreateAddressArbiter`. Each subsequent run identified the
next missing call. The host and the device logged the same first eleven calls. All eleven now
have handlers in [`svc_list.inc`](../runtime/hle/svc_list.inc).

| Order | Call | Observed arguments |
| --- | --- | --- |
| 1 | `CreateAddressArbiter` (`0x21`) | None |
| 2 | `GetResourceLimit` (`0x38`) | Current process |
| 3 | `GetResourceLimitCurrentValues` (`0x3A`) | Resource-limit handle |
| 4 | `CloseHandle` (`0x23`) | Handle |
| 5–6 | `ControlMemory` (`0x01`) | Both calls used `r4 = 3` for read and write access |
| 7 | `DuplicateHandle` (`0x27`) | Current thread |
| 8 | `ConnectToPort` (`0x2D`) | `srv:` |
| 9–10 | `SendSyncRequest` (`0x32`) | `srv:` headers `0x00010002` and `0x00020000` |
| 11 | `CreateThread` (`0x08`) | Priority `r0 = 0x18`, processor ID `r4 = 0xFFFFFFFE` (−2), stack top in the program's data segment |

The game then requested `APT:U` from `srv:` with header `0x00050100`.
An exploratory run on an unmerged branch used guessed replies to identify later calls.
It saw `fs:USER` followed by the error port `err:f`. Only the names informed planning.
The [service table](#2-services-reached-through-connecttoport-and-sendsyncrequest) uses traces from builds in the tree.

### Scheduler and clock comparisons

The guest lock is a direct hand-over. Each game thread waits on its own condition variable, and a
hand-over signals only the new owner. The Linux scheduler never chooses. In an earlier version all
threads waited on one shared condition variable and every hand-over woke all of them. That cost
about a third of the CPU time of the guest process (measurement log).

Until 2026-11-30 a long sleep skipped the grid points that it passed. The game then saw
59.44 to 59.75 VBlanks a second on the device, while the audio clock was at its correct rate. Each
skipped VBlank was a late picture. A 3DS raises VBlank whatever its threads do, so we changed
this.

We learned this early. When `GetSystemTick` returned the real time, logs stopped being identical
in the same step in which the main loop first ran. A timer thread for VBlank would have done the
same. The first virtual clock moved only at `GetSystemTick`, and a loop that yielded while it
waited for a sleeper never ended. Now the clock moves at every kernel call.

### Service observations

No run has asked for `ptm:u`, `mic:u`, `ir:u`, `cam:u`, `soc:U`, `ssl:C`, `cecd:u`, `boss:U`,
`news:u`, `ac:u` or `am:u`. They have no handler.

#### File access and save latency

With `--boundary`, a known title and a RomFS, the guest first looks for
`/actor/zelda_link_child_new.zar` and `/actor/zelda_link_boy_new.zar`
in the same directory tables used by input anchors. Each
[read before play](experiments/09-performance.md#kokiri-reads-between-audio-writes)
uses a temporary 64 KiB buffer to bring the file into the OS page cache.
Each lookup stops after 4,096 entries and skips files over 6 MiB. A miss,
allocation failure or short file leaves the game on the same read path.
On a fresh start the guest also requests [read-ahead for the sound archive](experiments/09-performance.md#sound-archive-at-boot).
It sends `POSIX_FADV_WILLNEED` for `/sound/QueenSound.bcsar` in chunks of up to 128 KiB.
A savestate load skips that hint. Only the game's actual reads can fire an input anchor.

In the [exFAT comparison](../runtime/hle/ipc_fs.cpp) on the Plus (S43), one `fsync` delayed the game by up to 430 ms.
The [save implementation](architecture/05-hle-kernel-and-services.md#fsuser) hands the durability work to a helper thread.

#### Region selection for synthetic programs

The test option `--title usa|eur|jpn` can supply a row for a synthetic image.
The guest refuses a selection that conflicts with a known image.

### Tests inside the loader

The guest loader runs small C programs with real `svc` instructions. Each test goes through
the patcher, the stubs, `entry.s`, the dispatcher and the handler.
The [test header](../tests/guest/guest_test.h) provides `svc_call()`, `CHECK()` and `PASS()`.
The file name prefix selects the expected outcome.

| File | What the program must do | Expected end |
| --- | --- | --- |
| `t_<name>.c` | Make real kernel calls and check the answers | `PASS`, exit 0 |
| `s_<name>.c` | Request an unsupported operation. Start the file with `// expect-stop: <text>` | a STOP line with that text, exit 3 |
| `x_<name>.c` | Fail a `CHECK` on purpose | the check failure |
| `c_<name>.c` | Write memory that the game may only read, or read through null | one `data abort … (guest code)` line, exit 139 |
| `f_<name>.c` | Run indefinitely. Start the file with `// frames: <n>` | `--frames` ends it, exit 4 |
| `b_<name>.c` | An `f_` program that needs the input block of the boundary | run by `tests/boundary/` |

To add a test, add the file. `tests/guest/run.sh` finds every `t_`, `s_`, `x_`, `c_` and `f_` file.

The `s_` programs prove that the process stops instead of guessing. The `x_` programs prove that a
failed check really fails the test. The `c_` programs prove that a forbidden write kills the
process and that the fault handler names it.

These programs run under `qemu-arm` on the host. Under `qemu-arm` there is no safety net, so a test
program must never execute a `svc` that the patcher did not rewrite.

### Sources

- Guest process notes on [handlers and tests](guest-process.md#7-writing-a-service-call-handler),
  [limits](guest-process.md#9-what-is-not-done-and-what-is-not-proven) and
  [thread evidence](guest-process.md#10-sources-what-is-confirmed-what-is-not)
- `python3 tools/hle-status.py` run on 2026-12-09 for the status and limits of each kernel call and service
- [Kernel call table and status lines](../runtime/hle/svc_list.inc)
- [Dispatch, STOP handling and initialization](../runtime/hle/svc.cpp) in `svc_dispatch`, `hle_stop` and `hle_init`
- [`ConnectToPort`, `SendSyncRequest` and the request buffer](../runtime/hle/svc_ipc.cpp)
- [Object kinds, handle slots, aliases and invalid handles](../runtime/hle/handles.h)
- [Guest address checks](../runtime/guest/loader.cpp) in `guest_range_ok`, `guest_range_writable` and `guest_range_add`
- [Guest lock, continuations, virtual clock, grids and idle order](../runtime/hle/threads.cpp)
- Header comments and service status lines in `runtime/hle/ipc_*.cpp`
