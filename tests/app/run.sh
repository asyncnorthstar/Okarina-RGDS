#!/bin/sh
# sh tests/app/run.sh runs the complete app area. The fast driver can also
# select an individual build, Java checks or the guest's save-on-quit test.
. "$(dirname "$0")/../lib.sh"

area=${1-app}
case "$area" in
  app|app-android|app-linux-build) ;;
  app-launcher)
    if sh tests/app/check-launcher.sh >"$FIX/launcher.txt" 2>&1 &&
       [ "$(tail -n 1 "$FIX/launcher.txt")" = "PASS launcher gestures" ]; then
      echo "ok:   Android launcher gestures and ROM selection"
    else
      echo "FAIL: Android launcher"; cat "$FIX/launcher.txt"; fail=1
    fi
    area_done "$area"
    exit 0 ;;
  app-save-quit)
    # The full guest area already runs this test in tests/guest/state-chain.sh.
    ndk=${ANDROID_NDK:-$HOME/Tools/android-sdk/ndk/27.2.12479018}
    if [ ! -x "$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/clang" ] ||
       ! command -v qemu-arm >/dev/null 2>&1 || ! unshare -Urpf true 2>/dev/null; then
      if [ -n "${CI:-}" ]; then
        echo "skip  save on quit: no NDK, qemu-arm or user namespaces on this runner"
      else
        echo "FAIL: save on quit needs the NDK, qemu-arm and unshare (docs/toolchain.md)"; fail=1
      fi
    elif ! command -v strace >/dev/null 2>&1; then
      echo "skip  save on quit: no strace"
    elif sh tools/build-guest.sh "$FIX/guest" >"$FIX/save-quit.txt" 2>&1 &&
         sh tests/guest/build.sh "$FIX/guest" --save-quit >>"$FIX/save-quit.txt" 2>&1 &&
         sh tests/guest/save_quit.sh "$FIX/save-quit" "$FIX/guest" "$BUILD/app/t_app" >>"$FIX/save-quit.txt" 2>&1 &&
         tail -n 1 "$FIX/save-quit.txt" | grep -q '^SAVE-QUIT: PASS '; then
      tail -n 1 "$FIX/save-quit.txt"
    else
      echo "FAIL: save on quit"; cat "$FIX/save-quit.txt"; fail=1
    fi
    area_done "$area"
    exit 0 ;;
  *) echo "FAIL: unknown app area '$area'"; exit 2 ;;
esac

if [ "$area" != app-android ]; then
  # Build with the cached Debian sysroot or extract it from the arm64 image.
  # QEMU runs the Vulkan player with the packaged loader and a non-KMS device.
  probe=0
  sh tools/linux/build.sh --check >"$FIX/linux-check.txt" 2>&1 || probe=$?
  if [ "$probe" -eq 3 ]; then
    echo "skip: okarina-linux cross-build: missing cross-build tools or Debian sysroot and image"
  elif [ "$probe" -ne 0 ]; then
    echo "FAIL: Linux cross-build probe (exit $probe)"; cat "$FIX/linux-check.txt"; fail=1
  elif sh tools/linux/build.sh build/linux-arm64 >"$FIX/app-linux-build.txt" 2>&1 &&
       grep -q '^usage: okarina-linux ' "$FIX/app-linux-build.txt" &&
       grep -q '^FAIL kms: /dev/null has no KMS resources' "$FIX/app-linux-build.txt" &&
       [ "$(python3 -c 'import sys; d=open(sys.argv[1],"rb").read(20); print(d[:4]==b"\x7fELF" and d[4]==2 and int.from_bytes(d[18:20],"little")==183)' build/linux-arm64/okarina-linux)" = True ]; then
    echo "ok:   okarina-linux cross-built for aarch64 glibc (Debian 12 sysroot): an AArch64 ELF that runs under QEMU, prints its usage and refuses a device without KMS by name"
  else
    echo "FAIL: okarina-linux cross-build:"; sed 's/^/      /' "$FIX/app-linux-build.txt" | tail -n 12; fail=1
  fi
  if [ "$area" = app-linux-build ]; then area_done "$area"; exit 0; fi
fi

# Android source checks, Java tests and APK packaging.
if sh tests/app/check-extras.sh "$FIX/app-extras" >"$FIX/app-extras.txt" 2>&1 &&
   [ "$(tail -n 1 "$FIX/app-extras.txt")" = "EXTRAS CHECK: PASS 55 cases" ]; then
  echo "ok:   the app's extras checks refuse each bad name and accept the good ones (55 cases, input script, state and the packaged RomFS included)"
else
  echo "FAIL: the app's extras checks:"; sed 's/^/      /' "$FIX/app-extras.txt"; fail=1
fi
# BACK during a run moves the task to the back (source check; Java is not run here)
if sh tests/app/check-back.sh >"$FIX/app-back.txt" 2>&1 &&
   [ "$(tail -n 1 "$FIX/app-back.txt")" = "BACK CHECK: PASS" ]; then
  echo "ok:   BACK during a run is HOME (moveTaskToBack), reached by the API 33 callback, the manifest opt-in and onBackPressed"
else
  echo "FAIL: the BACK check:"; sed 's/^/      /' "$FIX/app-back.txt"; fail=1
