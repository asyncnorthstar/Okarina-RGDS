#!/bin/sh
# Which test areas (tests/<area>/run.sh) a change needs: the fast stage's selection.
#
# Usage: <paths, one per line> | sh tools/test-areas.sh
# --all lists every area. --each prints the areas and path, tab-separated, for each input path.
# Prints the areas on one line, in tests/run.sh's order. The docs area (CI wiring, HLE status) is
# cheap and always in it.
#
# It fails safe: a path no rule below names runs every area, and so does a change to the gate
# itself (the driver, the prelude, preflight, the hooks, this file, the build). A rule lists every
# area that reads the path, not only the one named after it: runtime/pica is replayed by the
# guest's tests and linked into the app's.
set -eu
ALL="romtool pica docs app builder builder-apk guest guest64 boundary tools"  # tests/run.sh's order (tests/tools checks)
each=0
case "${1:-}" in
  --all) echo "$ALL"; exit 0 ;;
  --each) each=1 ;;
  "") ;;
  *) echo "usage: sh tools/test-areas.sh [--all|--each] <paths" >&2; exit 2 ;;
esac

add() { for a in "$@"; do case "$sel" in *" $a "*) ;; *) sel="$sel$a " ;; esac; done; }
selection() {
  out=""
  for a in $ALL; do case "$sel" in *" $a "*) out="$out $a" ;; esac; done
  printf '%s%s\n' "${out# }" "$1"
}
sel=" docs "
tab=$(printf '\t')
while IFS= read -r p || [ -n "$p" ]; do
  [ -n "$p" ] || continue
  case "$p" in
    tests/run.sh|tests/lib.sh|tools/preflight.sh|tools/install-hooks.sh|tools/test-areas.sh|\
    CMakeLists.txt|.github/*) sel=" $ALL " ;;
    tests/rom/run.sh|tests/rom/checks/state-same-frames.sh) add tools ;;  # tests/tools runs these with stubs
    tests/rom/*) ;;  # the ROM stage: the full stage only (it needs the owner's ROM)
    romtool/*|tests/fixtures/*) add romtool app builder builder-apk ;;  # all import synthetic images
    tests/romtool/*|tests/elf-symtab.py) add romtool ;;
    runtime/pica/*|tools/linux/vulkan/play-glsl.h|tools/linux/vulkan/scene.h|\
    tools/linux/vulkan/panel-size.h) add pica guest app tools ;;  # shared by host replay and player
    # The Linux cross-build runs t_texture. The tools tests reuse the decoder and capture fixtures.
    tests/pica/pica_test.h) add pica app tools ;;
    tests/pica/t_texture.cpp) add pica app ;;
    tests/pica/t_blocks.cpp|tests/pica/vsh_test.h|tests/pica/make-capture.py) add pica tools ;;
    tests/pica/*|tools/gen-pica-names.py) add pica ;;
    runtime/guest64/*|tests/guest64/*) add guest64 ;;
    tools/build-guest64.sh) add app guest64 ;;  # app/build.sh packages both guests
    tools/build-guest.sh) add app guest guest64 tools ;;
    runtime/guest/title.*) add guest guest64 app ;;  # the app's menu tests use the title table
    # tests/tools builds the guest for its pty and thread hand-over checks.
    tools/run-guest.sh|runtime/guest/main.cpp|runtime/hle/threads.cpp|tests/guest/run-one.sh|\
    tests/guest/smoke.s|tests/guest/rt.s|tests/guest/rt_mem.c|tests/guest/*_test.h|\
    tests/guest/t_threads_handover.c|tests/guest/t_threads.c|tests/guest/t_clock_sleep_grid.c|\
    tests/guest/t_gsp_vblank.c|tests/guest/t_dsp_sleep_wake.c|tests/guest/t_wait_timeout_audio.c|\
    tests/guest/t_wait_timeout_vblank.c) add guest guest64 tools ;;
    tools/save-kill.sh) add guest ;;
    tests/capture-check.py) add pica guest guest64 ;;
    runtime/guest/*|runtime/hle/*|tests/guest/*|\
    tools/trace-diff.py|tools/azahar-svctrace.py|\
    tests/capture-*.py) add guest guest64 ;;  # guest64 is built from the same sources, against the 32-bit guest
    runtime/shared/*) add boundary guest guest64 app pica tools ;;
    tests/boundary/*) add boundary guest ;;
    # tests/pica/vulkan-session.cpp exercises the player's panel restore.
    tools/linux/vulkan/panel-state.h|tools/linux/vulkan/native.h|tools/linux/vulkan/replay-native.h|\
    tools/linux/vulkan/readback.h) add pica app tools ;;
    tools/linux/accept.sh|tools/linux/accept.py) add tools ;;
    tools/linux/play.sh|tools/linux/vulkan/*|tests/tools/vulkan-offscreen.h|\
    app/screen-check.py|app/jni/png_store.h|tools/pngread.py|tools/recording.sh|tools/perf-attribute.py) add app tools ;;
    app/jni/app.cpp|tests/app/t_app.cpp) add app guest ;;  # tests/guest/save_quit.sh uses t_app
    # Shared app sources and notices packaged by builder-apk/build.sh.
    app/src/*/GameImport.java|app/src/*/SharedFolder.java|app/src/*/Look.java|app/src/*/Ui.java|\
    app/src/*/Settings*.java|app/ui/stone-light.jpg|builder-apk/app/*/BuilderScreen.java|\
    LICENSE|licenses/*|tools/package-licenses.sh|tests/app/check-licenses.py) add app builder-apk ;;
    app/*|tests/app/*|tools/linux/*) add app ;;  # tools/linux: okarina-linux cross-build, checked in tests/app
    builder/oot3d_builder/rom.py) add romtool app builder builder-apk ;;  # the build hash tables must agree
    builder/*) add app builder builder-apk ;;  # tests/app signs the template with the Python builder
    tests/builder/*) add builder ;;
    builder-apk/*|tests/builder-apk/*|.gitignore) add builder-apk ;;
    tests/tools/*|tools/device-suite.sh|tools/device-runall.sh) add tools ;;
    tools/device-measure.sh|tools/device-profile.sh|tools/device-profile.py|\
    tools/linux-measure.sh|tools/linux-state.py) add tools ;;
    tools/replay-same.sh|tools/replay-same.py|tools/route-compare.sh|tools/route-compare.py) add tools ;;
    README.md|site/*|tools/site-render.py|tools/site-release-json.py) add tools ;;  # site and README screenshots
    tools/scene-sweep.py) add tools ;;  # tests/tools/scene-sweep-check.py, synthetic inputs
    tools/shader-usage.py) add tools ;;  # tests/tools/shader-usage-check.py, synthetic inputs
    tools/boss.py) add tools ;;  # tests/tools/boss-check.py, a fake device
    tools/room-state.py) add tools ;;  # tests/tools/room-state-check.py, synthetic inputs
    tools/material-sweep.py|tools/material-judge.cpp) add tools ;;  # tests/tools/material-sweep-check.py
    tools/ctxb-decode.cpp|tools/extract-ui-assets.py) add tools ;;  # tests/tools/ctxb-decode-check.py
    docs/perf.md) add app tools ;;  # tools/perf-attribute.py reads its profiles: tests/app and tests/tools run it
    docs/assumptions.md) ;;  # tests/rom/checks/image-swp-words.sh reads row A32: the ROM stage (not docs only)
    docs/input/*) add guest app tools ;;  # tests/tools/scene-sweep-check.py reads the HID script
    docs/reference/*) add pica ;;
    docs/*|tests/docs/*|AGENTS.md|CLAUDE.md) ;;  # the docs area alone (always run)
    *) sel=" $ALL " ;;
  esac
  if [ "$each" -eq 1 ]; then
    selection "$tab$p"
    sel=" docs "
  fi
done
[ "$each" -eq 1 ] || selection ""
