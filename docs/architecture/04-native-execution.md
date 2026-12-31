# Native execution of ARM11 game code

[Porting wiki](README.md) · [Execution experiments](../experiments/04-native-execution.md)

The Cortex-A55 on the RG DS and RG DS Plus can execute the game's 32-bit ARM instructions.
The [kernel and user space](03-rg-ds.md#cpu-and-operating-system) still differ from the 3DS.
The guest must reproduce the memory map and redirect operations that would use the host operating system.

## Why the game code runs natively

The game uses ARMv6K instructions in ARM state and scalar VFP operations.
The native guest runs in AArch32 user mode. It preserves the game's addresses and leaves ordinary instructions in place.
This approach depends on the specific instruction set and memory layout of the program.

```text
Decoded ARM ELF → reserve address space → map segments → identify build
    → rewrite system instructions → initialize services → protect pages
    → apply verified title patches → start or resume guest threads
```

[The native guest build](../../tools/build-guest.sh) uses the Android NDK to produce a statically linked 32-bit ARM executable.
It needs no 32-bit shared libraries on the device.

| File | What it does |
| --- | --- |
| `runtime/guest/guest.h` | Address constants, the `GuestCpu` layout, the interfaces between loader, patcher, assembly and HLE |
| `runtime/guest/loader.cpp` | Reserves the address space, maps the game image, the stack and the system pages; keeps the table of guest ranges |
| `runtime/guest/patch.cpp` | Finds and rewrites the three instruction kinds; writes the stubs |
| `runtime/guest/entry.s` | Starts a game thread, saves and restores the registers around a kernel call |
| `runtime/guest/trap.cpp` | The safety net (seccomp filter and `SIGSYS` handler) |
| `runtime/guest/main.cpp` | Command-line arguments, the start sequence, the title patches |

## Start sequence

[The guest entry point](../../runtime/guest/main.cpp) uses this order for a normal run.

1. `load_image()` reserves `0x00100000`–`0x40000000`. It maps the segments, stack, thread-local blocks and two system pages.
2. `title_by_hash()` identifies the unmodified image. `cfg_title_set()` sets the region and language.
3. `apply_patches()` rewrites the three instruction classes in the native guest.
4. `hle_init()` fills the system pages, maps VRAM and initializes the threads. `protect_image()` sets the final access rights.
5. The native guest installs the safety net. The log shows `seccomp=on` or `seccomp=off`.
6. With a boundary, RomFS and known title, the guest [reads two actor archives](05-hle-kernel-and-services.md#fsuser) into the file cache.
   On a fresh start it also requests read-ahead for `/sound/QueenSound.bcsar`.
7. For savestates, `state_image_set()` records the image identity after instruction rewrites and before title patches.
8. The guest applies the poll yield and requested levers. It reports whether the optional interpolation and boots hooks are available.
9. The guest locks the save directory and recovers any interrupted commit. If requested, it loads the savestate.
10. The guest installs the fault handler before it sets up capture or the boundary. The write tracker can then forward unrelated faults.
11. On a load, `state_run_loaded()` resumes the saved threads. Otherwise `guest_enter()` starts the game at `0x00100000` with `sp = 0x10000000`.

The unmodified program hash selects the region. The [savestate identity](../savestate.md) includes the instruction rewrites.
The guest computes it before title patches so that a camera setting does not change the image identity.

## Address space

The guest process maps each 3DS region at its original virtual address. The game code uses absolute
addresses, so every region must be at its 3DS address. The loader itself is linked at
`0x60000000`, so nothing of ours is below `0x40000000`.

The first action of the loader is one `mmap` of the whole range `0x00100000`–`0x40000000` with
`PROT_NONE`, `MAP_NORESERVE` and `MAP_FIXED_NOREPLACE`. After that, the C library and the kernel
cannot put an allocation into the guest range. If something is there already, the `mmap` fails and
the loader stops with "the guest address range 0x00100000-0x40000000 is not free".

The image and stack ranges below show the USA Rev 1 layout. Use the ELF headers for other builds.
The heap and linear heap ranges describe potential mappings. The guest commits individual pages on request.

| Range | Contents | Mapped by | Game access |
| --- | --- | --- | --- |
| `0x00100000`–`0x005C8000` | Game image: code R+X, read-only data R, data and bss RW | `loader.cpp`, from the ELF's `PT_LOAD` segments | as the segment says |
| `0x01000000`–`0x01100000` | Our stubs, 1 MiB | `patch.cpp` | R+X, not a guest range |
| `0x08000000`–`0x10000000` | Heap, committed by `ControlMemory` | `svc_memory.cpp` | as the game asks |
| `0x0FFFC000`–`0x10000000` | Main-thread stack, 0x4000 bytes | `loader.cpp` | RW |
| `0x10000000`–`0x14000000` | Shared memory blocks of `gsp::Gpu` and `hid:USER` | `svc_memory.cpp` (MapMemoryBlock) | GSP RW, HID R |
| `0x14000000`–`0x1C000000` | Linear heap, committed by `ControlMemory`, given out upwards | `svc_memory.cpp` | as the game asks |
| `0x1F000000`–`0x1F600000` | VRAM, 0x600000 bytes, zero-filled | `ipc_gsp.cpp` | R |
| `0x1FF00000`–`0x1FF80000` | DSP memory, 0x80000 bytes, mapped when the game loads the DSP component | `ipc_dsp.cpp` | RW |
| `0x1FF80000` | Configuration memory, one page | `loader.cpp`, filled by `hle_init()` | R |
| `0x1FF81000` | Shared page, one page | `loader.cpp`, filled by `hle_init()` | R |
| `0x1FF82000` | Thread-local blocks, 0x200 bytes each, 16 blocks | `loader.cpp` | RW |
| from `0x60000000` | The loader and its C library | the Linux kernel | none |

The constants are in `runtime/guest/guest.h` (`kGuestBase`, `kStubBase`, `kStackTop`,
`kConfigPage`, `kSharedPage`, `kTlsBase`). Code uses these names and never an address literal.

### Address and access constraints

- The stub area is inside the 3DS code region on purpose. An ARM branch reaches ±32 MiB, so a
  branch in the game code at `0x00100000`–`0x005C8000` reaches `0x01000000` directly.
- The stub area is not in the table of guest ranges. So a handler never accepts a game pointer
  into it (see [Kernel and services](05-hle-kernel-and-services.md)).
- `hle_init()` writes two fields while the system pages are still writable: the application
  memory size at configuration memory `+0x40`, and the date and time at shared page `+0x20`.
  The date is a fixed start date, measured against the virtual clock.
- Each game thread has one thread-local block. The request buffer of service requests is at
  `+0x80` in the block, 0x100 bytes.

## Loading the game image

The input is `code.elf`, which `romtool elf` makes from the user's own dump. It has one `PT_LOAD`
entry per segment of the 3DS program header, and one `PT_GNU_STACK` entry that carries the
main-thread stack size.

The loader refuses an image when:

- it is not a 32-bit ARM `ET_EXEC` ELF with 1 to 16 program headers;
- a segment is not page-aligned or is outside `0x00100000`–`0x01000000`;
- there is not exactly one executable segment;
- the entry point is not a word-aligned address in the executable segment;
- the stack size is missing, not a page multiple, or larger than 1 MiB.

The loader never uses a default stack size. A default that fits one game is a hidden
assumption, so a missing `PT_GNU_STACK` is an error. For this game the stack is 0x4000 bytes
(16 KiB).

All segments are mapped read-write first, because the patcher writes into the code. After the
patcher and `hle_init()`, `protect_image()` sets each segment to the protection that its ELF
flags give. The code segment is then R+X, and a write by the game to its own code faults.

## Rewritten instructions

Three kinds of instruction cannot run unchanged in a Linux process. `apply_patches()` in
`runtime/guest/patch.cpp` scans the executable segment word by word, once, at load time. A word
scan is necessary because no complete list of the code exists.

| Kind | Bit test on the word `w` | Replacement |
| --- | --- | --- |
| `svc N`: unconditional with `N < 0x80`, or conditional with `0 < N < 0x80` | `(w & 0x0FFFFF80) == 0x0F000000`, `w >> 28 != 15`, and (`w >> 28 == 14` or `(w & 0x7F) != 0`) | `b<cond>` to a stub that enters `svc_common` |
| Thread-register read `mrc p15, 0, Rt, c13, c0, 3`, any condition | `(w & 0x0FFF0FFF) == 0x0E1D0F70` and `w >> 28 != 15` | `b<cond>` to a stub that loads the game's thread-local address into `Rt` |
| CP15 barrier `mcr p15, 0, Rt, c7, c10, 4` or `…, 5`, any condition | `(w & 0x0FFF0FDF) == 0x0E070F9A` and `w >> 28 != 15` | in place: `DSB SY` (`0xF57FF04F`) or `DMB SY` (`0xF57FF05F`) |

### Why each kind is rewritten

- **`svc N`.** On the device kernel, a 32-bit `svc` ignores `N`. It runs the Linux system call
  whose number is in `r7`. It does not fault: it does something arbitrary. So every `svc` must
  become a branch into our code before the game code runs.
- **Thread-register read.** The game expects the CP15 thread register to hold the address of its
  thread-local block. In the guest process, the C library owns this register for its own
  thread-local storage. We cannot give it to the game.
- **CP15 barriers.** ARMv8 still accepts the ARMv6 barrier encodings, but the kernel traps and
  emulates each one (`abi.cp15_barrier=1`). The ARMv7 `DSB` and `DMB` do the same work and run natively.

A conditional barrier becomes an unconditional `DSB` or `DMB`. A barrier only orders memory
accesses, so one extra barrier has no effect on the results.

A conditional `svc` or thread-register read becomes a branch with the same condition. So the
branch is skipped exactly when the original instruction was skipped.

### What is left alone on purpose

- **Conditional `svc 0` words.** The word `0x3F000000` is `svclo #0`, and it is also the float
  `0.5`. The word `0xBF000000` is `svclt #0` and also `-0.5`. The literal pools contain both values. The patcher
  counts these words as `cond_svc_like` and does not change them.
- **Thumb code.** The game image has no Thumb `svc`. The patcher scans ARM words only.

Instruction masks reduce the chance of a match in a literal pool. They cannot establish that a word is an instruction.
Before applying a mask to another build, inspect the matching sites and the data that the surrounding code references.

## Stubs

The patcher writes them into the stub area at `0x01000000` while the
area is read-write, then makes the area R+X and clears the instruction cache.

The first stub, at `0x01000000`, is the return trap (see [Thread start](#thread-start)):

```
0x01000000  ldr  pc, [pc, #-4]   0xE51FF004    jumps to the next word
0x01000004  .word &guest_return_trap
```

One stub for each `svc N` site, six words:

```
stub+0x00  push {lr}                 0xE52DE004
stub+0x04  ldr  lr, [pc, #0]         0xE59FE000    loads the word at stub+0x0C
stub+0x08  blx  lr                   0xE12FFF3E    lr becomes stub+0x0C
stub+0x0C  .word &svc_common
stub+0x10  .word site + 4            where the game continues
stub+0x14  .word N                   the kernel call number
```

The stub keeps every game register except `lr`, which it pushes on the game stack. After the
`blx`, `lr` points at the three data words, so `svc_common` finds the continuation address and
the call number there.

One stub for each thread-register read into `Rt`, three words:

```
stub+0x00  mrc  p15, 0, Rt, c13, c0, 3     reads the C library's thread pointer
stub+0x04  ldr  Rt, [Rt, #offset]          loads g_cpu.guest_tls
stub+0x08  b    site + 4
```

`g_cpu` is a thread-local variable with the `local-exec` model. So its distance from the thread
pointer is a constant that the linker fixes. The patcher measures it once, and the loader stops if
it does not fit into a 12-bit load offset. Each game thread reads its own `g_cpu.guest_tls`, which
holds the address of its own thread-local block.

## How a kernel call travels

`GuestCpu` (in `runtime/guest/guest.h`) holds the registers of one game thread while our code
answers its call. Each Linux thread has its own copy, `g_cpu`.

| Offset | Field | Contents |
| --- | --- | --- |
| `0x00` | `r[13]` | `r0`–`r12` |
| `0x34` | `sp` | the game stack pointer |
| `0x38` | `lr` | the game link register |
| `0x3C` | `pc` | where the game continues: the word after the `svc` |
| `0x40` | `cpsr` | the flags; only N, Z, C, V, Q and GE are restored |
| `0x44` | `fpscr` | the VFP status and control register |
| `0x48` | `d[16]` | `d0`–`d15` |
| `0xC8` | `host_sp` | the stack on which the handlers of this thread run |
| `0xCC` | `guest_tls` | the address that a thread-register read gives the game |
| `0xD0` | `svc` | the number of the call |
| `0xD4` | `svc_site` | the address of the `svc` instruction, for log lines |

The assembly in `entry.s` reads these fields by fixed offsets. `guest.h` pins each offset with a
`static_assert`, and `entry.s` repeats them as `.equ` lines. Change both files or neither.

The path of one call:

```
 game code            stub                svc_common (entry.s)          svc_dispatch (svc.cpp)
 ---------            ----                --------------------          ----------------------
 b stub    ------->   push {lr}
                      blx svc_common ---> save r0-r12, sp, lr,
                                          flags, FPSCR, d0-d15
                                          into g_cpu
                                          sp := g_cpu.host_sp
                                          bl svc_dispatch ----------->  log line, clock step,
                                                                        handler, hand-over check
                                          restore all from g_cpu <----
 site + 4  <-------------------------------- pop {pc}
```

1. The game reaches a rewritten site and branches to its stub.
2. The stub pushes `lr` and calls `svc_common`. Now `lr` points at the three data words of the stub.
3. `svc_common` saves `r0`–`r12`, `sp`, `lr`, the flags, `FPSCR` and `d0`–`d15` into `g_cpu`.
4. It writes `site + 4` into `g_cpu.pc`, and the call number into `g_cpu.svc`.
5. It changes `sp` to `g_cpu.host_sp` and calls `svc_dispatch(&g_cpu)`.
6. The handler reads its arguments from `g_cpu` and writes its results there.
7. On return, `svc_common` loads every register from `g_cpu` and jumps to `g_cpu.pc`.

The handlers never run on the game stack. The main-thread stack is only 16 KiB, and our C++ code
with its log output needs more. During the call, at most 12 bytes of the game stack are in use,
for a short time.

A handler changes only the result registers of its call, usually `r0` and `r1`. All other
registers, the flags, `FPSCR` and `d0`–`d15` come back as the game left them. The game relies on this register preservation.

After a savestate load, the same restore tail continues a thread that waited in a kernel call
(`guest_resume` in `entry.s`). [Kernel and services](05-hle-kernel-and-services.md)
explains what `svc_dispatch` does between steps 5 and 7.

## Thread start

`guest_enter(entry, sp, arg)` in `entry.s` starts every game thread, the main thread included. It
does these steps:

1. It saves the current Linux thread stack as `g_cpu.host_sp`. This stack becomes the handler stack.
2. It writes the entry address into the word just below the game stack top.
3. It sets `sp`, sets `r0` to `arg`, and sets all other core registers, the flags and `FPSCR` to 0.
4. It sets `lr` to `0x01000000` and jumps to the entry address.

The 3DS documentation gives a new thread only `sp` and `r0`. So it is unknown where a return from
the entry function goes on a 3DS. In the port, `lr` points at the return trap. A thread that
returns instead of calling `ExitThread` reaches it, and the process stops with
`guest: STOP guest thread returned from its entry 0x…`.

The return address is fixed at `0x01000000`, not the address of `guest_return_trap` in the
loader. The game pushes `lr` onto its stacks, and some thread stacks are in the linear heap. Frame records can include that memory. With the loader's own address, every new guest build
would change the heap contents in every recording. With the fixed address, the heap contents are
identical across guest builds.

The main thread also gets the first thread-local block: `g_cpu.guest_tls = 0x1FF82000`.

## The safety net

The patcher can miss a `svc`, for example in code that a data-like word hides. An unrewritten
`svc` would run a random Linux system call. So `trap.cpp` installs a seccomp filter as a second
line of defence.

The filter reads the instruction address of each Linux system call. If the address is in
`0x00100000`–`0x40000000`, the kernel sends `SIGSYS` instead of running the call. Calls from the
loader and its C library, which are above `0x60000000`, pass. The `SIGSYS` handler:

1. reads `N` from the `svc` instruction at the faulting address (ARM or Thumb encoding);
2. prints `guest: slow path: unpatched ARM svc 0xNN at 0x…`, once per site;
3. copies the registers from the signal frame into `g_cpu`;
4. calls the same `svc_dispatch()` as the fast path;
5. copies `r0`–`r12` back into the signal frame.

The kernel restores `sp`, `lr`, `pc`, the flags and the VFP registers from the signal frame. So
the result is the same as on the fast path: only the result registers change.

The handler runs on its own 64 KiB signal stack, never on the game stack.

A `slow path` line identifies a site that the patcher missed. Determine the instruction and its calling convention before extending the rewrite.
Check that the safety net is active on the target firmware. The host runner cannot provide the same protection.

## The fault handler

A wrong pointer in the game code or in our code causes `SIGSEGV` or `SIGBUS`. `fault_stop_install()` in
`runtime/hle/svc.cpp` installs a handler for both signals. It writes one line, with `write(2)`
only, because a signal handler must not call `printf`:

```
guest: STOP data abort at pc 0x… (guest code|host code), address 0x…, lr 0x…, thread slot <n> (SIGSEGV|SIGBUS)
```

| Field | Meaning |
| --- | --- |
| `pc`, `lr` | the program counter and link register of the faulting instruction |
| `guest code` / `host code` | `guest code` when `pc` is in `0x00100000`–`0x40000000`, else our own code |
| `address` | the faulting address that the kernel gives (`si_addr`) |
| `thread slot` | the slot of the game thread that held the guest lock; 0 is the main thread |

After the line, the handler puts the default action back and returns. The instruction faults
again, and the process ends by the signal as before (exit 139 or 135).

With `--capture` or `--boundary` there is a second `SIGSEGV` handler. It write-protects pages of
the linear heap and catches the first write to each one. It gives every fault that is not its own
to the fault handler. [Boundary and app](08-boundary-and-app.md) explains why.

## Title patches

The addresses in this example apply to USA Rev 1. [Each build](../../runtime/guest/title.cpp) has its own row.
Each patch checks the original instruction at the target address.
If a required patch fails, the guest reports `guest: FAIL patch: …` or `guest: FAIL lever: …`.
With `--interp-offer 1` or `--boots`, the guest reports an unavailable hook and continues without the feature.

| Title patch | Address | When | What it does |
| --- | --- | --- | --- |
| Poll yield | `0x00494BE4` | Known image with a matching site | A polling loop calls into the scheduler on each pass |
| Frame divider (lever 4) | `0x0041AF74`, `0x003FD3C4` | `--lever 4` | The game draws at each VBlank instead of each second one |
| Full panel (lever 8) | `0x00478F30`, `0x00478FD8`, `0x0047905C` | `--lever 8` | The camera shows more of the scene above and below |
| Picture in between (lever 1024) | `0x00416398` and four places in the draw `0x00418B88` | `--interp-offer 1` or `--lever 1024` | An optional extra picture per step in all three regions |
| Boots shortcuts | `0x0034D1F4` | `--boots <n>` when available | Use the Iron Boots or Hover Boots (USA Rev 1 only) |

### The boots on the d-pad

This optional patch sends a boots shortcut to the game's item-use function.
The game still checks whether the player owns the item, whether the character can wear it and whether the current state permits it.
The four low nibbles of `app_boots` give the D-pad mapping for left, right, up and down, in this sequence.
For triggers and stick clicks, input bits 12 and 13 select Iron Boots and Hover Boots.
The input service records these as `IRON` and `HOVER` and removes them before it writes the HID block.
The [handler](../../runtime/hle/boots.cpp) has two HID updates to process each new press. It processes each press one time.
Only the USA Rev 1 image has verified hook addresses. The other builds can continue without this feature.

### Poll yield

When the player watches a vision at a Sheikah stone, the game starts a movie thread at priority
0x34. Its state loop (`sub_004946B4`) reads a state byte under a lock. While the byte is above 1,
it branches back with `bhi` at `0x00494BE4`. It makes no kernel call in that wait.

The main thread changes the byte. It has priority 0x30 and sleeps until a virtual wake time.
The polling loop makes no calls, so it advances no ticks. It also keeps the scheduler from reaching idle.
Without a yield, the main thread cannot wake.

`poll_patch()` redirects the branch to a stub. In the native guest its literal table contains the private
call number `0x100` (`kSvcPollYield`) and the original branch target `0x004946D8`.
The handler `threads_poll_yield()`
gives the CPU to the best ready thread. If no other thread is ready, the clock moves to the next
idle event, and the poller is ready again after that. The loop end (state 0 or 1) is unchanged.
[Kernel and services](05-hle-kernel-and-services.md#threads) explains the parked poller.

The stub is at `0x010FF100`, in the last page of the stub area. The poll yield prints no line, so
the log is the same with it.

### Frame divider lever

The game shows a new picture at most at every second top-screen VBlank. Two instructions hold the
constant 2. The frame start at `0x0041AF74` sets the earliest VBlank for the present to "count +
2". The present at `0x003FD3C4` adds 2 to a frame counter. The lever changes both constants
to 1.

The game runs one logic step per regular draw. Halving the divider also doubles the speed of the game.
Keep the divider in place for normal play. Use [an intermediate draw](#picture-in-between-lever) to change picture cadence independently.

### Full-panel lever

The top screen is 400×240 (5:3). Both handhelds have 4:3 panels, 640×480 on the RG DS and 1024×768 on the Plus.
Without this lever, the app shows the top screen with black bars above and below.

The game's camera update (`0x00478DEC`) computes three perspective matrices from a vertical angle and the aspect ratio 400/240.
The patch replaces the store of the vertical scale at each site with a `bl` to a common stub.
The stub multiplies the scale by 0.8. Each view, including the stereo pair, then covers 25% more height at the same width.
The game draws this taller view into the original 400×240 image. When the app fits the picture to a 4:3 panel,
the vertical scale is 1.25 times the horizontal scale. The two scale factors cancel and preserve the shapes in the scene.

The stub is in the last page of the stub area, at `0x010FF000`. It keeps every register except
`lr`, and saves `s15` on the stack.

The app combines the camera change with a correction for the 2D layer.
The guest gets the camera bit. The renderer gets the HUD bit.
See [screen geometry](03-rg-ds.md#screen-geometry) and [the full-panel view](06-graphics.md#the-full-panel-view).

### Picture-in-between lever

The player passes `--interp-offer 1`. The guest reports `guest: interp offered` when it can install the hooks.
Otherwise it reports `guest: interp not offered: <why>` and the game continues at 30 FPS.
An explicit `--lever 1024` requires the hooks and fails if they are unavailable.

All supported devices default to 60 FPS. The menu can change `app_interp` at run time.
The game logic still advances at 30 Hz. When the checks below permit it, the guest draws the upper view twice.
The intermediate picture uses the camera and model poses halfway between the preceding step and the current step.
The regular picture uses the current values. Only the regular draw updates the bottom screen.

The patch intercepts the call to the draw routine. It also redirects selected calls inside that routine.
[The interpolation code](../../runtime/hle/interp.cpp) keeps the last real camera and pose in memory that the game does not use.

```text
                 One game step
                       │
        Can the guest draw an extra view?
             ┌── yes ──┴── no ──────────┐
             ▼                          │
     Save the current pose              │
     Blend the camera and bones         │
     Draw the intermediate upper view   │
     Restore the current pose           │
             └──────────────────────────┤
                                        ▼
                       Draw the regular upper and lower views
```

| Constraint | Implementation |
| --- | --- |
| Preserve rotations | Interpolate bone rotations as quaternions. A linear blend of matrix elements could shrink a rotating model. |
| Run each update once | Sort the queue and update HUD and texture state once per step. If the intermediate draw ran these updates, skip them in the regular draw. |
| Keep draw buffers consistent | Restore side effects that select the next buffer. For example, a circular door wipe must use the updated texture coordinates for both draws. |
| Avoid blending across a discontinuity | Omit the intermediate picture at a camera cut, without a previous camera or after the expected VBlank. Keep a relocated model at its new position. |
| Prevent overload | Use the [frame queue and audio reserve](09-performance.md#adaptive-60-fps) to decide when to omit the optional draw. |
| Preserve savestates | Save only after restoring the real values. The previous pose lets the next step interpolate after a load. |

Particles generated by the game, texture animations and the HUD can remain at the logic rate.
For a different title, identify which work the draw routine performs before attempting to execute it twice.

## Differences between the ARM11 and the device CPU

Kernel support for deprecated instructions depends on the firmware. The guest can avoid that dependency for the barriers it rewrites.

| Item | ARM11 (3DS) | Cortex-A55 in AArch32 | Effect on the game |
| --- | --- | --- | --- |
| VFPv2 short-vector mode (`FPSCR.LEN`, `FPSCR.STRIDE`) | supported | not supported; the field reads back 0 | none: the game writes `FPSCR` once, with vector length 0 |
| CP15 barriers | native | can trap into the kernel | rewritten to `DSB`/`DMB` |
| `SWP` | native | requires kernel support for the legacy instruction | The game does not use `SWP`. |
| Thread register (`c13, c0, 3`) | the kernel sets it for the game | owned by the C library | rewritten to a stub |
| `svc` | 3DS kernel call | Linux system call in `r7` | rewritten to a stub |

Preserve the floating-point environment across every handler. The guest restores `FPSCR` and `d0`–`d15`.
A title that relies on short vectors needs a separate solution. The absence of a fault does not establish correct arithmetic.

## Implementation

- [Loader](../../runtime/guest/loader.cpp), [address constants](../../runtime/guest/guest.h) and [title table](../../runtime/guest/title.cpp)
- [Instruction rewriter](../../runtime/guest/patch.cpp), [assembly entry points](../../runtime/guest/entry.s) and [safety net](../../runtime/guest/trap.cpp)
- [Dispatcher](../../runtime/hle/svc.cpp) and [thread scheduler](../../runtime/hle/threads.cpp)
- [Title patches](../../runtime/guest/main.cpp), [interpolation](../../runtime/hle/interp.cpp) and [renderer flags](../../runtime/pica/replay/pipeline.h)