fi
# Check that start() has the same parameters in Main.java, app_android.cpp and t_app.cpp.
# JNI binds by name, so a missing argument shifts the rest.
if python3 tests/app/check-jni-start.py >"$FIX/app-jni-start.txt" 2>&1 && grep -q '^JNI START CHECK: PASS' "$FIX/app-jni-start.txt"; then
  echo "ok:   start() across the JNI line: Main.java, app_android.cpp and t_app.cpp take the same $(sed -n 's/^JNI START CHECK: PASS \([0-9]*\) parameters$/\1/p' "$FIX/app-jni-start.txt") parameters, the last two the intent's --ei stop_frame and pica_stop_frame (default 0)"
else
  echo "FAIL: the JNI start check:"; sed 's/^/      /' "$FIX/app-jni-start.txt"; fail=1
fi
# The game and the builder settle the shared folder before they touch or make
# Okarina-RGDS/, and stop on its refusal (source check; SharedFolderTest checks the rule itself)
if python3 tests/app/check-shared-folder-order.py >"$FIX/app-shared-order.txt" 2>&1 &&
   [ "$(tail -n 1 "$FIX/app-shared-order.txt")" = "SHARED FOLDER ORDER: PASS" ]; then
  echo "ok:   the shared folder settled first: Main.startRun settles (and returns on a refusal) before sharedSaveDir/importedRomfs/showImport, settleFolder refuses with the words, BuilderScreen.env settles before it lists the dumps and hands the refusal to Flow"
else
  echo "FAIL: the shared folder order check:"; sed 's/^/      /' "$FIX/app-shared-order.txt"; fail=1
fi

# Compile the host tests together. Keep the shared folder's stricter lint
# settings and run each test in a separate JVM with its own verdict.
classes=$FIX/classes
src=app/src/dev/okarina/app
mkdir -p "$classes" "$FIX/roots"
javac --release 11 -Xlint:all -Xlint:-options -Werror -d "$classes" \
  "$src/SharedFolder.java" "$src/GameImport.java" tests/app/SharedFolderTest.java
javac --release 11 -Xlint:-options -cp "$classes" -d "$classes" \
  "$src/Settings.java" "$src/Shaders.java" "$src/SettingsText.java" \
  "$src/Look.java" "$src/Pad.java" "$src/Volume.java" \
  tests/app/SettingsTest.java tests/app/ShadersTest.java tests/app/GameImportTest.java \
  tests/app/SettingsTextTest.java tests/app/LookTest.java tests/app/PadTest.java tests/app/VolumeTest.java

java_test() {
  test_name=$1 expected=$2
  shift 2
  if java -cp "$classes" "dev.okarina.app.$test_name" "$@" >"$FIX/$test_name.txt" 2>&1 &&
     [ "$(tail -n 1 "$FIX/$test_name.txt")" = "PASS $expected" ]; then
    echo "ok:   $test_name"
  else
    echo "FAIL: $test_name"; tail -n 12 "$FIX/$test_name.txt"; fail=1
  fi
}
java_test SettingsTest settings
java_test ShadersTest shaders
java_test GameImportTest game-import
java_test SharedFolderTest shared-folder "$FIX/roots"
java_test SettingsTextTest settings-text
java_test LookTest look app/ui/stone-light.jpg
java_test PadTest pad
java_test VolumeTest volume

# The builder and the app share import messages and setting labels.
for pair in GameImportTest:import SettingsTextTest:settings; do
  java -cp "$classes" "dev.okarina.app.${pair%:*}" dump >"$FIX/words.txt"
  python3 -I "tests/app/check-${pair#*:}-words.py" builder/oot3d_builder/gui.py <"$FIX/words.txt"
done
if sh tests/app/check-volume-keys.sh >"$FIX/volume-keys.txt" 2>&1 &&
   [ "$(tail -n 1 "$FIX/volume-keys.txt")" = "VOLUME KEYS CHECK: PASS" ]; then
  echo "ok:   Main takes the volume keys before the guest's buttons and Android and steps STREAM_MUSIC with flags 0 off the UI thread, reading the volume before and after; the panel only for a refused step up, once per press, then returning (check-volume-keys.sh)"
else
  echo "FAIL: the volume keys' source check:"; sed 's/^/      /' "$FIX/volume-keys.txt"; fail=1
fi

if ! sh tests/app/check-template.sh "$FIX/app-template" >"$FIX/app-template.txt" 2>&1; then
  echo "FAIL: the template check:"; tail -n 12 "$FIX/app-template.txt"; fail=1
else
  case "$(tail -n 1 "$FIX/app-template.txt")" in
    "TEMPLATE CHECK: PASS") echo "ok:   standalone launcher, template, release shell and hand-built APK" ;;
    "TEMPLATE CHECK: SKIP "*) echo "skip  the APK template check: $(tail -n 1 "$FIX/app-template.txt")" ;;
    *) echo "FAIL: missing template check verdict"; fail=1 ;;
  esac
fi
if [ "$area" = app-android ]; then area_done "$area"; exit 0; fi

# The app's host tests, using a fake adb and synthetic game data.
push_rc=0
sh tests/app/check-push-game.sh "$FIX/app-push" >"$FIX/app-push.txt" 2>&1 || push_rc=$?
if [ "$push_rc" -eq 0 ] && [ "$(tail -n 1 "$FIX/app-push.txt")" = "PUSH-GAME CHECK: PASS" ]; then
  echo "ok:   app/push-game.sh passes only on equal md5s (fake adb: fresh, repeat, stale, missing, damaged, no adb; input scripts, bad input names)"
else
  echo "FAIL: app/push-game.sh (exit $push_rc):"; sed 's/^/      /' "$FIX/app-push.txt"; fail=1
fi

