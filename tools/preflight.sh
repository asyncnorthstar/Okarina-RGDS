#!/bin/sh
# preflight — the one definition of "this repository is green", in two stages.
#
#   sh tools/preflight.sh          the full stage, before a merge (and in CI): the build (which
#                                  builds the guest, so a stale build/guest/guest cannot
#                                  survive), every test area, both guards, the app's APK, and
#                                  the ROM stage (tests/rom/run.sh: with the owner's ROM
#                                  present, else a named skip).
#   sh tools/preflight.sh --fast   the fast stage, per commit (the pre-commit hook): the build,
#                                  the guard, and the test areas the staged change touches
#                                  (tools/test-areas.sh; the docs gates always). FAST_PATHS=<file>
#                                  reads the changed paths from that file instead of the index.
#
# CI must not be a second, divergent definition of the gates, so .github/workflows/ci.yml calls
# this script and nothing else; tools/install-hooks.sh wires both stages into git.
#
# Every gate is asserted twice: its exit code *and* its verdict line. A check that exits 0 with
# empty output is its own failure class — this repository shipped a CI job that "passed" while
# testing two files that never existed. Each stage prints its time and the time of every gate.
#
# Exit: 0 green · 1 a gate failed · 2 a prerequisite is missing or a wrong argument.
set -eu
# Local hooks and manual runs share the same limit. CI keeps its existing parallelism.
if [ -z "${CI:-}" ] && [ "${PREFLIGHT_CPUS:-4}" != 0 ] && [ -z "${_PREFLIGHT_STARTED:-}" ]; then
  export _PREFLIGHT_STARTED=1
  exec python3 "$(dirname "$0")/preflight-cpus.py" sh "$0" "$@"
fi
# The fixture driver's stub areas and ROM check directory are for standalone tests only.
unset _PREFLIGHT_STARTED AREA_LIST AREA_ROOT ROM_CHECKS
cd "$(dirname "$0")/.."

case "$#:${1:-}" in
  0:) MODE=full ;;
  1:--fast) MODE=fast ;;
  *) echo "usage: sh tools/preflight.sh [--fast]" >&2; exit 2 ;;
esac

BUILD=${BUILD:-build}
fail=0
skipped=""
times=""
t_stage=$(date +%s)
tmp=$(mktemp -d) || exit 2
trap 'rm -rf "$tmp"' EXIT

say() { printf '%s\n' "$*"; }
die() { say "FAIL: $*" >&2; exit 2; }
report_time() { say "time  $MODE stage: $(( $(date +%s) - t_stage )) s (${times#, })"; }
failed() { report_time; say "PREFLIGHT: FAIL"; exit 1; }

# An empty diff selects docs. A failed diff must never look like an empty one.
pica=1
if [ "$MODE" = fast ]; then
  if [ -n "${FAST_PATHS:-}" ]; then
    cat -- "$FAST_PATHS" >"$tmp/paths" || die "cannot read FAST_PATHS ($FAST_PATHS)"
  else
    git diff --cached --name-only --no-renames >"$tmp/paths" || die "cannot list staged paths"
  fi
  areas=$(sh tools/test-areas.sh <"$tmp/paths") || die "cannot select test areas"
  all=$(sh tools/test-areas.sh --all) || die "cannot list test areas"
  case " $areas " in *" docs "*) ;; *) die "test selection omitted docs" ;; esac
  case " $areas " in *" pica "*) ;; *) pica=0 ;; esac
  [ -n "$all" ] || die "empty test area list"
fi

# Measure in the worker. A background gate can finish long before we wait for it.
run_gate() { # <log> <command...>
  log=$1
  shift
  started=$(date +%s)
  rc=0
  "$@" >"$log" 2>&1 || rc=$?
  echo "$(( $(date +%s) - started ))" >"$log.sec"
  return "$rc"
}

