"""Exercise the ROM checks with synthetic guest data and no game image."""

import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile


def stub(path, body, interpreter="/bin/sh"):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("#!" + interpreter + "\n" + body)
    path.chmod(0o755)


def screens(fault):
    # docs/pica-capture.md. One transfer just before the measured window establishes both screens.
    transfer = struct.pack("<10I", 1, 40, 3, 0, 0, 0, 0, 0, 0, 0)
    fb = bytearray(128)
    for offset, addr in [(0, 0x14000000), (64, 0x14100000)]:
        fb[offset + 1] = 1
        struct.pack_into("<4I", fb, offset + 8, addr, 0, 720, 1)
    info = struct.pack("<II", 4, 136) + fb
    with (root / "capture.bin").open("wb") as cap, (root / "index.bin").open("wb") as idx:
        cap.write(struct.pack("<8sII", b"PICACAP", 1, 16))
        idx.write(struct.pack("<8sII", b"PICAIDX", 1, 16))
        for k in range(1201):
            records = []
            if k >= 998 and k % 2 == 0 and not (fault == "unknown" and k == 998):
                records.append(transfer)
                if fault != "no-info" and not (fault == "no-transfer-info" and k == 1002):
                    records.append(info if fault != "zero" or k != 1002 else info[:8] + bytes(128))
            if fault != "no-info" and not (fault == "no-final" and k == 1011):
                records.append(info)
            body = b"".join(records)
            number = k + int(fault == "index" and k == 999)
            idx.write(struct.pack("<IIQ", number, 16 + len(body), cap.tell()))
            cap.write(struct.pack("<4sIII", b"FRAM", k, 16 + len(body), len(records)) + body)