# Test tools/recording.sh pull against a fake adb, its filter, a replay with no frame
recording_rc=0
sh tests/app/check-recording.sh "$FIX/app-recording" >"$FIX/app-recording.txt" 2>&1 || recording_rc=$?
if [ "$recording_rc" -eq 0 ] && [ "$(tail -n 1 "$FIX/app-recording.txt")" = "RECORDING CHECK: PASS" ]; then
  echo "ok:   tools/recording.sh pulls the newest recording or one by name (record, save, the compared log lines only), refuses bad names, an existing destination, no recording, no adb; a replay needs a frame"
else
  echo "FAIL: the recording check (exit $recording_rc):"; sed 's/^/      /' "$FIX/app-recording.txt"; fail=1
fi

# The app's core (app/jni/app.cpp) compiles on the host with no
# Android include path and pulls in no Android header (a Linux host program reuses it)
if sh tests/app/check-core-portable.sh "$FIX/app-core-portable" >"$FIX/app-core-portable.txt" 2>&1 &&
   grep -q '^CORE PORTABLE CHECK: PASS' "$FIX/app-core-portable.txt"; then
  echo "ok:   the app's core without Android: app.cpp compiles on the host with only its own include paths, none of its $(sed -n 's/^CORE PORTABLE CHECK: PASS \([0-9]*\) headers$/\1/p' "$FIX/app-core-portable.txt") headers an Android one (no android/, aaudio/, jni.h, native window)"
else
  echo "FAIL: the app's core without Android:"; sed 's/^/      /' "$FIX/app-core-portable.txt"; fail=1
fi
if ! sh tests/app/check-android-redraw.sh "$FIX/app-android-redraw"; then
  echo "FAIL: Android Vulkan panel retries and menu resize"; fail=1
fi

# The app's audio resampler, 32728 -> 48000 Hz
# (tests/app/t_resample.cpp over app/jni/resample.h, the header the app's AAudio callback runs):
# refused rates, equal rates, every frame against linear interpolation at its exact position,
# a stream cut into calls equal to one call, exact rate over 10 s, a 1000 Hz tone kept at 1000 Hz.
set +e
timeout -s KILL 60 "$BUILD/app/t_resample" >"$FIX/t_resample.txt" 2>&1; trs=$?
set -e
if [ "$trs" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_resample.txt")" = "PASS resample" ]; then
  echo "ok:   the app's audio resampler: rates, identity, values, chunks, exact rate, frequency (t_resample)"
else
  echo "FAIL: t_resample (exit $trs):"; sed 's/^/      /' "$FIX/t_resample.txt"; fail=1
fi

# The app's audio sink on the host
# (tests/app/t_audio_sink.cpp over app/jni/audio.cpp with the AAudio stand-in, tests/app/fake.h):
# one process per case, each with its own boundary file.
AS=$FIX/audio-sink; rm -rf "$AS"; mkdir -p "$AS"
nas=0; bas=""
for c in play open-fails reopen error-in-reopen second-run late-error late-error-reused stop-in-reopen pause reopen-reused pause-next-run reopen-fails fade callback-times; do
  set +e
  timeout -s KILL 30 "$BUILD/app/t_audio_sink" "$c" "$AS" >"$AS/$c.txt" 2>&1; ras=$?
  set -e
  if [ "$ras" -eq 0 ] && [ "$(tail -n 1 "$AS/$c.txt")" = "PASS $c" ]; then nas=$((nas + 1)); else bas="$bas $c"; fi
done
if [ -z "$bas" ]; then
  echo "ok:   the app's audio sink: play, a failed open, a reopen after an error, an error during the reopen, a second run, a late error of the last run (also at a reused address), stop() during a reopen, a pause, a reopen at the old address, a pause left by the last run, a failed reopen, fades at every start, pause and underrun, every callback's time counted (p50, p95, max) ($nas cases, t_audio_sink)"
else
  echo "FAIL: t_audio_sink:$bas"; for c in $bas; do sed 's/^/      /' "$AS/$c.txt" | tail -n 8; done; fail=1
fi
# The app's own directories are 0700 and its own (private_dir.h)
set +e
timeout -s KILL 60 "$BUILD/app/t_private_dir" "$FIX" >"$FIX/t_private_dir.txt" 2>&1; tpd=$?
set -e
if [ "$tpd" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_private_dir.txt")" = "PASS private_dir" ]; then
  echo "ok:   the app's private directories: made 0700, six wider modes repaired to 0700, a symlink / dangling link / file / foreign uid / missing parent refused (t_private_dir); in the app's run: a 0777 save dir repaired with one log line, a symlinked save dir stops the start by name; the shared save folder only in the shape Main.java makes (2 taken, 14 refused), made when missing, any mode taken, a symlink / file / missing parent refused; the states folder Okarina-RGDS/states beside it, a path too long refused; the logs folder Okarina-RGDS/logs beside it, the end log's name, the guest log's last 64 KiB and the END line, a second log in a second past a planted symlink, the ten newest kept (a clock set back too), a symlinked or missing logs folder refused"
else
  echo "FAIL: t_private_dir (exit $tpd):"; sed 's/^/      /' "$FIX/t_private_dir.txt"; fail=1
fi

# The recording's files (tests/app/t_record.cpp over app/jni/record.h)
set +e
timeout -s KILL 60 "$BUILD/app/t_record" "$FIX" >"$FIX/t_record.txt" 2>&1; trc=$?
set -e
if [ "$trc" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_record.txt")" = "PASS record" ]; then
  echo "ok:   the recording's files: named by the start time, the save copied (0600/0700, any depth, a symlink left out), a tree deleted without following a link, the newest kept and other names left alone (t_record)"