gate_eval() { # <log> <label> <expected final line> <exit code>
  log=$1 label=$2 want=$3 code=$4
  if [ -s "$log.sec" ]; then
    times="$times, $label $(cat "$log.sec") s"
  fi
  last=$(tail -n 1 "$log" 2>/dev/null) || last=
  if [ "$want" = "ROM STAGE: PASS" ] && [ "$last" = "ROM STAGE: SKIPPED" ] &&
     grep -q '^skip  *ROM stage: .' "$log"; then
    want=$last
  fi
  if [ "$code" -ne 0 ]; then
    say "FAIL: $label (exit $code)"
    [ ! -f "$log" ] || sed 's/^/      /' "$log"
    fail=1
  elif [ "$last" != "$want" ]; then
    say "FAIL: $label ended with [$last], expected [$want]"
    fail=1
  else
    say "ok:   $label"
    # Report both skip formats used by the fixture areas, including the names in the verdict.
    sed -nE '/^(skip:? +|time  (area|slowest ROM check) )/s/^/      /p' "$log"
    skipped="$skipped$(awk '/^skip:? +/ { sub(/^skip:? +/, ""); sub(/:.*/, ""); printf "; %s", $0 }' "$log")"
  fi
}

gate() { # <label> <expected final line> <command...>
  label=$1 want=$2
  shift 2
  code=0
  run_gate "$tmp/gate" "$@" || code=$?
  gate_eval "$tmp/gate" "$label" "$want" "$code"
}

command -v cmake >/dev/null 2>&1 || die "cmake is not installed"
jobs=$(sh tools/jobs.sh) || die "cannot determine build parallelism"

# Detect a broken runtime before spending time on the build, APK or ROM.
# The PICA area reports the skip when the compiler lacks sanitizer support.
if [ "$pica" = 1 ]; then
  probe_start=$(date +%s)
  probe_code=0
  probe=$(sh tests/pica/sanitizer-probe.sh) || probe_code=$?
  times=", sanitizer probe $(( $(date +%s) - probe_start )) s"
  case "$probe_code:$probe" in
    "0:ok:   PICA sanitizer runtime"|"0:skip  pica sanitizer run: "?*) ;;
    *) say "FAIL: PICA sanitizer probe (exit $probe_code, result: ${probe:-none})"; failed ;;
  esac
fi

# Build before testing. A failed build can leave stale executables in the build tree.
build_start=$(date +%s)
build() {
  if [ ! -f "$BUILD/CMakeCache.txt" ]; then
    cmake -B "$BUILD" -DCMAKE_BUILD_TYPE=RelWithDebInfo || return 1
  fi
  cmake --build "$BUILD" --parallel "$jobs"
}
build_code=0
mkdir -p "$BUILD" build || die "cannot create build directories"
# Lock only the build. The tools area starts its own docs-only preflight.
( flock 9 && build ) 9>"$BUILD/.preflight.lock" >"$tmp/build" 2>&1 || build_code=$?
times="$times, build $(( $(date +%s) - build_start )) s"
if [ "$build_code" -ne 0 ]; then
  say "FAIL: build ($BUILD)"
  sed 's/^/      /' "$tmp/build"
  failed
fi
for program in romtool pica-replay pica-live; do
  if [ ! -x "$BUILD/$program" ]; then
    say "FAIL: missing executable $BUILD/$program after build"
    failed
  fi
done
GUEST_CXX=${ANDROID_NDK:-$HOME/Tools/android-sdk/ndk/27.2.12479018}/toolchains/llvm/prebuilt/linux-x86_64/bin/armv7a-linux-androideabi34-clang++
if [ ! -x "$GUEST_CXX" ]; then
  say "skip  guest build: no NDK compiler at $GUEST_CXX ($BUILD/guest/guest was not built)"
  skipped="$skipped; guest build"
elif [ ! -x "$BUILD/guest/guest" ]; then
  say "FAIL: the build has the NDK but did not build $BUILD/guest/guest (CMakeLists.txt target guest)"
  failed
