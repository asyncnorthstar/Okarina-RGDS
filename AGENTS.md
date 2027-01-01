# Okarina RGDS

A native port of *Ocarina of Time 3D* (3DS, `CTR-P-AQEE` Rev 1) for Android and Linux.
Choose the package by operating system. Android uses Okarina.apk on RG DS and RG DDS.
Linux (BananaOS) uses Okarina.sh on RG DS and RG DS Plus. The RG DS and RG DS Plus run
the game's 32-bit ARM code directly. The RG DDS uses our 64-bit translator.
We write the 3DS kernel and services, and a PICA200 to Vulkan renderer.

The goal is a game a player can install, start and play without trouble: a steady 30 pictures
a second, no crashes, no picture errors, no stutter. The RG DS Plus comes first.

Talk to the maintainer in German. Code, comments, commit messages and docs are English.

## Rules that do not bend

1. **Clean room.** Nobody who writes port code reads emulator source (Citra, Azahar, Panda3DS),
   3DS recompilers, Zelda decompilations, or leaked SDK and PICA documents. Allowed: 3dbrew,
   GBATEK, ARM, Khronos, Mesa and Linux documentation, our own ROM, and Azahar as an unchanged
   program whose output we look at.
   Allowed: saved public pages in `docs/reference/`, file
   format descriptions the maintainer approved, our own game image in
   Ghidra, and Azahar. `docs/architecture/10-method.md` has the full rule.
2. **No game data in git.** ROMs (`romfile/`), saves (`savefiles/`), anything extracted, and all
   of `build/` stay out. `sh tools/guard-repo.sh` checks it. The signing key (`*.pem`) too.
3. **Stop by name, never guess.** What the port does not implement ends the run with a line that
   names it (`pica: STOP ...`). Do not paper over a STOP with a plausible default.
4. **Commit only when asked**, on a branch, never on `main`.
5. **Protect the maintainer's main save on the RG DS Plus (`banana`).** Never delete,
   move or overwrite `/data/okarina/<build>/save/` or its contents, even temporarily.
   Never run `play.sh save` on the Plus. All modes replace the active save.
   Keep every `Hauptspielstand-*` backup in `~/Dokumente/Okarina-Backups/RG-DS-Plus/`
   and `savefiles/RG-DS-Plus/` permanently. Treat the originals and backups as read-only.

## Layout

| Path | What it is |
| --- | --- |
| `runtime/guest`, `runtime/hle` | the 32-bit process: loader, kernel calls, services, DSP |
| `runtime/guest64` | the translator of the 64-bit guest, for devices without a 32-bit CPU state (RG DDS) |
| `runtime/pica` | the PICA200 command processor and its Vulkan renderer (`replay/`) |
| `runtime/shared/boundary.h` | the shared file between the guest and the app |
| `app/jni` | the 64-bit app's core, shared by Android and Linux |
| `app/linux` | `okarina-linux`: DRM/KMS, ALSA, evdev |
| `tools/linux` | cross-build, package, and `play.sh` for BananaOS |
| `romtool`, `builder`, `builder-apk` | ROM import, the APK builder |
| [Porting wiki](docs/architecture/README.md) | Read the chapter for the area you plan to change. |
| [Experiments and test results](docs/experiments/index.md) | Test procedures, measurements and device comparisons |

## Build and check

Always use the `$ste-docs-en` skill when you change `README.md`.

**v0.1.0 is the first public release.** Start the public release history at v0.1.0.
Treat earlier tags as internal builds. Keep their identifiers in test records.
Omit migration instructions and update warnings for those builds from the README,
website, screenshots and release notes.

Before every merge into `main`, compare `README.md` with all changes on the branch.
Check the downloads, supported devices, installation, controls, settings, saves and build instructions.
If an update changes the requirements, installation or first start, update `docs/quickstart.md`,
the Quick start section in `site/index.html` and its translations in `site/locales/` together.
Keep the quick start free of screenshots and Okarina version numbers.
If anything is missing or out of date, update the affected sections on the branch before the full preflight.
Distinguish features in development from those in the linked release.
In the PR or merge summary, state what changed in the README or why no update was necessary.

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build
sh tools/preflight.sh --fast     # before a commit: build, guard, the areas the staged change touches
sh tools/preflight.sh            # before a merge: everything, about 6 minutes
sh tests/run.sh app tools        # single areas: romtool pica docs app builder builder-apk guest guest64 boundary tools
```

`docs/toolchain.md` lists what the host needs. The Android SDK and NDK are in
`~/Tools/android-sdk`, not on `PATH`. `tests/builder` fails without PySide6; that is known.

## Linux test device (RG DS Plus)

Reached with `ssh banana`. RK3568, 981 MB RAM, no swap, PanVK (Vulkan), two 1024×768
panels. Memory is the tight resource.

```bash
sh tools/linux/build.sh && sh tools/linux/package.sh   # build/linux-release/Okarina.sh
sh tools/linux/play.sh install                         # unpack it on the device over SSH
sh tools/linux/play.sh status
sh tools/linux/play.sh start NAME                      # the maintainer plays; home key 1.5 s ends
sh tools/linux/play.sh replay build/plus-runs/RUN NAME [okarina-linux options]
python3 tools/boss.py                                  # a window: pick a boss, fight it on the Plus
```

- Recordings and replays land in `build/plus-runs/`. Three played scenes from 2026-12-13 are
  there: `kokiri`, `hyrule`, `boss`. A replay needs nobody at the device.
- Never stop BananaOS's menu or any process we did not start. `play.sh` starts the game by
  writing its path into `/run/banana/launch`, which the menu reads.
- Run tests and experiments only in `/data/okarina/replay/<tag>/` with separate copies
  of saves and isolated caches. Verify the target before writing.
- A played run needs the maintainer at the device. Say so before you start one.

The RG DS running Android is reached with `~/Tools/android-sdk/platform-tools/adb`.

## How we work

- A finding on the device decides the next step. Reproduce it with a replay, change one thing,
  replay again, and report both numbers.
- For a repeatable slowdown, stutter or audio dropout, default to
  [short replays from a savestate](docs/architecture/09-performance.md#short-replays-from-a-savestate).
  Save once before the problem. Restore the same state and input for each variant, warm up,
  then compare the same guest frames and the recovery. Use a longer run if the short one
  misses the problem or its cause. Keep the full runs for confirmation and acceptance.
- A comment that states a number says where it was measured. A choice that rests on a guess is
  marked `ASSUMPTION:` with what would prove it wrong.
- Tests keep yesterday's behaviour. They do not show that the game plays well; the device does.
- Small commits that say what changed and why. No round numbers, no new process files.
- Older text names `ROADMAP.md`, review files and round numbers. They are not in
  this repository. Fix such a reference when you touch its file, not in a sweep.

## Open points

`docs/open-points.md` lists what is open. Read it before picking the next step, and update it
when a point changes.