else
  echo "FAIL: t_record (exit $trc):"; sed 's/^/      /' "$FIX/t_record.txt" | tail -n 12; fail=1
fi

# R3's counter on a synthetic display clock (tests/app/t_counter.cpp over app/jni/counter.h)
set +e
timeout -s KILL 60 "$BUILD/app/t_counter" >"$FIX/t_counter.txt" 2>&1; tco=$?
set -e
if [ "$tco" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_counter.txt")" = "PASS counter" ]; then
  echo "ok:   R3's counter on a synthetic 60 Hz display clock: 30, 60 and 24 new pictures a second, nothing before the first whole second, 0 in a stall, a late present time not counted; its digits in the bar above the top image (t_counter)"
else
  echo "FAIL: t_counter (exit $tco):"; sed 's/^/      /' "$FIX/t_counter.txt" | tail -n 12; fail=1
fi

# Backup, restore and volume copy all use the same code as both launchers.
if "${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -fno-exceptions -fno-rtti -Iapp/jni \
     tests/app/t_progress.cpp -Wl,--wrap=statvfs -o "$FIX/t_progress" && "$FIX/t_progress" "$FIX/progress"; then
  echo "ok:   verified progress transfers and interrupted publication"
else
  echo "FAIL: progress transfer tests"
  fail=1
fi

# --- The in-game menu without the run (tests/app/t_menu.cpp over app/jni/menu.h and png_store.h)
mkdir -p "$FIX/menu"
set +e
timeout -s KILL 60 "$BUILD/app/t_menu" "$FIX/menu" >"$FIX/t_menu.txt" 2>&1; tmn=$?
set -e
if [ "$tmn" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_menu.txt")" = "PASS menu" ]; then
  echo "ok:   the in-game menu: the list wraps, A on Resume, B and the menu key close it, a finger on three canvases (the row under it chosen, its value's halves, the slot grid and confirmation buttons), a slot's picture made, kept, read back and shown in the top screen's middle, the slot chosen on either savestate entry, each setting told and kept in its range, the game language offered per region as title.cpp has it, Quit game only at the second A, the settings file read back with bad lines left out, every line within the RG DS Plus's 40 columns, the chosen row and the top's bars painted, the screenshot's PNG read back block by block (t_menu)"
else
  echo "FAIL: t_menu (exit $tmn):"; sed 's/^/      /' "$FIX/t_menu.txt" | tail -n 12; fail=1
fi

# Aiming by motion's pure half (tests/app/t_motion.cpp over app/jni/motion_core.cpp)
set +e
timeout -s KILL 60 "$BUILD/app/t_motion" >"$FIX/t_motion.txt" 2>&1; tmo=$?
set -e
if [ "$tmo" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_motion.txt")" = "PASS motion" ]; then
  echo "ok:   aiming by motion: 90 degrees about each axis within 2^-16 degree on jittered timestamps (yaw +Z, pitch +X, roll +Y), a biased noisy device at rest drifting under 0.5 degree in 60 s, a slow turn in the first still window refused or replaced by the windows at rest (never locked), a gap over 50 ms not integrated, the fraction carried, the wrap, sensitivity, inversion, enable; a linear ramp of rate exact (the trapezoid), a slow yaw after the bias's estimate a turn, not bias; an offset step after 150 s at rest re-estimated within 60 s, a slow turn broken by short holds and disagreeing slow pans never made a bias; the gravity none before an event, 1 g as 512 in the sensor's own axes, low-passed with tau 50 ms on the events' times, a reanchor taking the next event as is, clamped, none with enable off (t_motion)"
else
  echo "FAIL: t_motion (exit $tmo):"; sed 's/^/      /' "$FIX/t_motion.txt" | tail -n 12; fail=1
fi

# The on-time count (tests/app/t_ontime.cpp over app/jni/ontime.h)
set +e
timeout -s KILL 60 "$BUILD/app/t_ontime" >"$FIX/t_ontime.txt" 2>&1; tot=$?
set -e
if [ "$tot" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_ontime.txt")" = "PASS ontime" ]; then
  echo "ok:   the on-time count: a picture on time when its refreshes equal its guest VBlanks, late (and by 2+) or early otherwise, a game gap of 4+ VBlanks a load pause left out of the share; on a synthetic 30 fps stretch (t_ontime)"
else
  echo "FAIL: t_ontime (exit $tot):"; sed 's/^/      /' "$FIX/t_ontime.txt" | tail -n 12; fail=1
fi

mkdir -p "$FIX/vulkan-android"
if ! "$BUILD/app/t_vulkan_android" "$FIX/vulkan-android"; then
  echo "FAIL: Android Vulkan cache, progress and presentation clock"; fail=1
fi

# check-screen runs the complete g_blit test and reuses its output images.
if sh tests/app/check-screen.sh "$BUILD/app/g_blit" "$FIX/app-screen" >"$FIX/app-screen.txt" 2>&1 &&
   [ "$(tail -n 1 "$FIX/app-screen.txt")" = "SCREEN-CHECK CHECK: PASS" ]; then
  echo "ok:   Vulkan blit placement, sharp scaling and area filtering on both panels (g_blit)"
  echo "ok:   app/screen-check.py --size scales the host image as the blit does, exactly at 1.6x and 2.0x; 1:1, a row off, a wrong or bad size refused"
