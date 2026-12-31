#!/bin/sh
# Use preflight's build lock, including for two simultaneous tools areas.
set -eu
build=${BUILD:-build}
jobs=$(sh tools/jobs.sh)
flock "$build/.preflight.lock" cmake --build "$build" --parallel "$jobs" --target "$@"
