# --lever 4 (divider_patch in runtime/guest/main.cpp) makes the game draw every VBlank
# instead of every second one. The game takes one logic step per picture. Compare the
# top-screen checksums from pica-replay digest. Every picture in the control run must
# appear with the lever. In this title replay, a picture first seen at frame f >= 40
# in the control first appeared at (f + 24) / 2 with the lever.
# The lever run's own lines (svc, dsp and capture lines aside) are the plain run's and "lever divider 1".
# Counts only, never pixels (AGENTS.md section 1).
# expect: divider-lever: divider 2 drew 110 top pictures in 240 VBlanks, divider 1 217; all 110 shown, the 99 from frame 40 on at (f + 24) / 2
. tests/rom/lib.sh
lever_pair 4
rm -rf "$OUT/plain-cap" "$OUT/lever-cap"
own() { grep -v -e '^svc ' -e '^dsp: ' -e '^guest: capture ' -e '^guest: lever divider 1$' "$1"; }
if [ "$(own "$OUT/lever.log")" != "$(own "$CONTROL/plain.log")" ] || ! grep -q '^guest: lever divider 1$' "$OUT/lever.log"; then
  echo "the lever run's own lines are not the plain run's"; exit 1
fi
python3 - "$CONTROL/plain.dig" "$OUT/lever.dig" <<'PY'
import sys
def first(path):
    seen = {}
    for line in open(path):
        f = line.split()
        if len(f) == 6 and f[0] == "frame" and f[2] == "top":
            seen.setdefault(f[3], int(f[1]))
    return seen
plain, lever = first(sys.argv[1]), first(sys.argv[2])
missing = sorted(f for p, f in plain.items() if p not in lever)
late = sorted(f for p, f in plain.items() if f >= 40)
bad = [(f, lever.get(p)) for p, f in plain.items() if f >= 40 and lever.get(p) != (f + 24) // 2]
for f in missing[:5]:
    print(f"plain frame {f}: its picture never comes with the lever")
for f, g in sorted(bad)[:5]:
    print(f"plain frame {f}: lever frame {g}, not {(f + 24) // 2}")
shown = f"all {len(plain)} shown" if not missing else f"{len(plain) - len(missing)} of {len(plain)} shown"
at = f"the {len(late)}" if not bad else f"{len(late) - len(bad)} of the {len(late)}"
print(f"divider-lever: divider 2 drew {len(plain)} top pictures in 240 VBlanks, divider 1 {len(lever)}; "
      f"{shown}, {at} from frame 40 on at (f + 24) / 2")
PY