else
  echo "FAIL: the screen-check check:"; sed 's/^/      /' "$FIX/app-screen.txt" | tail -n 12; fail=1
fi

# The touch mapping under the ship layout (tests/app/t_touch.cpp over app/jni/input.h)
set +e
timeout -s KILL 60 "$BUILD/app/t_touch" >"$FIX/t_touch.txt" 2>&1; ttc=$?
set -e
if [ "$ttc" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_touch.txt")" = "PASS touch" ]; then
  echo "ok:   the touch mapping: every point of the 640x480 lower panel at 2.0x is bottom-screen pixel (x/2, y/2), the last row and column included, a point off it no touch; other placements exact against an oracle; the stick clamped by length, a full diagonal at radius 156, never (156, 156) (t_touch)"
else
  echo "FAIL: t_touch (exit $ttc):"; sed 's/^/      /' "$FIX/t_touch.txt" | tail -n 12; fail=1
fi

# The BananaOS launch - okarina-import, pick.sh, install.sh, package.sh
if sh tests/app/check-banana.sh "$BUILD/app/okarina-import" "$FIX/banana" >"$FIX/banana.txt" 2>&1; then
  grep '^ok:' "$FIX/banana.txt"
else
  echo "FAIL: tests/app/check-banana.sh:"; grep -v '^ok:' "$FIX/banana.txt" | sed 's/^/      /' | tail -n 12; fail=1
fi
# Test okarina-linux's panels and command line (tests/app/t_linux_kms.cpp
# over app/linux/kms.cpp with a fake device, tests/app/t_linux_cli.cpp over app/linux/cli.cpp)
set +e
timeout -s KILL 60 "$BUILD/app/t_linux_kms" >"$FIX/t_linux_kms.txt" 2>&1; tlk=$?
timeout -s KILL 60 "$BUILD/app/t_linux_cli" >"$FIX/t_linux_cli.txt" 2>&1; tlc=$?
timeout -s KILL 60 "$BUILD/app/t_linux_text" >"$FIX/t_linux_text.txt" 2>&1; tlt=$?
timeout -s KILL 60 "$BUILD/app/t_linux_evdev" >"$FIX/t_linux_evdev.txt" 2>&1; tle=$?
timeout -s KILL 60 "$BUILD/app/t_linux_evdev_edges" >"$FIX/t_linux_evdev_edges.txt" 2>&1; tlee=$?
timeout -s KILL 60 "$BUILD/app/t_linux_clock" >"$FIX/t_linux_clock.txt" 2>&1; tlx=$?
timeout -s KILL 60 "$BUILD/app/t_linux_log" >"$FIX/t_linux_log.txt" 2>&1; tll=$?
mkdir -p "$FIX/guest-file"
timeout -s KILL 60 "$BUILD/app/t_guest_file" "$FIX/guest-file" >"$FIX/t_guest_file.txt" 2>&1; tgf=$?
mkdir -p "$FIX/linux-audio"
timeout -s KILL 60 "$BUILD/app/t_linux_audio" "$FIX/linux-audio" >"$FIX/t_linux_audio.txt" 2>&1; tla=$?
# t_linux_core measures time on the host's clock beside the other areas, so a run that fails is run
# once more, as t_app's timing cases below: a host that stops the test for 30 ms breaks its cadence
# (measured 2026-12-19). A run that fails twice is a failure, and the retry is named in the output.
# linux_core DIR OUT [options]: the test's exit code in $lcr, its output in OUT (the first in OUT.first).
LC_RETRIED=""
linux_core() {
  lcd=$1; lco=$2; shift 2
  mkdir -p "$FIX/$lcd"
  timeout -s KILL 60 "$BUILD/app/t_linux_core" "$FIX/$lcd" "$BUILD/app/fake_guest" "$@" >"$lco" 2>&1; lcr=$?
  [ "$lcr" -ne 0 ] || return 0
  cp "$lco" "$lco.first"; LC_RETRIED="$LC_RETRIED $lcd"
  timeout -s KILL 60 "$BUILD/app/t_linux_core" "$FIX/$lcd" "$BUILD/app/fake_guest" "$@" >"$lco" 2>&1; lcr=$?
}
linux_core linux-core "$FIX/t_linux_core.txt"; tlr=$lcr
# RG DS Plus p5-scene2 at 12 fps, native 2, both held flips together
# (--flip 1), the bottom's vblanks 3.9 ms after the top's, 6 ms of work a replayed frame.
linux_core linux-core-pair "$FIX/t_linux_core_pair.txt" 2 1 3900000 6; tlp=$lcr
# Repeat with core::Start::pace 1, drawing every third guest VBlank with one load pause.
linux_core linux-core-pace3 "$FIX/t_linux_core_pace3.txt" 2 1 3900000 6 3; tl3=$lcr
set -e
if [ "$tlk" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_linux_kms.txt")" = "PASS linux_kms" ]; then
  echo "ok:   okarina-linux's panels: top DSI-2 and bottom DSI-1 (or the connectors named, card0- names too), each in its preferred mode on a CRTC of its own (the one driving it now first); a missing, unconnected or doubly named connector, no mode and no free CRTC refused by name; the mode set on a panel's first present, a page flip after, the last flip waited for and its buffer given back (two held), both panels' flips interleaved, a flip that never completes, a refused mode set (DRM master), flip and framebuffer named, the release clean; with --flip 2 the held flips submitted by a thread of their own, a refused one named and failing the next present, one answered with EBUSY tried again for a bounded time without keeping the other panel's back, a release taking one back before its time (t_linux_kms)"
