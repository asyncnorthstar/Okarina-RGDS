# Host toolchain: what a host needs, and how each tool must be invoked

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

## The Android tools: where they are and how they are driven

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

Publish only `build/release/oot3d-builder.apk`
after a successful run. The script runs `apksigner verify --print-certs` before
publishing that file. These are the certificate digests for the published v0.0.1 and
v0.0.2 APKs and the dedicated v0.0.3 release signer.

| Release | Certificate SHA-256 |
| --- | --- |
| v0.0.1 | `626305a8e1477f2754011df37d23aa0acf0d254d8f72410c7145dc9047c00577` |
| v0.0.2 | `3d7c49b6081c4d1f8e2365e8940c534857c684370ac626826dadbf70218680c2` |
| v0.0.3 onward | `5183a6c0ceb86cf6d8088e216490b1fd1a76253749daa95110ef8bc8cb100ad5` |

Android requires a reinstall when the signing certificate changes.
For future releases, test `adb install -r` over the previous release on a test
device and verify the original install time and data directory are preserved.

For development use `sh builder-apk/build.sh --debug <development-template.apk> <out-dir>`
with the `dev.okarina.s36game` template described in the script. This uses the local
debug keystore. Test on a device without the release builder since both use the same
builder package. `sh tests/run.sh builder-apk tools` uses disposable credentials and
a temporary copy of the script with a test certificate pin.

## The guest process: build, run, test

| Command | What it does | Verdict line |
| --- | --- | --- |
| `sh tools/build-guest.sh [out-dir]` | builds the 32-bit guest process (`runtime/guest` + `runtime/hle`) with the NDK | `GUEST BUILD: PASS <path>` |
| `sh tools/build-guest64.sh [out-dir]` | builds the 64-bit guest process, which translates the game's code (`runtime/guest64` + `runtime/guest` + `runtime/hle`) | `GUEST64 BUILD: PASS <path>` |
| `sh tests/guest/build.sh <out-dir>` | builds the synthetic ARMv6K test programs | `GUEST FIXTURES: PASS <path>` |
| `sh tests/guest/build.sh <out-dir> --apk` | builds only the boundary drawing program for the development APK | `GUEST FIXTURES: PASS <path>` |
| `sh tests/guest/build.sh <out-dir> --save-quit` | builds the two programs for the save-on-quit test | `GUEST FIXTURES: PASS <path>` |
| `sh tools/run-guest.sh <image.elf> [seconds] [guest]` | runs the guest process on this host under `qemu-arm` (the 64-bit guest under `qemu-aarch64`), in a pid namespace, with a time limit | the guest's exit code; 137 if the limit killed it |

Three things about this that cost time once and need not again:

1. **`unshare` is not optional.** The 32-bit C library aborts when its process id is above
   65535 ("32 bit bionic libc only accepts pid <= 65535"), and a desktop is past that.
   `tools/run-guest.sh` starts the guest in a private pid namespace.
2. **`timeout` must be a child of the namespace's first process.** As that first process
   it exits 125 without running anything; outside the namespace it cannot kill the guest.
   The script has the working form.
3. **`qemu-arm` here is not the oracle and takes no `-cpu`.** The guest process itself is
   ARMv7 code from the NDK, so it runs under `qemu-arm`'s default CPU. `-cpu arm11mpcore`
   is only for programs that must be pure ARMv6K (next section, and spike S7).

A guest program that crashes through `tools/run-guest.sh` writes no core file (`ulimit -c 0`); a
bare `qemu-arm` run would leave a `qemu_*.core` file in the current directory, which is gitignored.

## The oracle: how to invoke it

```
qemu-arm -cpu arm11mpcore ./prog.arm
```

Two things are load-bearing, and both were measured rather than assumed:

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
