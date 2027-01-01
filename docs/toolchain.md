# Build and test Okarina RGDS

| Task | Instructions |
| --- | --- |
| Prepare the host | [Host tools](#host-tools) and [Android SDK and NDK](#android-tools) |
| Build and run the guest | [Host build and ROM import](#try-it), [guest commands](#guest-commands) and [ARM11 instruction checks](#arm11-instruction-checks) |
| Check a change | [Preflight](#checking-your-work), [CPU limits](#local-preflight-cpu-use), [compiler cache](#compiler-cache) and [shader cache](#host-shader-cache) |
| Build for Android | [Standalone launcher](#standalone-android-launcher), [game APK](#build-the-game-apk-with-the-cli) and [builder signing](#signing-the-android-builder) |
| Build for BananaOS | [Linux package](#linux-bananaos), [RG DS Plus tests](#tests-on-the-rg-ds-plus) and [acceptance runs](#acceptance-runs) |
| Check the design or a result | [Technical references](#where-to-read-next) and [test procedures](experiments/index.md) |

Use the [installation instructions](../README.md#install) to play a release.
The [porting wiki](architecture/README.md#overview) describes how the guest and app run on each handheld.
Follow the [clean-room rules](architecture/10-method.md#the-clean-room) for all development.

## Host tools

Set up on Fedora 45 on 2026-12-13. Versions are what the tool prints.

```bash
sudo dnf install cmake ninja-build gcc-c++ make binutils podman qemu-user qemu-user-static-aarch64 \
  java-25-openjdk-devel vulkan-loader-devel vulkan-headers mesa-vulkan-drivers glslang python3-cryptography zip tmux rsync \
  cairo freetype harfbuzz
```

On Debian or Ubuntu, install `libvulkan-dev libvulkan1 mesa-vulkan-drivers glslang-tools`
for the graphics tests. Run `sh tests/run.sh pica` after building. No window system is required.

The host tests and both device builds use Cairo, FreeType with WOFF2 support and
HarfBuzz. Install `libcairo2 libfreetype6 libharfbuzz0b` on Debian or Ubuntu.
The host compiler (`HOSTCXX`, default `c++`) builds the launcher font generator.
It reads Cinzel and Geist from `site/fonts` and embeds the resulting masks in
the APK and BananaOS installer. The handheld does not need these font libraries.

| Tool | Version or requirement | Needed by |
| --- | --- | --- |
| `g++` | 16.2.1 (Red Hat 16.2.1-3) | `romtool`, the renderer, the host tests |
| `cmake` / `ninja` | 4.3.0 / 1.13.2 | build |
| `python3` with `cryptography` | 50.0.0 | fixtures, gates, the builder's signing |
| `qemu-arm`, `qemu-aarch64` (`qemu-user`) | 11.1.3 | the guests on the host (`tools/run-guest.sh`) |
| `podman` with `qemu-user-static-aarch64` | 6.2.1 | the arm64 container of `tools/linux/build.sh` (`--image` makes it once) |
| Vulkan loader and headers including Vulkan-Hpp | Graphics queue with D24S8 | Headless replay and renderer tests. CI uses Mesa Lavapipe. |
| `glslangValidator` | Vulkan mode (`-V`) | Compile GLSL 450 to SPIR-V for host replay and player builds |
| JDK (`java-25-openjdk-devel`) | `javac` 25.0.5 | the APKs (`app/build.sh`, `builder-apk/build.sh`; both compile with `--release 11`) |
| Android build-tools | 35.0.0 | `aapt2`, `d8`, `zipalign`, `apksigner` |
| Android platform | `android-34` | `android.jar` |
| Android NDK | 27.2.12479018 (r27c) | the guest (32-bit) and the app's library |
| Android platform-tools | `adb` 1.0.41 | Android on RG DS and RG DDS |

Optional, each a named skip or one failing check without it: `strace` (three save-kill checks of
`tests/guest`), the address sanitizer's runtime `libasan`/`libubsan` (one run of `tests/pica`),
`PySide6` for python3 (the builder's window, `tests/builder`).

## Try it

Run the commands from the repository root. The host build needs a C++20 compiler, CMake and Ninja.
Install the [Android tools](#android-tools) for the guests and app.

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
sh tools/build-guest.sh
```

For the game test, set `ROM` to your decrypted USA Rev 1, EUR or JPN image (`.cci` or `.3ds`).
Keep the image, extracted files and save data out of Git.

```bash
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
```

The guest stops after 60 frames. See the [output contract](guest-process.md#3-output-contract) for exit codes.

## Checking your work

```sh
sh tools/preflight.sh --fast       # before a commit
sh tools/preflight.sh              # before a push or merge
sh tools/install-hooks.sh          # optional: the fast stage on commit, the full stage on push
```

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
See [local CPU limits](#local-preflight-cpu-use) and the
[host shader cache](#host-shader-cache) for the defaults and overrides.
To limit the number of compilers per build separately, set `OKARINA_JOBS` to a positive integer.

The same files need no second run. The full level covers the fast one, so leave the fast one out
when the full one runs right before or after the commit. After a merge, `git diff --quiet BRANCH main`
tells whether `main` now equals the branch's tip; if it does and the full level passed there, the
merge is checked. If `main` had moved, run the full level again. A release always gets its own run.

Preflight stops if the build fails or a required executable is missing. It checks each
test and guard script's exit code and final verdict line. `.github/workflows/ci.yml` calls
the full stage on pushes to `main`, pull requests and manual runs, including Markdown-only
changes. CI fetches the full history for the [history guard](architecture/10-method.md#game-data-stays-out).

Use the [device tests](experiments/index.md#host-first-then-the-device) to check playback, controls and performance.

### Optional reference checks

The default preflight does not include these five checks.
To add all five checks to the full preflight, use `PREFLIGHT_REFERENCES=1 sh tools/preflight.sh`.
If reference data is missing, the `skip` message identifies the missing input.

| Check | Local data |
| --- | --- |
| PICA register names | The 3dbrew page at `docs/reference/GPU_Internal Registers - 3dbrew.html` |
| Host pictures | `HOST_SET` for the directory with [accepted pictures](experiments/index.md#reference-frames) from the host renderer |
| Device pictures | `DEVICE_FRAMES` for the screenshot directory. Use `DEVICE_SET` to change the set of accepted pictures. |
| Title pictures from Azahar | `REF` for the directory that contains `azahar-title/` |
| Savestate on the menu route | `SAVE` for the directory that contains `savedata/save00.bin` |

The last four checks are part of the ROM stage.
To add one of them without `PREFLIGHT_REFERENCES`, set the applicable variable (`HOST_SET`, `DEVICE_FRAMES`, `REF` or `SAVE`).

## Compiler cache

When `ccache` is on PATH, `tools/compile.sh` uses it for host CMake targets, the
PICA sanitizer build, the Linux player objects, the NDK guests, the APK native library
and the synthetic guest C programs. An explicit CMake C++ launcher takes precedence. Without ccache the
launcher runs the compiler directly. Linking and test execution always stay outside
the cache.

The default directory is `build/ccache`. Set `CCACHE_DIR` to an absolute path to
share a cache or isolate a measurement. Inspect the default with
`CCACHE_DIR="$PWD/build/ccache" ccache -s`. Use `CCACHE_DISABLE=1` to bypass caching.

## Local preflight CPU use

Both stages of `sh tools/preflight.sh`, including Git hooks, use the first four logical
CPUs allowed to the calling process on Linux. Child processes inherit the CPU affinity
and a nice value of at least 10. With four CPUs, Full runs two fixture areas at once.
It starts the app and guest areas first. There are up to four workers for independent
app cases and two for synthetic 32-bit guest programs. Set `APP_JOBS` and `GUEST_JOBS`
to change these limits. Display timing tests keep their own schedule.
With at least two CPUs and two build jobs, PICA can run the fragment tests alongside
the other host programs. Set `AREA_SERIAL=1` to run the areas in sequence and keep the
PICA programs in source order. The APK and ROM stages can overlap with the fixtures.

Use `PREFLIGHT_CPUS=2 sh tools/preflight.sh` for a smaller limit or set it to `8` for
a larger one. Export the variable in the shell that runs Git to apply it to hooks.
`PREFLIGHT_CPUS=0` or a nonempty `CI` leaves affinity, priority and parallelism unchanged.
A busy host can extend elapsed time because other work has priority.

When the selection includes PICA, preflight builds and runs a small program with
the address and undefined behavior sanitizers before the main build. Missing sanitizer
support is a named skip. A runtime failure stops the run. If LeakSanitizer reports
that it cannot run under ptrace, run preflight on a host without that restriction.

## Host shader cache

Local preflight runs that include PICA store compiled SPIR-V in
`$BUILD/preflight-shaders/` (default `build/preflight-shaders/`). Preflight identifies the
compiler and its linked libraries with `ldd` and SHA-256. If that fails, it disables reuse.
The host renderer also checks the arguments, shader stage and complete GLSL source.
A damaged entry causes a fresh compile. The Vulkan draws and output comparisons still
run every time.

Use `PREFLIGHT_SHADER_CACHE=0 sh tools/preflight.sh` for a fresh compilation.
CI always compiles the shaders. The cache is safe to remove between runs.

## Linux (BananaOS)

Install `glslangValidator`, `curl`, GNU tar, xz, binutils, `libcairo.so.2` and Nimbus Sans
on the host. On Debian the last two packages are `libcairo2` and `fonts-urw-base35`.
The host C++ compiler (`HOSTCXX`, default `c++`) builds the HUD artwork generator.
Only the generated artwork goes into the Linux player. Use the same font for repeatable button labels.
Build the arm64 image once with `sh tools/linux/build.sh --image`.
From the repository root run

```sh
sh tools/linux/package.sh
```

This builds the Vulkan player and its guest and writes one installer for RG DS and RG DS Plus,
`build/linux-release/Okarina.sh`.
Use `sh tools/linux/package.sh --bin build/linux-arm64` after a separate
`sh tools/linux/build.sh`. The installer draws directly through DRM.
The player links Vulkan, DRM and ALSA. Vulkan writes linear DMA-BUFs for DRM/KMS.

For Vulkan, the NDK's host Clang targets Linux using the arm64 image's
headers. The first build fetches pinned Debian arm64 archives under
`build/linux-vulkan/deb/`. For an offline build put the filenames listed
in [arm64.sha256](../tools/linux/vulkan/arm64.sha256) there first. The
build checks each digest before extraction. PanVK 26.1.6 and its private
loader are scoped to the Vulkan player. The package includes the Debian
copyright notices. The player embeds the composition shaders and builds without a
ROM catalogue. The Linux player [generates its catalogue](architecture/12-vulkan.md#preparation-in-the-linux-package)
from the imported game (USA, EUR or JPN) before play and learns additional variants on the device. See the
[Vulkan measurements](../tools/linux/vulkan/README.md#savestates-on-the-plus-2026-12-23).

### Tests on the RG DS Plus

On the RG DS Plus, keep the [main save and its backups](../AGENTS.md#rules-that-do-not-bend)
read-only. Run tests only in `/data/okarina/replay/<tag>/` with a separate copy of the
save and isolated caches. Check the target before writing.

The default SSH host is `banana`. Set `PLUS` to select a different host.
Check the installed version with `sh tools/linux/play.sh status`.
To install a new package, use `sh tools/linux/play.sh install`.

Replace `RUN` with the recording directory name and `NAME` with a label for this replay.

```bash
sh tools/linux/play.sh replay build/plus-runs/RUN NAME
```

`replay` runs a fetched recording in `/data/okarina/replay/<tag>/` without anyone at the device. It accepts extra
options for an A/B comparison and reports the exit message, game speed and memory use.

For a slowdown or sound dropout at a known point, use
[short replays from a savestate](architecture/09-performance.md#short-replays-from-a-savestate)
by default. [Save the approach once](savestate.md#replaying-recorded-input-from-a-savestate-on-the-plus)
and replay the same critical frames for each change.

### Acceptance runs

The [acceptance tests](experiments/09-performance.md#the-ship-gate-on-the-rg-ds-plus) use the installed version.
The maintainer plays the P6 run. The other tests use replays.

```bash
sh tools/linux/accept.sh rate --room 21     # P1: 12 replays, about an hour
sh tools/linux/accept.sh first --room 21    # P5: a first start with empty shader caches
sh tools/linux/accept.sh heat --room 21     # P2, P3, P7: about 26 minutes; run it once on the
                                            # charger and once on battery
sh tools/linux/accept.sh report             # report the available results
```

`--room` is the room's temperature in °C; leave it out when nobody read it. The runs are kept in
`build/plus-runs/accept/<time>-<kind>/`, with the conditions in `conditions.txt`. `first` saves
pictures of the panels there; look at them and write `yes` or `no` into `text-seen.txt`. From
another worktree, set `PLAY_OUT` to the folder that holds the recordings.

### Record a session with the maintainer

**`start` uses the active player profile, including its saves and caches.**
Use `replay` for isolated tests. Tell the maintainer before a played session.
The maintainer must be at the device.

`sh tools/linux/play.sh start NAME` starts the game through the BananaOS menu with the player's clock profile.
The script leaves the menu running and records memory use every 10 seconds.
Hold Home for 1.5 seconds to end the session.
The script copies `play.input`, the initial save, `guest.log`, the game log and memory samples to
`build/plus-runs/<time>-NAME/`. Keep this directory out of Git.

For P6, the maintainer plays for about 20 minutes with the session name `accept-played`.
Only after the maintainer confirms the result, record it with
`sh tools/linux/accept.sh report --played ok` or replace `ok` with a quoted description of the problem.

## Android tools

Everything is under `~/Tools/android-sdk` (not on `PATH`; `adb` is
`~/Tools/android-sdk/platform-tools/adb`). Installed without root:

```bash
mkdir -p ~/Tools/android-sdk/cmdline-tools
curl -fsSLO https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip
unzip commandlinetools-linux-11076708_latest.zip && mv cmdline-tools ~/Tools/android-sdk/cmdline-tools/latest
~/Tools/android-sdk/cmdline-tools/latest/bin/sdkmanager --sdk_root=$HOME/Tools/android-sdk --licenses
~/Tools/android-sdk/cmdline-tools/latest/bin/sdkmanager --sdk_root=$HOME/Tools/android-sdk \
  platform-tools "build-tools;35.0.0" "platforms;android-34" "ndk;27.2.12479018"
```

**A static 32-bit executable must target the device's API level.** Built with
`armv7a-linux-androideabi26-clang -static` it aborts at start ("TLS segment is
underaligned"); `androideabi34` works.

Install `glslangValidator` on the host for the composition shaders.
Build the app with `sh app/build.sh <out-dir>`. The script uses the NDK's
`ndk-build` and bundled shaderc sources to build the arm64 static shader compiler
in `build/android-shaderc/`. It then invokes Clang directly and links the app
against the Android Vulkan loader. The first build takes longer. The developer APK
and game template share the shaderc build.

For the development APK, use `sh app/build.sh build/app` and [the device script](../app/push-game.sh).

### Standalone Android launcher

Run `sh app/build.sh --launcher --version-code 1 build/android-launcher`.
The test APK at `build/android-launcher/Okarina.apk` uses the local SDK debug
certificate. It has its own package, `dev.okarina.launcher`, and uses the
player build with both guests. For distribution, sign the unsigned
`build/android-launcher/aligned.apk` with a stable release key, verify the
signature and alignment, and name the result `Okarina.apk`. Increment the
version code for each release. An installation signed with the test key
needs to be removed before switching to a different signing key.

### Signing the Android builder

The default `builder-apk/build.sh` command builds a release. Its certificate must
match the SHA-256 digest in the script. Keep the keystore, both password files
and their backups outside the checkout. Restrict access to the release account.
Use separate files with one password line each, even if both passwords are the
same. Only paths and the alias belong in the environment. Never paste passwords
or private keys into commands, logs or issues.

```sh
dir="$HOME/.local/share/okarina-rgds/builder-release"
export BUILDER_KEYSTORE="$dir/builder.p12"
export BUILDER_KEY_ALIAS=builder
export BUILDER_STORE_PASS_FILE="$dir/store-password"
export BUILDER_KEY_PASS_FILE="$dir/key-password"
sh app/build.sh --template build/template
sh builder-apk/build.sh build/template/oot3d-template.apk build/release
```

The release host uses a PKCS#12 keystore with alias `builder`. The two password
files contain the same password. Keep the directory mode at 0700 and the files at
0600. Store an encrypted offline backup of the keystore and retain its password
separately. Verify a restore against the public fingerprint below before relying
on the backup. Never regenerate the key for a new build machine.

The script runs `apksigner verify --print-certs` before it writes `build/release/oot3d-builder.apk`.
The SHA-256 digest of the builder certificate must be
`5183a6c0ceb86cf6d8088e216490b1fd1a76253749daa95110ef8bc8cb100ad5`.

For a builder update test, use `adb install -r` on a test device.
Make sure that Android keeps the same installation time and data directory.

For development use `sh builder-apk/build.sh --debug <development-template.apk> <out-dir>`
with the `dev.okarina.s36game` template described in the script. This uses the local
debug keystore. Test on a device without the release builder since both use the same
builder package. `sh tests/run.sh builder-apk tools` uses disposable credentials and
a temporary copy of the script with a test certificate pin.

## Build the game APK with the CLI

Follow the [CLI build steps](../README.md#build-the-android-game-apk-with-the-cli).
This section covers options and the signing key.

### Settings

Add these options to the `build` command. Use `--help` to see all options.

| Option | Values | Default |
| --- | --- | --- |
| `--resolution` | `2x`, `native`, `1x` | `2x` |
| `--aspect-4-3` / `--no-aspect-4-3` | top screen on the full panel, or the 3DS shape | on |
| `--gyro` / `--no-gyro` | aim by motion | on |
| `--gyro-sens` | sensitivity in percent, 1 to 1000 | `100` |
| `--gyro-invert` | `none`, `yaw`, `pitch`, `both` | `none` |
| `--counter` / `--no-counter` | frame counter at startup | off |

### Signing key

The first CLI build creates a signing key in `~/.config/oot3d-builder/` by default. Keep this key. A new build with the same key installs as an update.

Only uninstall the game if its signing key differs from the CLI key, for example when
switching from the Android builder. Back up `Okarina-RGDS` first and keep it in place.
Saves and save states stay there. This command removes the game and its private settings.

```bash
adb uninstall dev.okarina.game
```

## Guest commands

| Command | What it does | Verdict line |
| --- | --- | --- |
| `sh tools/build-guest.sh [out-dir]` | builds the 32-bit guest process (`runtime/guest` + `runtime/hle`) with the NDK | `GUEST BUILD: PASS <path>` |
| `sh tools/build-guest64.sh [out-dir]` | builds the 64-bit guest process, which translates the game's code (`runtime/guest64` + `runtime/guest` + `runtime/hle`) | `GUEST64 BUILD: PASS <path>` |
| `sh tests/guest/build.sh <out-dir>` | builds the synthetic ARMv6K test programs | `GUEST FIXTURES: PASS <path>` |
| `sh tests/guest/build.sh <out-dir> --apk` | builds only the boundary drawing program for the development APK | `GUEST FIXTURES: PASS <path>` |
| `sh tests/guest/build.sh <out-dir> --save-quit` | builds the two programs for the save-on-quit test | `GUEST FIXTURES: PASS <path>` |
| `sh tools/run-guest.sh <image.elf> [seconds] [guest]` | runs the guest process on this host under `qemu-arm` (the 64-bit guest under `qemu-aarch64`), in a pid namespace, with a time limit | the guest's exit code; 137 if the limit killed it |

The runner handles three host requirements.

1. **`unshare` is not optional.** The 32-bit C library aborts when its process id is above
   65535 ("32 bit bionic libc only accepts pid <= 65535"), and a desktop is past that.
   `tools/run-guest.sh` starts the guest in a private pid namespace.
2. **`timeout` must be a child of the namespace's first process.** As that first process
   it exits 125 without running anything; outside the namespace it cannot kill the guest.
   The script has the working form.
3. **`qemu-arm` here is not the oracle and takes no `-cpu`.** The guest process itself is
   ARMv7 code from the NDK, so it runs under `qemu-arm`'s default CPU. `-cpu arm11mpcore`
   is only for programs that must be pure ARMv6K (see [ARM11 instruction checks](#arm11-instruction-checks)).

A guest program that crashes through `tools/run-guest.sh` writes no core file (`ulimit -c 0`); a
bare `qemu-arm` run would leave a `qemu_*.core` file in the current directory, which is gitignored.

## ARM11 instruction checks

```
qemu-arm -cpu arm11mpcore ./prog.arm
```

Use these settings to reproduce the original instruction checks.

1. **Pin `-cpu`.** The default CPU accepts instruction encodings the 3DS's ARM11
   MPCore must fault on. A hand-encoded `udiv` — ARMv7-A only, absent from
   ARMv6K — traps as an illegal instruction under `-cpu arm11mpcore` and under
   `-cpu arm1176`, and executes normally under the default and under
   `-cpu cortex-a15`. An unpinned oracle would therefore *bless* instructions the
   device cannot run, which is the failure mode a differential test exists to
   catch. `arm11mpcore` is the closest available model to the target (the 3DS
   CPU is an ARM11 MPCore, ledger A16).
2. **The binary must be executable.** `qemu-arm` on a non-executable file exits 1
   with no diagnostic at all — no message on either stream, and `-strace` prints
   nothing. `chmod +x` is the whole fix. A harness that reads a silent exit 1 as
   "the instruction behaved differently" would report a false mismatch; treat a
   silent 1 as a harness bug.

It had one caller, the frozen recompiler's differential test (`recomp/diff_test`, in the git
history up to commit `5a2bb03`); nothing in the tree calls it today.

What the oracle does **not** settle: it emulates a Linux ARM user process, so its
syscall surface is Linux, not the 3DS's. It is an oracle for instruction
semantics and for register/branch behaviour, not for HLE (`svc`) results.

## Where to read next

| File | What it gives you |
| --- | --- |
| [Porting wiki](architecture/README.md) | 3DS interfaces and the port for RG DS and RG DS Plus |
| [Experiments](experiments/index.md) | Test procedures, measurements and device comparisons |
| [Method](architecture/10-method.md) | Clean-room rules, game data and STOP lines |
| [Guest process](guest-process.md) | Loader, instruction rewriting, memory map and threads |
| [Kernel calls and services](hle-services.md) | Game requests and call sites. Run `python3 tools/hle-status.py` for handler status. |
| [PICA capture](pica-capture.md) | Command recordings for `pica-replay` |
| [Savestates](savestate.md) | File formats and the load procedure |
| [APK builder](builder.md) | APK packaging and import on the device |
| [Handheld measurements](experiments/03-rg-ds.md) | RG DS, RG DDS and RG DS Plus hardware, firmware and ADB checks |
| [Panel layout](architecture/08-boundary-and-app.md#the-two-panels) | Render sizes and display scaling on RG DS and RG DS Plus |
| [ROM layout](rom-layout.md) | Verified `.cci` offsets and ExeFS, RomFS and FST structures |

For playthrough coverage and unresolved issues, see [open points](open-points.md).
The [RG DS trials](experiments/09-performance.md#the-result) reached 30 FPS in three scenes on 2026-12-02.
The [RG DDS tests](savestate.md#checked-on-the-rg-dds) covered savestates on 2026-12-19.

See the [license](../LICENSE) and [game data requirements](../README.md#legal).