else
  echo "FAIL: t_linux_kms (exit $tlk):"; sed 's/^/      /' "$FIX/t_linux_kms.txt" | tail -n 12; fail=1
fi
if [ "$tle" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_linux_evdev.txt")" = "PASS linux_evdev" ]; then
  echo "ok:   okarina-linux's input over fake evdev devices: the RG DS Plus's devices by capability (joypad, the touchscreen at fe5e0000.i2c, lid, adc-keys home; volume, power and jack left alone), the joypad's buttons, d-pad and hat as Android maps them, a packet only at SYN_REPORT, a split record, the stick as the circle pad, L3/R3, the touch onto the drawn image and none off it, SYN_DROPPED released, the lid as SLEEP with the buttons released, the home key ends the run only when held 1.5 s (a short press, a repeat, a lid closed, SYN_DROPPED and a device gone while held end nothing), a device gone named with what it held released (t_linux_evdev)"
else
  echo "FAIL: t_linux_evdev (exit $tle):"; sed 's/^/      /' "$FIX/t_linux_evdev.txt" | grep -v '^      log: ' | tail -n 12; fail=1
fi
if [ "$tlee" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_linux_evdev_edges.txt")" = "PASS linux_evdev_edges" ]; then
  echo "ok:   the stick clicks have independent bindings, SELECT stays with the game; a touchscreen's last value is the image's last pixel; the lid opened tells the game nothing; the hat's d-pad released when the joypad goes; a finger put down again where it was lifted touches (t_linux_evdev_edges)"
else
  echo "FAIL: t_linux_evdev_edges (exit $tlee):"; sed 's/^/      /' "$FIX/t_linux_evdev_edges.txt" | grep -v '^      log: ' | tail -n 12; fail=1
fi
if [ "$tlx" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_linux_clock.txt")" = "PASS linux_clock" ]; then
  echo "ok:   okarina-linux's display clock on a fake DRM device: a flip's event time is its picture's present time (a mode set's not known, a refused flip never shown), the mode's frame and blanking the timing, a flip held to the refresh the core chose (100 ms at most, named), missed vblanks counted late and 2+, a refresh early early, a load pause apart (ontime.h), event times not CLOCK_MONOTONIC refused by name (t_linux_clock)"
else
  echo "FAIL: t_linux_clock (exit $tlx):"; sed 's/^/      /' "$FIX/t_linux_clock.txt" | tail -n 12; fail=1
fi
if [ "$tll" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_linux_log.txt")" = "PASS linux_log" ]; then
  echo "ok:   okarina-linux's log while its write hangs: the callers go on, the lines whole and in order, also from four threads; a full ring drops and counts them where they are missing and still takes the END line; exit, SIGTERM, SIGSEGV and abort empty it first (t_linux_log)"
else
  echo "FAIL: t_linux_log (exit $tll):"; sed 's/^/      /' "$FIX/t_linux_log.txt" | tail -n 12; fail=1
fi
if [ "$tla" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_linux_audio.txt")" = "PASS linux_audio" ]; then
  echo "ok:   okarina-linux's sound over a fake ALSA PCM: the guest paced at the DSP's real rate (204.55 audio frames a second +-10 %) by the sink's blocking writes, faded in with no step; underruns and their silence counted and ramped; the device's underrun recovered as an xrun; a lost device named, the guest still paced by the clock and every period counted silent; pause faded out, dropped, nothing read, resumed faded in; an unconfigured, refused or misshapen device named (t_linux_audio)"
else
  echo "FAIL: t_linux_audio (exit $tla):"; sed 's/^/      /' "$FIX/t_linux_audio.txt" | tail -n 12; fail=1
fi
if [ "$tgf" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_guest_file.txt")" = "PASS guest_file" ]; then
  echo "ok:   the guest's log and recording on a disk that hangs: the guest goes on, its newest lines readable from memory, the file whole and in order once the disk goes on, also after a killed guest; a symlink refused (t_guest_file)"
else
  echo "FAIL: t_guest_file (exit $tgf):"; sed 's/^/      /' "$FIX/t_guest_file.txt" | tail -n 12; fail=1
fi
if [ "$tlr" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_linux_core.txt")" = "PASS linux_core" ]; then
  echo "ok:   the core on okarina-linux's platform over a fake DRM device at 60 Hz: its MEASURE pictures on the display lines from the flips' event times, every present time known, on the grid, the queued pictures at their refresh and none earlier, on time; GPU completion and compositor times named missing, menu, lid, screenshots and counter (t_linux_core)"
else
  echo "FAIL: t_linux_core (exit $tlr):"; sed 's/^/      /' "$FIX/t_linux_core.txt" | grep -v '^      log: ' | tail -n 12; fail=1
fi
if [ "$tlp" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_linux_core_pair.txt")" = "PASS linux_core" ]; then
  echo "ok:   the core on okarina-linux at native 2 with the panels 3.9 ms out of step and 6 ms of work a frame: both panels' held flips submitted together (--flip 1), every new picture two refreshes apart and on time on both panels, as at 60 Hz in step (t_linux_core 2 1 3900000 6)"
else
  echo "FAIL: t_linux_core 2 1 3900000 6 (exit $tlp):"; sed 's/^/      /' "$FIX/t_linux_core_pair.txt" | grep -v '^      log: ' | tail -n 12; fail=1