fi
say "ok:   build ($BUILD)"

# Only the host renderer reads these. A compiler or library update must
# invalidate warm entries even when the GLSL source has not changed.
cache_setting=${PREFLIGHT_SHADER_CACHE:-}
unset PREFLIGHT_SHADER_CACHE PREFLIGHT_GLSLANG_ID
if [ "$pica" = 1 ] && [ -z "${CI:-}" ] && [ "$cache_setting" != 0 ]; then
  if compiler=$(python3 tools/preflight-shaders.py "$BUILD") && [ -n "$compiler" ] &&
     mkdir -p "$BUILD/preflight-shaders" && cache_dir=$(CDPATH= cd "$BUILD/preflight-shaders" && pwd -P); then
    export PREFLIGHT_SHADER_CACHE="$cache_dir" PREFLIGHT_GLSLANG_ID="$compiler"
  else
    say "warning: continuing without a shader cache" >&2
  fi
fi

# The APK and ROM stage run alongside the fixtures. The APK and template
# builds share build/android-shaderc even with different output directories.
apk_pid=
if [ "$MODE" = full ]; then
  APP_SDK=${ANDROID_SDK:-$HOME/Tools/android-sdk}
  if [ -x "$APP_SDK/ndk/27.2.12479018/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android34-clang++" ] &&
     [ -x "$APP_SDK/build-tools/35.0.0/aapt2" ] && [ -f "$APP_SDK/platforms/android-34/android.jar" ]; then
    run_gate "$tmp/apk" flock build/.apk.lock sh app/build.sh "$BUILD/app" &
    apk_pid=$!
  else
    say "skip  app APK build: no NDK/SDK under $APP_SDK (the device path was not built)"
    skipped="$skipped; app APK build"
  fi
  run_gate "$tmp/rom" sh tests/rom/run.sh &
  rom_pid=$!
fi

if [ "$MODE" = fast ]; then
  # shellcheck disable=SC2086
  gate "fixture tests, areas: $areas" "ROMTOOL TESTS: PASS" sh tests/run.sh $areas
else
  gate "fixture tests (no ROM needed)" "ROMTOOL TESTS: PASS" sh tests/run.sh
fi
gate "repository guard" "GUARD: ok" sh tools/guard-repo.sh

if [ "$MODE" = full ]; then
  gate "repository history" "HISTORY GUARD: ok" sh tools/guard-repo.sh --history
  if [ -n "$apk_pid" ]; then
    code=0
    wait "$apk_pid" || code=$?
    apk_dir=$BUILD/app
    if [ "$code" -eq 0 ]; then
      if [ -s "$apk_dir/oot3d.apk" ]; then
        apk_dir=$(cd "$apk_dir" && pwd)
      else
        echo "missing or empty $apk_dir/oot3d.apk" >>"$tmp/apk"
        code=1
      fi
    fi
    gate_eval "$tmp/apk" "app APK builds (app/build.sh)" "APP BUILD: PASS $apk_dir/oot3d.apk" "$code"
  fi
  code=0
  wait "$rom_pid" || code=$?
  gate_eval "$tmp/rom" "ROM stage (tests/rom/run.sh)" "ROM STAGE: PASS" "$code"
fi

[ "$fail" -eq 0 ] || failed
report_time
if [ "$MODE" = fast ]; then
  # The fast stage covers only its areas, and never the APK or the ROM stage.
  notrun=""
  for a in $all; do
    case " $areas " in *" $a "*) ;; *) notrun="$notrun $a" ;; esac
  done
  [ -z "$notrun" ] || skipped="; test areas${notrun}$skipped"
  skipped="$skipped; the full stage's APK and ROM stage; repository history"
fi
if [ -n "$skipped" ]; then
  say "PREFLIGHT: PASS (skipped: ${skipped#; } — not checked, not green)"
else
  say "PREFLIGHT: PASS"
fi
