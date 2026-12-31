# Okarina RGDS

Clean-room native port of **The Legend of Zelda: Ocarina of Time 3D**
(Nintendo 3DS, USA Rev 1, EUR or JPN) for **Android** and **Linux (BananaOS)**.
Android uses `Okarina.apk` on RG DS and RG DDS. Linux uses `Okarina.sh` on RG DS
and RG DS Plus. The CPU of the RG DS and the RG DS Plus executes the game's own 32-bit ARM
code directly. The RG DDS's CPU cannot, so our own translator turns that code into 64-bit ARM code
there.

Our own stack: a loader that maps the game's program where the 3DS maps it, a
hand-written HLE layer for the 3DS kernel and services, and a PICA200 command-stream
translator. Both players use [Vulkan](architecture/12-vulkan.md) for rendering and
presentation. Host tests use the [headless Vulkan reference](architecture/06-graphics.md#development-on-the-host-first).
The port is written from hardware documentation and from
behaviour notes. No 3DS recompilation or decompilation project is used, and nobody who
writes the port's code reads emulator source: a separate oracle agent may read Azahar's
and hands on only notes in its own words (`docs/architecture/10-method.md`).

---

## Status

- **The game plays on the RG DS.** A small 32-bit process maps the decoded program at the
  addresses the 3DS uses and runs it (`docs/guest-process.md`). Our implementation of the 3DS
  kernel calls and services carries it, and the app draws both screens through our PICA200
  translation (`runtime/pica`), with buttons, touch, circle pad, motion, sound, saves and
  savestates (`docs/savestate.md`).
- **30 fps** in three measured scenes on the RG DS, accepted on the device on 2026-12-02.
- **Vulkan** supports 30 FPS and interpolated 60 FPS on Linux and Android.
  Players can change the frame rate in the menu.
- **Two ways to install on Android** (`docs/builder.md`): a builder on the player's computer packages
  their own dump into an APK (command line only for now), or the shell APK imports the dump on
  the device.
- **The RG DDS plays the same APK** at 3x and, by default, 60 pictures a second, with savestates
  (checked on the device on 2026-12-19, `docs/savestate.md`). Its CPU has no 32-bit state: the app
  picks the 64-bit guest there (`docs/experiments/04-native-execution.md`).
- **Linux on RG DS Plus.** One file, `Okarina.sh`, installs
  it from BananaOS's menu. Vulkan composites each panel into a linear DMA-BUF for DRM/KMS.
  See the [Vulkan measurements](experiments/12-vulkan.md).
- **Not finished:** places and events no run has reached yet, fragment lighting beyond its first
  slices.

## Try it

Requires `cmake`, `ninja`, a C++20 compiler, and your own legally obtained
decrypted dump (`.cci` or `.3ds`, USA Rev 1, EUR or JPN). The guest and the app also need the Android NDK and SDK
(`docs/toolchain.md`); without them the gate names those parts as skipped. The Linux build
for BananaOS needs `podman`.

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build

sh tools/preflight.sh --fast       # before a commit
sh tools/preflight.sh              # before a push or merge
sh tools/install-hooks.sh          # optional: the fast stage on commit, the full stage on push

ROM="Legend of Zelda, …(Rev 1).cci"
./build/romtool verif   "$ROM"                       # container + hash verification
./build/romtool list    "$ROM"                       # partitions, ExeFS, RomFS inventory
./build/romtool extract "$ROM" --out build/import    # .code/.banner/.icon/.logo + manifest
./build/romtool elf     "$ROM" --out build/import    # build/import/code.elf, the guest's program
./build/romtool romfs-range "$ROM"                   # <rom>:<offset>:<size>, the guest's --romfs
./build/romtool tree    "$ROM"                       # RomFS FST walk + its acceptance checks
./build/romtool get     "$ROM" CmbVShader.shbin --out build/import/CmbVShader.shbin

# the real program on the host (under qemu-arm), 60 frames:
sh tools/run-guest.sh build/import/code.elf 60 build/guest/guest \
  --romfs "$(./build/romtool romfs-range "$ROM")" --save-dir "$(mktemp -d)" --frames 60

sh app/build.sh build/app          # the development APK; running it on the device: app/push-game.sh
```

Everything ROM-derived lands in `build/` and stays out of git by design.

### Checking your work

**Fast** (`sh tools/preflight.sh --fast`) builds the working tree, checks the repository
and runs the test areas selected by the staged paths. It always runs `docs`, even with
an empty index diff. Unknown paths select every area. A failed Git command or an unreadable
`FAST_PATHS` file stops the run.

The `site` area checks the download page, README images and release metadata.
For app changes, Fast can run a smaller set of tests. For example, a change to
`LauncherTest.java` selects `app-launcher`. A change to `Launcher.java` selects
`app-android`, which also checks the APK template. Linux build scripts select
`app-linux-build`. A change to `app/jni/app.cpp` runs the whole `app` area and
`app-save-quit`. The latter runs as part of `guest` when that area is already selected.

To preview the selection or check a change before staging it, list one repository-relative
path per line. These commands include untracked files and both paths of a rename.

```sh
git diff --name-only --no-renames HEAD >build/paths &&
git ls-files --others --exclude-standard >>build/paths &&
sh tools/test-areas.sh --each <build/paths &&
FAST_PATHS=build/paths sh tools/preflight.sh --fast
```

**Full** (`sh tools/preflight.sh`) runs every fixture area, the working-tree and history
guards, the development APK build and the ROM stage. The ROM stage looks for the USA
dump in `romfile/`. The final line names any skipped checks, including a missing ROM.
The APK, ROM and fixture tests overlap, so their times can add up to more than the total.
See [local CPU limits](toolchain.md#local-preflight-cpu-use) and the
[host shader cache](toolchain.md#host-shader-cache) for the defaults and overrides.
To limit the number of compilers per build separately, set `OKARINA_JOBS` to a positive integer.

The same files need no second run. The full level covers the fast one, so leave the fast one out
when the full one runs right before or after the commit. After a merge, `git diff --quiet BRANCH main`
tells whether `main` now equals the branch's tip; if it does and the full level passed there, the
merge is checked. If `main` had moved, run the full level again. A release always gets its own run.

Preflight stops if the build fails or a required executable is missing. It checks each
test and guard script's exit code and final verdict line. `.github/workflows/ci.yml` calls
the full stage on pushes to `main`, pull requests and manual runs, including Markdown-only
changes. CI fetches the full history for the [history guard](architecture/10-method.md#game-data-stays-out).

A test proves the code does what it did yesterday. It does not prove the game plays well. For
that we measure on the device, and a finding there decides what we work on next.

## Linux (BananaOS)

Build [one installer](toolchain.md#linux-bananaos) for both models.
The test device is an RG DS Plus. Reach it over SSH with `ssh banana`.
The scripts take the host name from `PLUS`.

```bash
sh tools/linux/build.sh --image    # once: the arm64 Debian 12 container
sh tools/linux/package.sh          # build/linux-release/Okarina.sh, the one file a player copies

sh tools/linux/play.sh status      # what is installed, the saves, the recordings
sh tools/linux/play.sh install     # copy the package to roms/3ds and start it; press A on the device
sh tools/linux/play.sh save DIR    # keep the device's save, then put DIR's save files in
sh tools/linux/play.sh start NAME  # start the game as the menu does; play; hold home 1.5 s to end
sh tools/linux/play.sh replay build/plus-runs/RUN NAME [--lever 56]   # play a recording again
```

`start` asks BananaOS's menu to start the game, so the run gets the same clock profile and
launcher as a player's. It never stops the menu. While you play it prints one memory line every
10 seconds. When the game ends it copies the recording (`play.input`, the save the run started
from, `guest.log`), the run's log and the memory lines into `build/plus-runs/<time>-NAME/`.
That folder holds game data and stays out of git.

`replay` plays a fetched recording again without anyone at the device, with extra options for
an A/B comparison. It runs in its own folder on the device, so the player's saves and caches
are not touched, and it prints the same summary: the end line, the game's speed and the memory.

For a slowdown or sound dropout at a known point, use
[short replays from a savestate](architecture/09-performance.md#short-replays-from-a-savestate)
by default. [Save the approach once](savestate.md#replaying-recorded-input-from-a-savestate-on-the-plus)
and replay the same critical frames for each change.

The acceptance runs (`docs/experiments/09-performance.md`, "The ship gate on the RG DS Plus")
are replays too. They measure the version that is installed and install nothing:

```bash
sh tools/linux/accept.sh rate --room 21     # P1: 12 replays, about an hour
sh tools/linux/accept.sh first --room 21    # P5: a first start with empty shader caches
sh tools/linux/accept.sh heat --room 21     # P2, P3, P7: about 26 minutes; run it once on the
                                            # charger and once on battery
sh tools/linux/play.sh start accept-played  # P6: the maintainer plays for about 20 minutes
sh tools/linux/accept.sh report --played ok # P1 to P7; --played keeps the player's word on P6
sh tools/linux/accept.sh report             # the same, later
```

`--room` is the room's temperature in °C; leave it out when nobody read it. The runs are kept in
`build/plus-runs/accept/<time>-<kind>/`, with the conditions in `conditions.txt`. `first` saves
pictures of the panels there; look at them and write `yes` or `no` into `text-seen.txt`. From
another worktree, set `PLAY_OUT` to the folder that holds the recordings.

## Build the game APK with the CLI

The steps are in the [README](../README.md#for-developers-build-with-the-cli). This section gives the options and the signing key.

### Settings

Add these options to the `build` command. Use `--help` to see all options.

| Option | Values | Default |
| --- | --- | --- |
| `--resolution` | `2x`, `native`, `1x` | `2x` |
| `--aspect-4-3` / `--no-aspect-4-3` | top screen on the full panel, or the 3DS shape | on |
| `--gyro` / `--no-gyro` | aim by motion | on |
| `--gyro-sens` | sensitivity in percent, 1 to 1000 | `100` |
| `--gyro-invert` | `none`, `yaw`, `pitch`, `both` | `none` |
| `--counter` / `--no-counter` | frame counter at start (R3 toggles it) | off |

### Signing key

The first CLI build creates a signing key in `~/.config/oot3d-builder/` by default. Keep this key. A new build with the same key installs as an update.

Only uninstall the game if its signing key differs from the CLI key, for example when
switching from the Android builder. Back up `Okarina-RGDS` first and keep it in place.
Saves and save states stay there. This command removes the game and its private settings.

```bash
adb uninstall dev.okarina.game
```

## Where to read next

| File | What it gives you |
| --- | --- |
| [Porting wiki](architecture/README.md) | 3DS interfaces and the port for RG DS and RG DS Plus |
| [Experiments](experiments/index.md) | Test procedures, measurements and device comparisons |
| `docs/architecture/10-method.md` | the rules: clean room, no game data in git, stop by name instead of guessing |
| `docs/guest-process.md` | the 32-bit process that runs the game: loader, rewriting, memory map, threads |
| `docs/hle-services.md` | what the game sends each kernel call and service; status: `python3 tools/hle-status.py` |
| `docs/pica-capture.md` | the recording of a run's PICA200 commands that `pica-replay` renders |
| `docs/savestate.md` | savestates: what is written, how a state is loaded |
| `docs/builder.md` | the APK builder and the import on the device |
| `docs/device-rgds.md` | measured hardware facts of the RG DS: RK3568, Mali-G52, two independent 640×480 displays |
| `docs/rom-layout.md` | verified `.cci` offsets, ExeFS/RomFS/FST structure |
| `docs/toolchain.md` | what a host needs and how each tool must be invoked |

## Target hardware

Anbernic RG DS (`rk3568_u`, Android 14): RK3568 4×Cortex-A55, Mali-G52 2EE,
2.9 GiB RAM, and two 640×480@60 Hz panels exposed as separate Android
displays. By default the top screen is rendered at 2x with the game's view widened to
fill its 640×480 panel (letterboxed 400×240 → 1.6×, 640×384, by a setting); the bottom
screen is 320×240 → 2.0× (640×480, fullscreen, and it is the touch surface).

Anbernic RG DDS (`pineapple`, Android 16): Snapdragon SG6275P with 8 cores, Adreno 22,
7.2 GiB RAM, a 1200×720 upper and a 960×720 lower panel at 60 Hz. Both screens are drawn at 3x and
fill their panels (`docs/experiments/03-rg-ds.md`, "The RG DDS").

Anbernic RG DS Plus (BananaOS 0.7.0, kernel 7.2.7, read on 2026-12-13): the same RK3568,
981 MB RAM without swap, and two 1024×768@60 Hz panels. The
game's pictures are scaled up to the panels by factors that are not whole numbers (1.28 and
1.6). The port reads no motion sensor there yet.

## Legal

This repository ships **tooling only**. It contains no ROM, no extracted assets,
and no recompiled or decompiled game code — those are derivative works and stay
outside version control. You must supply your own copy of the game: the builder
packages it into an APK for your own use, or the shell APK imports it on the device;
neither starts the game without it. Not affiliated with or endorsed by Nintendo.

## Licence

GPL-3.0-or-later, see [LICENSE](../LICENSE). The game itself is not part of this repository.