fi
if [ "$tl3" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_linux_core_pace3.txt")" = "PASS linux_core" ]; then
  echo "ok:   okarina-linux's queueing by guest VBlanks (pace 1) with held flips: pictures the game draws 3 VBlanks apart go 3 refreshes apart and on time, none early, a load pause counted apart (t_linux_core 2 1 3900000 6 3)"
else
  echo "FAIL: t_linux_core 2 1 3900000 6 3 (exit $tl3):"; sed 's/^/      /' "$FIX/t_linux_core_pace3.txt" | grep -v '^      log: ' | tail -n 12; fail=1
fi
[ -z "$LC_RETRIED" ] || echo "note: t_linux_core run a second time after a first failure (host load?):$LC_RETRIED"
if [ "$tlc" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_linux_cli.txt")" = "PASS linux_cli" ]; then
  echo "ok:   okarina-linux's command line: the defaults (card0, DSI-2 top, DSI-1 bottom, the ship layout), every option, each refusal by name; the core's Start a player's run with sound (--audio, --audio-device) and live motion input, an absolute RomFS as the packaged one with its file as the source, a name as a file in --files (t_linux_cli)"
else
  echo "FAIL: t_linux_cli (exit $tlc):"; sed 's/^/      /' "$FIX/t_linux_cli.txt" | tail -n 12; fail=1
fi
if [ "$tlt" -eq 0 ] && [ "$(tail -n 1 "$FIX/t_linux_text.txt")" = "PASS linux_text" ]; then
  echo "ok:   okarina-linux's text on a panel: its own 5x7 font (95 printable glyphs, each its own, '?' for any other byte), a player's text normalised (UTF-8 as one '?'), wrapped at spaces with long words cut, drawn at its scale and margin, an overflow ending in ... (t_linux_text)"
else
  echo "FAIL: t_linux_text (exit $tlt):"; sed 's/^/      /' "$FIX/t_linux_text.txt" | tail -n 12; fail=1
fi

# The app's run (tests/app/t_app.cpp over app/jni/app.cpp, app_android.cpp, audio.cpp and input.cpp with the
# stand-ins of tests/app/fake.h; the guest is build/app/fake_guest): one process per case.
TA=$FIX/app-run; rm -rf "$TA"; mkdir -p "$TA"
nta=0; bta=""
# Run timing cases separately from the main batch. The timing-grow cases must
# outgrow the sample buffer within one second, and the success case must also
# read the last guest frame in that window. measure-ontime includes the
# per-picture checks of its alias measure-late.
TA_SERIAL="state-behind state-behind-menu state-behind-quit measure-pictures measure-display measure-ontime measure-refresh measure-partial late-unmeasured present-queue present-queue-run present-queue-run-60 measure-gpu-done measure-gpu-margin measure-gpu-margin-1x measure-compositor measure-compositor-gpu measure-compositor-display measure-phase measure-phase-off timing-grow timing-grow-fails"
TA_ALL="normal timing-first timing-second timing-grow timing-grow-fails lever exit session-fails session-fault spawn-fails guest64 guest64-foreign guest64-missing spawn-fault boundary-fails quiet quiet-stubborn slow restart activity-end pause pause-quiet pause-stop pause-early takeover takeover-paused missing-panel swapchain-retry swapchain-lost stop-in-startup present-newest present-cap present-all skip-rules present-changed present-changed-behind pause-changed wake-audio wake-ring wake-held wake-nice wake-held-screen wake-held-late wake-nice-values place-nice place-cores place-both place-order place-mask skip-low skip-high skip-1 skip-2 skip-3 measure-pictures measure-display present-queue present-queue-run present-queue-run-60 measure-gpu-done measure-gpu-margin measure-gpu-margin-1x late-cause measure-compositor measure-compositor-gpu measure-compositor-display measure-compositor-off queue-phase measure-phase measure-phase-off refused-extra resume-unpaused present-queue-early present-queue-late present-queue-no-timing present-queue-interval0 measure-ontime measure-refresh late-unmeasured measure-partial ship-layout defaults native-layout native-twice native-first-small native-small native-off panel-layout touch-placed-panel touch-scaled touch-lift touch-placed end-text guest-stop end-log-text stop-frame language left-out pica-stop-frame end-log-refused end-log-file save-repair save-symlink record record-prune record-scripted record-nolink menu-quick focus-lost counter counter-measure counter-scripted counter-restart counter-forced measure-present state-save menu-save menu-quit state-load state-load-clock state-refused state-renderer state-unasked state-path state-behind state-behind-menu state-behind-quit state-start state-start-bad state-load-busy state-load-input state-stale-shortcut state-load-exit3 state-load-bad-renderer state-load-after-stop state-load-after-end-none gyro gyro-none gyro-options gyro-bounds gyro-stop-busy gyro-race packaged shared-save imported import-stop"
TA_ALL="$TA_ALL menu-save-audio menu-save-audio-guest menu-save-audio-quick menu-save-audio-packed menu-save-audio-full menu-save-audio-refuse menu-save-audio-fail menu-save-audio-timeout menu-save-audio-stop"
TA_PAR=""
for c in $TA_ALL; do case " $TA_SERIAL " in *" $c "*) ;; *) TA_PAR="$TA_PAR $c" ;; esac; done
# shellcheck disable=SC2086
printf '%s\n' $TA_PAR | xargs -P "${APP_JOBS:-$(($(nproc) * 2))}" -I{} sh tests/app/run-case.sh {} "$TA"
# A timing case that fails is run once more, alone again: the host may be loaded by something outside
# this gate (another worktree's build, a device run); a case that fails twice is a failure. The retry
# is named in the output, so a case that needs it often shows.
TA_RETRIED=""
# The three cases that measure the display's own pictures and the on-time count stay
# alone; the other timing cases run TA_GROUP (default 4) at a time, and one that fails in the group
# runs again alone, as before.
TA_ALONE="measure-pictures measure-display measure-ontime"
TA_GROUPED=""
for c in $TA_SERIAL; do case " $TA_ALONE " in *" $c "*) ;; *) TA_GROUPED="$TA_GROUPED $c" ;; esac; done
for c in $TA_ALONE; do
  sh tests/app/run-case.sh "$c" "$TA"
  if [ "$(cat "$TA/$c.rc")" != 0 ] || [ "$(tail -n 1 "$TA/$c.txt")" != "PASS $c" ]; then
    cp "$TA/$c.txt" "$TA/$c.first.txt"
    TA_RETRIED="$TA_RETRIED $c"
    sh tests/app/run-case.sh "$c" "$TA"
  fi
