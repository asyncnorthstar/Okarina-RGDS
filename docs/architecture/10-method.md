# Clean-room method and implementation rules

[Porting wiki](README.md) · [Test procedures and experiments](../experiments/index.md#find-a-procedure)

Use this method when adding an instruction, kernel call, service, graphics operation or platform interface.
Identify the contract first. Keep each assumption close to the code that depends on it.

## The clean room

The port is a clean-room reimplementation. No one who writes code for it reads emulator source
code or leaked documents. We write each handler and each renderer feature from public
documentation, from the game's own behaviour, or from a behaviour note in our own words.

### Not allowed

The following sources are prohibited for anyone who writes code for the port. Do not open, quote, copy or paraphrase them.

- 3DS recompilers and recompiled ports of 3DS games;
- the source of any 3DS emulator (Citra, Azahar, Panda3DS, Corgi3DS and their forks), also as a
  snippet or a diff quoted in an issue, a linked pull request or a commit, and those projects'
  own write-ups of their internals;
- decompilations of a 3DS Zelda game, and decompiled or recompiled code of the N64 *Ocarina of
  Time* or *Majora's Mask*;
- leaked SDK code, leaked PICA200 documents, official Nintendo assembly listings.

### Allowed

- Public documentation: 3dbrew, GBATEK, the ARM Architecture Reference Manual, vendor
  documents, public PICA200 register pages, the devkitPro documentation.
- Khronos, Mesa and Linux documentation for the drivers and host interfaces.
- Saved public pages in `docs/reference/` and file format descriptions that the maintainer approved.
- The fragment-lighting papers that 3dbrew's "GPU/Fragment Lighting" page names.
- The user's own game data: the RomFS, the vertex shaders (`*.shbin`), the archives (`*.zar`).
- QEMU as a test oracle for CPU results.
- Ghidra on the game image `build/import/code.elf`.
- The installed, unchanged Azahar program as a black box (see [The oracle](#the-oracle)).
- Public pages about the game: The Cutting Room Floor's page on the game, the Citra and Azahar
  compatibility pages, and those projects' issue threads about the game (their text and logs,
  not quoted code).

When it is not clear whether a source is allowed, it is not allowed until the maintainer says so.
A person who sees forbidden code by accident stops, says so, and leaves the affected code to
someone else.

### Why

Write the implementation from the documented behaviour.
Code written while reading another project's source may be a copy of it, whatever the intent.
The rule also keeps us honest about facts. A handler built from a saved page can be checked
against that page. A handler built from memory of another program's code cannot.

### Game data stays out

Keep all game data out of the repository.

- no ROM images (`.cci`, `.cia`, `.3ds`, `.app`), no extracted assets, no `*.zar`, no
  `*.shbin`, no saves, no keys;
- no file from `build/`, which holds the game image, recordings and reference frames;
- no bytes from the game in documents, commits or test output, only offsets, types, addresses
  and counts.

Test fixtures are synthetic. A golden image in the repository comes from our own UI or from a
command list we wrote.

Run both checks from the repository root.

- `sh tools/guard-repo.sh` checks tracked names in the index, current working-tree file sizes
  and ignore rules for local dump and save folders. This is the fast pre-commit check. It
  cannot see deleted history or a staged size that differs from the working copy.
- `sh tools/guard-repo.sh --history` checks the committed tree at `HEAD` and every ancestor,
  including all sides of merges. It checks each name a blob had, even after a rename or
  deletion, and reads uncompressed sizes from Git. Findings give escaped paths and blob IDs
  without printing contents. A shallow checkout fails the check. Fetch the missing history
  with `git fetch --unshallow` before retrying.

Both checks reject game and executable extensions (including `.elf` and `.apk`), signing
files and reserved top-level paths such as `build/`, `assets/`, `romfile/` and `savefiles/`.
Project assets in other directories follow the same rules as source files. Files over
1 MiB (1,048,576 bytes) fail outside `docs/`. Saved references under `docs/` are exempt
only from the size limit. The exact names and patterns are in `tools/guard-repo.py`.

Full preflight runs both checks. CI fetches full history (`fetch-depth: 0`) for pushes to
`main`, pull requests and manual runs, including Markdown-only changes. It checks the
checked-out commit (the merge result for a pull request). For a release, check out the
release commit first. Other branches and tags outside its ancestry, reflogs, dangling
objects and submodule contents are outside the check. Names and sizes cannot identify
disguised game bytes or secrets in otherwise allowed files.

## Saved references

Save the public document before relying on a fact from it. Keep the saved page in the private working repository.
The [source list](../reference/SOURCES.md) identifies the public pages.
At the point of use, cite the page and the relevant field or passage.
A reviewer can then check the exact definition used for the implementation.

Use the following order of evidence.

1. A saved specification describes the interface.
2. The game's own call site identifies what this title requests and uses.
3. An observation of the oracle covers one input and environment.
4. An explicit assumption describes what remains unknown.

If a reference observation conflicts with a specification, follow the specification and record the conflict.

### The game as a source

Inspect the player's own decoded program in Ghidra or with `objdump`.
For a kernel call, identify which registers the game sets before the call and which it reads afterwards.
Record the image revision with each address. Static analysis establishes what a path can do.
A claim that the game takes that path needs independent evidence.

## The oracle

The project uses Azahar as a reference. The following rules separate the two roles.

### As a black box

Anyone may run the installed, unchanged Azahar program on the maintainer's ROM, a save and an input
we choose. The following output is permitted.

- its pictures, as reference frames;
- its sound, recorded at the host's audio server;
- the game's own state through Azahar's GDB stub: registers and guest memory at breakpoints on
  the game's addresses, for example a service reply as the game reads it.

Forbidden in this mode: Azahar's source, its log output (it names its source files and
describes its HLE), its built-in debug windows (they show its internal model), and its settings
as facts. A patched or rebuilt Azahar counts as reading its source.

When no page covers a fact, a fix may rely on an observation. Record it in a comment.

```
ORACLE: Azahar <version>: <what was observed, where>; flips if a page, the hardware
or the maintainer's 3DS disagrees
```

Such an observation covers the observed case only. Other inputs still stop by name.

An oracle can give a different answer from hardware when a request depends on another process.
For example, the first client of a graphics service depends on which system programs are running.
Determine what part of the reply belongs to the service contract before implementing it.

### Two teams

A reference picture can reveal a difference in fragment lighting without revealing the formula.
A separate oracle role can supply a description of the behaviour. The following restrictions apply.

| | The oracle role | Everyone else |
| --- | --- | --- |
| reads Azahar's source, logs, debug windows | yes | never |
| may build its own instrumented Azahar | yes, in its own tree, never in git | no |
| writes | only behaviour notes | code, tests, docs |
| reads the notes | yes | yes |

A behaviour note says what the hardware does, in our own words: formulas, value ranges,
bit layouts, orders of operations, edge cases. It marks each fact `observed`, `read` (it is
what Azahar does, and Azahar may be wrong) or `page`. It contains no code, no pseudo-code that
follows Azahar's structure, and no Azahar names, files or line numbers.

Keep the notes in the private working repository. Cite the relevant section in the implementation.

```
// ORACLE-NOTE: docs/oracle/fragment-lighting.md §4
```

A person who has read Azahar's source writes no code in this repository afterwards. The oracle's source tree stays separate from the port.

## Reference frames

Use the same game state and input on both systems. Compare the same moment on the top and bottom screens.
Identify the guest frame, camera, scale and orientation. Retain the original reference separately from the port's output.
A reference made with the oracle belongs under `build/reference/`.
An accepted picture of the port can become a local regression reference under `build/golden/`.
Keep both sets out of Git. The [comparison procedure](../experiments/index.md#reference-frames)
describes the tools and the acceptance rules.

## The STOP line

The guest ends the run when it encounters an unsupported kernel call, service request or instruction.
For example, the USA Rev 1 image contains an `UnmapMemoryBlock` call without a handler.
If the game reaches that call, the line includes the address of the call site.

```text
guest: STOP unimplemented svc 0x20 UnmapMemoryBlock at site 0x<address>
```

The renderer identifies the operation and frame. For example, a list without a final command can produce this line.

```text
pica: STOP list without FINALIZE frame 3
```

Host tests and developer builds stop on unsupported rendering operations.
In [player mode](06-graphics.md#effects-the-renderer-does-not-have), the renderer can omit a valid draw with unsupported state.
It logs the cause and displays `Part of the picture is missing.` A malformed command, a Vulkan failure or a guest STOP still ends the run.

A guessed reply can cause a failure long after the call that supplied it.
Keep the first unsupported operation visible. Include the service, request and parameter that the handler rejected.

## Implementing an interface

1. **Identify the caller.** Start at the earliest unsupported operation. For a service, follow the handle from its creation to the command buffer. For a draw, identify the register state and memory ranges it uses.
2. **Describe the result.** Find the return registers, modified memory, handles, side effects and events. A successful return without a required signal can block a waiting thread.
3. **Implement the supported case.** Validate lengths, address ranges and modes before changing state. Keep unsupported combinations visible through a named STOP.
4. **Preserve ordering.** Establish when a change becomes visible to the next reader. Check thread wake-ups, input sampling, save commits and ownership of shared buffers.
5. **Connect the device.** Use the [platform interfaces](03-rg-ds.md) of the installed package. Follow a touch from the lower panel to the game and a picture back to each physical panel.
6. **Check the result at both ends.** A completed command can still produce the wrong colour, orientation or sound. Check the user-visible result and the state consumed by the next operation.

See [adding a handler](05-hle-kernel-and-services.md#adding-a-handler) and
[bringing up a Vulkan pass](12-vulkan.md#bring-up-one-pass) for subsystem details.

### Assumptions

Use the following form for an assumption in code.

```
// ASSUMPTION: <fact>; flips if <what>
```

The "flips if" part names the evidence that would make it false. A reader can then check the
condition instead of trusting the claim.
