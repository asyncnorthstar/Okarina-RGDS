# Kernel and service experiments

[Experiment index](index.md) · [Technical reference](../architecture/05-hle-kernel-and-services.md)

The call traces and instruction counts below come from USA Rev 1. They describe the sample image and the paths exercised.
For the interface definitions see [Kernel calls and services](../architecture/05-hle-kernel-and-services.md).

## First calls during startup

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

This rule gave the order of the work. On 2026-11-25 the guest stopped at the first kernel call,
`CreateAddressArbiter`. Each later step implemented the call that the last STOP line named. The
first eleven calls of the game, in order, were `CreateAddressArbiter`, `GetResourceLimit`,
`GetResourceLimitCurrentValues`, `CloseHandle`, `ControlMemory` twice, `DuplicateHandle`,
`ConnectToPort("srv:")`, two requests to `srv:`, then `CreateThread`. The log was identical on the
host and on the device.

One lesson from that phase: only seeing the next STOP line hid the size of the remaining work. A
throwaway run with guessed answers, on a branch that we never merged, showed the rest of the
phase in advance. We used its list to plan, not its guesses.

## The kernel calls of the game

On 2026-11-25 the USA Rev 1 scan found 23 distinct call numbers at 322 unconditional and four conditional sites.
The conditional calls were three `CloseHandle` calls and one `ExitProcess`.
The [image scan](02-3ds-hardware.md#the-kernel-calls-that-the-game-makes) lists the counts by call number.
The [handler table](../architecture/05-hle-kernel-and-services.md#the-kernel-calls-of-the-game) gives the register contract for each call.
The HLE has handlers for 21 of the 23 numbers. The extra handler for `OutputDebugString`
in the test programs brings the total in `python3 tools/hle-status.py --check` to 22.

The game code has no `svc 0x3D`. In the test programs the call prints `debug: …`.

`UnmapMemoryBlock` and `Break` stay todo. No run of the game has called them so far. A return
instruction follows the `Break` site, so we do not assume that `Break` never returns.

### Calls the game never makes

- **`CreateMutex` (`0x13`).** The game releases mutexes at 21 sites but never creates one. Its
  mutex handles come from service replies. One is traced: the lock handle in the reply of `APT:U`
  `GetLockHandle`. Do not add `CreateMutex` because it "must be needed".
- **`WaitSynchronization1` (`0x24`).** Every wait of the game goes through `WaitSynchronizationN`,
  which has a single site in a shared wrapper. No word of the game image is an ARM `svc 0x24`, and
  the image has no Thumb code. The 3DS documentation gives no register list for this call, so it
  stays a STOP.

## Scheduler and clock comparisons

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

## Service observations

No run has asked for `ptm:u`, `mic:u`, `ir:u`, `cam:u`, `soc:U`, `ssl:C`, `cecd:u`, `boss:U`,
`news:u`, `ac:u` or `am:u`. They have no handler.

### File access and save latency

With `--boundary`, a known title and a RomFS, the guest first looks for
`/actor/zelda_link_child_new.zar` and `/actor/zelda_link_boy_new.zar`
in the same directory tables used by input anchors. Each
[read before play](09-performance.md#kokiri-reads-between-audio-writes)
uses a temporary 64 KiB buffer to bring the file into the OS page cache.
Each lookup stops after 4,096 entries and skips files over 6 MiB. A miss,
allocation failure or short file leaves the game on the same read path.
On a fresh start the guest also requests [read-ahead for the sound archive](09-performance.md#sound-archive-at-boot).
It sends `POSIX_FADV_WILLNEED` for `/sound/QueenSound.bcsar` in chunks of up to 128 KiB.
A savestate load skips that hint. Only the game's actual reads can fire an input anchor.

In the exFAT comparison on the Plus (S43), one `fsync` delayed the game by up to 430 ms.
The [save implementation](../architecture/05-hle-kernel-and-services.md#fsuser) hands the durability work to a helper thread.

### Region selection for synthetic programs

The test option `--title usa|eur|jpn` can supply a row for a synthetic image.
The guest refuses a selection that conflicts with a known image.

## Tests inside the loader

The HLE tests are small C programs that the real guest loader loads and runs, with real `svc`
instructions. So each test goes through the patcher, the stubs, `entry.s`, the dispatcher and the
handler. The header `tests/guest/guest_test.h` gives `svc_call()`, `CHECK()` and `PASS()`.
`tests/guest/run.sh` builds and runs every file by its name prefix:

| File | What the program must do | Expected end |
| --- | --- | --- |
| `t_<name>.c` | Make real kernel calls and check the answers | `PASS`, exit 0 |
| `s_<name>.c` | Ask for something with no implementation; line 1 is `// expect-stop: <text>` | a STOP line with that text, exit 3 |
| `x_<name>.c` | Fail a `CHECK` on purpose | the check failure |
| `c_<name>.c` | Write memory that the game may only read, or read through null | one `data abort … (guest code)` line, exit 139 |
| `f_<name>.c` | Never end by itself; line 1 is `// frames: <n>` | `--frames` ends it, exit 4 |
| `b_<name>.c` | An `f_` program that needs the input block of the boundary | run by `tests/boundary/` |

To add a test, add the file. `tests/guest/run.sh` finds every `t_`, `s_`, `x_`, `c_` and `f_` file.

The `s_` programs prove that the process stops instead of guessing. The `x_` programs prove that a
failed check really fails the test. The `c_` programs prove that a forbidden write kills the
process and that the fault handler names it.

These programs run under `qemu-arm` on the host. Under `qemu-arm` there is no safety net, so a test
program must never execute a `svc` that the patcher did not rewrite.

## Sources

- `docs/hle-services.md`: registers and call sites of each kernel call, services and requests seen, calls the game never makes
- `docs/guest-process.md` §7, §9, §10: handler procedure, rules, test kinds, thread facts
- `python3 tools/hle-status.py` (run 2026-12-09): status and limits of each kernel call and service
- `runtime/hle/svc_list.inc`: the kernel call table and status lines
- `runtime/hle/svc.cpp`: `svc_dispatch`, `hle_stop`, `hle_init`
- `runtime/hle/svc_ipc.cpp`: `ConnectToPort`, `SendSyncRequest`, the request buffer
- `runtime/hle/handles.h`: object kinds, handle slots, aliases, invalid-handle result
- `runtime/guest/loader.cpp`: `guest_range_ok`, `guest_range_writable`, `guest_range_add`
- `runtime/hle/threads.cpp`: thread model, guest lock, continuations, virtual clock, grids, idle order
- `runtime/hle/ipc_*.cpp`: header comments and status lines of each service