def check(name, fault="", reason=""):
    script = Path("tests/rom/checks", name + ".sh").resolve()
    out = root / (name + "-" + fault)
    out.mkdir()
    env = dict(PATH=os.defpath, OUT=str(out), FAULT=fault, ROM="synthetic:0:1",
               GUEST="build/guest/guest", ELF="build/import/code.elf")
    result = subprocess.run(["sh", script], cwd=root, env=env, text=True, timeout=15,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    want = next(line[10:] for line in script.read_text().splitlines() if line.startswith("# expect: "))
    if fault:
        ok = result.returncode == 1 and reason in result.stdout
    else:
        ok = result.returncode == 0 and result.stdout.endswith(want + "\n")
    if not ok:
        raise SystemExit(f"{name} {fault or 'control'}: unexpected exit {result.returncode} or verdict\n{result.stdout}")


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    (root / "tools").mkdir()
    (root / "synthetic").touch()
    (root / "build/import").mkdir(parents=True)
    (root / "build/import/code.elf").touch()
    stub(root / "build/guest/guest", "exit 2\n")
    # Keep the actual comparison and filter. Only the boundary and guest produce synthetic data.
    for tool in ("recording.sh", "rom-range.sh"):
        shutil.copyfile(Path("tools") / tool, root / "tools" / tool)
    stub(root / "build/boundary/t_input", """cat >"$OUT/rec/play.input" <<'INPUT'
1 none TOUCH up
+150 START
+6 none
+144 A
+30 none
+70 TOUCH 10 20
+10 TOUCH up
# frame 600 gx 10 ab
# frame 1200 gx 20 cd
# end at frame 1300
INPUT
echo 'guest: enter'
echo 't_input: command exit 4'
""")
    stub(root / "tools/run-guest.sh", """while [ "$#" -gt 0 ]; do
  case "$1" in --frames) frames=$2 ;; --input-script) input=$2 ;; esac
  shift
done
message=enter
hash=ab
if grep -qx '+152 START' "$input"; then
  case "$FAULT" in
    moved-crash) exit 137 ;;
    moved-log) message=other ;;
    moved-missing) hash= ;;
    *) hash=ff ;;
  esac
fi
echo "guest: $message"
if [ -n "$hash" ]; then echo "guest: gx frame 600 lists 10 hash $hash"; fi
echo 'guest: gx frame 1200 lists 20 hash cd'
if grep -qx '1295 HOME' "$input"; then
  case "$FAULT:$frames" in
    home-crash:1296) exit 137 ;;
    home-gx:1296) echo 'guest: gx frame 1200 lists 20 hash ff' ;;
    home-early:1296) echo 'guest: earlier mismatch' ;;
  esac
  echo 'guest: APT notification 1'
  if [ "$FAULT:$frames" = home-wrong:1296 ]; then echo 'guest: incorrect reply'; fi
  if [ "$frames" -gt 1296 ]; then echo 'guest: APT JumpToHomeMenu: wake'; fi
fi
echo "guest: END after $frames frames"
exit 4
""")
    check("record-replay")
    for fault in ("moved-crash", "moved-log", "moved-missing",
                  "home-crash", "home-gx", "home-early", "home-wrong"):
        check("record-replay", fault, "moved" if fault.startswith("moved") else "margin")

    # A correct verdict followed by an abnormal tool exit must also fail.
    (root / "tools/recording.sh").rename(root / "tools/real-recording.sh")
    stub(root / "tools/recording.sh", """sh tools/real-recording.sh "$@"
rc=$?
case "$FAULT:$2" in whole-exit:*/rec|moved-exit:*/moved) exit 7 ;; esac
exit "$rc"
""")
    for fault in ("whole-exit", "moved-exit"):
        check("record-replay", fault, "exit 7")

    stub(root / "tools/run-guest.sh", """mkdir "$OUT/cap"
cp index.bin capture.bin "$OUT/cap/"
echo 'guest: END after 1200 frames'
exit 4
""")
    for fault, reason in [("", ""), ("no-info", "FBINFO"), ("no-final", "FBINFO"),
                          ("no-transfer-info", "FBINFO"), ("index", "index"),
                          ("zero", "FBINFO"), ("unknown", "unknown screen ranges")]:
        screens(fault)
        check("title-screens", fault, reason)

    stub(root / "tools/run-guest.sh", "echo 'guest: END after 300 frames'\nexit 4\n")
    (root / "tools/material-sweep.py").write_text("""import sys
with open(sys.argv[2], "w") as words:
    words.write("variant\\n" * 22346)
print("walk: materials 11173 undecoded 0 (variants 0)")
""")
    stub(root / "build/shader-list", r'''import os
import sys
code = "--code" in sys.argv
fault = os.environ["FAULT"]
key = "af63dc4c8601ec8c"  # FNV-1a of the single byte b"a"
if "--words" in sys.argv:
    print("variant\n" * 22346, end="")
    print("walk: materials 11173 undecoded 0 (variants 0)")
elif "--materials" in sys.argv:
    sys.stdout.write("rows\0a\0" + (key + "a\0") * 1078)
elif "--capture" in sys.argv:
    if not code or fault == "miss":
        print("miss 1 frame 200 draw 5606 fog0")
    elif fault == "empty":
        sys.exit(0)
    elif fault == "stop":
        print("pica: STOP unsupported command")
    frames = 300 if code and fault == "short" else 301
    draws = 0 if code and fault == "zero" else 6000 + int(code and fault == "draws")
    print(f"capture: frames {frames} draws {draws}; vertex config same {draws} other 0; "
          f"vertex glsl same {draws} other 0; fragment programs met 2 listed {1 + code}")
else:
    n = 1078 if code else 1048
    print(f"shader-list: {n} programs (0 count programs) from 11173 materials")
    print("vertex", key)
    if code:
        print("code: 30 programs from 23 code materials, 36 templates filled at start, undecoded 0")
    print(("P " + key + "\n") * n, end="")
''', "/usr/bin/env python3")
    check("shader-list")
    for fault in ("empty", "short", "draws", "zero", "stop", "miss"):
        check("shader-list", fault, "capture with code.elf")

print("ROM VERDICT CHECK: PASS")