done
# shellcheck disable=SC2086
printf '%s\n' $TA_GROUPED | xargs -P "${TA_GROUP:-4}" -I{} sh tests/app/run-case.sh {} "$TA"
for c in $TA_GROUPED; do
  if [ "$(cat "$TA/$c.rc")" != 0 ] || [ "$(tail -n 1 "$TA/$c.txt")" != "PASS $c" ]; then
    cp "$TA/$c.txt" "$TA/$c.first.txt"
    TA_RETRIED="$TA_RETRIED $c"
    sh tests/app/run-case.sh "$c" "$TA"
  fi
done
[ -z "$TA_RETRIED" ] || echo "note: timing cases run a second time after a first failure (host load?):$TA_RETRIED"
for c in $TA_ALL; do
  if [ "$(cat "$TA/$c.rc" 2>/dev/null)" = 0 ] && [ "$(tail -n 1 "$TA/$c.txt")" = "PASS $c" ]; then nta=$((nta + 1)); else bta="$bta $c"; fi
done
if [ -z "$bta" ]; then
  echo "ok:   Vulkan app with the fake guest: window lifecycle and recovery, guest startup, pacing, input, audio, saves, screenshots, settings, imports and shutdown ($nta cases, t_app)"
else
  echo "FAIL: t_app:$bta"; for c in $bta; do sed 's/^/      /' "$TA/$c.txt" | tail -n 8; done; fail=1
fi
# The same cases in the release build's mode (build/app/t_app_player,
# OOT3D_PLAYER_MODE): a draw that stops is left out, told once per kind, and the run plays on.
TP=$FIX/app-run-player; rm -rf "$TP"; mkdir -p "$TP"
btp=""
for c in left-out pica-stop-frame; do
  set +e
  timeout -s KILL 60 "$BUILD/app/t_app_player" "$c" "$TP" "$BUILD/app/fake_guest" >"$TP/$c.txt" 2>&1; rtp=$?
  set -e
  [ "$rtp" -eq 0 ] && [ "$(tail -n 1 "$TP/$c.txt")" = "PASS $c" ] || btp="$btp $c"
done
if [ -z "$btp" ]; then
  echo "ok:   the player's build (t_app_player): a renderer's draw STOP and the pica_stop_frame hook are left out, each kind told once (its STOP line in logcat, a log in <files>/logs, a note, a line over the game), the run ends ok; the developer build ends FAIL on the same stops (left-out, pica-stop-frame)"
else
  echo "FAIL: t_app_player:$btp"; for c in $btp; do sed 's/^/      /' "$TP/$c.txt" | tail -n 8; done; fail=1
fi

# Check tools/perf-attribute.py against the WINDOW and LATE lines from measure-ontime.
# The guest log is absent, but the tool must recognise every field in the app log.
sed -n 's/^log: //p' "$TA/measure-ontime.txt" >"$TA/measure-ontime.log"
set +e
python3 tools/perf-attribute.py sword-route-audio "$TA/measure-ontime.log" >"$TA/perf-attribute.txt" 2>&1; rpa=$?
set -e
# The fake run has no guest.log, so the verdict is the base load's ERROR
# (never a LOAD line), and it is the only thing missing; the app's lines are all read.
if [ "$rpa" -eq 2 ] && tail -n 1 "$TA/perf-attribute.txt" | grep -q "^perf: ERROR sword-route-audio missing the base load's guest.log's MEASURE blocks (item 117)$" &&
   [ "$(grep -c 'missing' "$TA/perf-attribute.txt")" -eq 1 ] &&
   ! grep -q '^perf: LOAD' "$TA/perf-attribute.txt" &&
   grep -q '^attribute: drift [+-][0-9]* ppm, \(slip every [0-9.]* s\|no slip\), [0-9]* slips predicted in the window (guest [0-9.]* VBlanks a second, top display [0-9.]* Hz' "$TA/perf-attribute.txt" &&
   grep -q '^attribute: unknown [0-9]* late pictures against [0-9]* predicted slips$' "$TA/perf-attribute.txt" &&
   grep -q '^attribute: late pictures \([0-9]*\) (LATE lines \1): app ' "$TA/perf-attribute.txt"; then
  echo "ok:   tools/perf-attribute.py reads the app's own WINDOW, MEASURE and LATE lines (a run with late pictures: no app field missing, the base load's ERROR for want of a guest.log, the drift, every late picture classed)"
else
  echo "FAIL: tools/perf-attribute.py on the app's lines (exit $rpa):"; sed 's/^/      /' "$TA/perf-attribute.txt"; fail=1
fi

area_done app
