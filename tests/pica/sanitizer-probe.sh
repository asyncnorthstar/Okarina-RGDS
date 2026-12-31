#!/bin/sh
# A successful link does not show whether the runtime can start and exit
# on this host. Run the probe on the same filesystem as the PICA tests.
set -eu
cd "$(dirname "$0")/../.."
mkdir -p build/fixtures
dir=$(mktemp -d build/fixtures/sanitizer.XXXXXX)
trap 'rm -rf "$dir"' EXIT

echo 'int main() { return 0; }' >"$dir/probe.cpp"
if ! c++ -fsanitize=address,undefined "$dir/probe.cpp" -o "$dir/probe" >"$dir/link.log" 2>&1; then
  # A broken toolchain or an unwritable build directory must fail the check.
  if ! c++ "$dir/probe.cpp" -o "$dir/plain"; then
    cat "$dir/link.log" >&2
    echo "FAIL: cannot build the PICA sanitizer probe even without sanitizers" >&2
    exit 1
  fi
  echo "skip  pica sanitizer run: this compiler has no -fsanitize=address,undefined runtime"
  exit 0
fi

timeout --kill-after=2 10 "$dir/probe" >&2 || {
  echo "FAIL: PICA sanitizer runtime probe exited $?. Check the host diagnostics above." >&2
  exit 1
}
echo "ok:   PICA sanitizer runtime"
