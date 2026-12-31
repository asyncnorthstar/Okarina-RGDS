#!/bin/sh
# Check the download page, README images and release metadata on synthetic releases.
. "$(dirname "$0")/../lib.sh"

for check in site-render site-release-json; do
  if python3 "tests/tools/$check-check.py" "$FIX/$check" >"$FIX/$check.txt" 2>&1 &&
     grep -q '^ok: ' "$FIX/$check.txt" && ! grep -q '^FAIL:' "$FIX/$check.txt"; then
    cat "$FIX/$check.txt"
  else
    echo "FAIL: tests/tools/$check-check.py"
    cat "$FIX/$check.txt"
    fail=1
  fi
done
area_done site
