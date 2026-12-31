# The title's screens change only by DisplayTransfer, on every second frame (ledger
# A359; the app's skip rule 4, app/jni/app.cpp, and replay.h session_screen_changes rest on it):
# a fresh recording of frames 0-1200 (--frames 1200), and in frames 1000-1200 the frames that hold a
# DisplayTransfer (GX 3), whether each is two after the one before, the MEMORY records that
# overlap a framebuffer the screens show, and the colour buffers (PICA register 0x11D) any list
# sets that lie inside one. Counts and frame numbers only. Runs the guest for 1200 frames.
# expect: screens: frames 1000-1200: 101 with a DisplayTransfer, every second frame; MEMORY records into a screen 0, colour buffers in a screen 0
set -eu
rm -rf "$OUT/save" "$OUT/cap"; mkdir -p "$OUT/save"
trap 'rm -rf "$OUT/cap"' EXIT
rc=0
sh tools/run-guest.sh "$ELF" 300 "$GUEST" --romfs "$ROM" --save-dir "$OUT/save" --frames 1200 \
  --capture "$OUT/cap" >"$OUT/run.txt" 2>&1 || rc=$?
if [ "$rc" -ne 4 ] || ! grep -aqx 'guest: END after 1200 frames' "$OUT/run.txt"; then
  echo "the 1200-frame recording ended with exit $rc: $(grep -a '^guest: ' "$OUT/run.txt" | tail -n 1)"
  exit 1
fi
python3 - "$OUT/cap" 1000 <<'EOF'
import struct, sys
d, first = sys.argv[1], int(sys.argv[2])
idx = open(d + "/index.bin", "rb").read()
cap = open(d + "/capture.bin", "rb")
# Stream the frame records in index order (docs/pica-capture.md).
if idx[:16] != struct.pack("<8sII", b"PICAIDX", 1, 16) or len(idx) != 16 + 1201 * 16:
    sys.exit("screens: invalid index for frames 0-1200")
if cap.read(16) != struct.pack("<8sII", b"PICACAP", 1, 16):
    sys.exit("screens: invalid capture header")
n = (len(idx) - 16) // 16
def phys(a):  # replay.cpp physical(): VRAM at 0x1F000000, the linear heap at 0x14000000
    return a - 0x1F000000 + 0x18000000 if a >= 0x1F000000 else a - 0x14000000 + 0x20000000

def screens(info, k):
    # replay.cpp load_screens(): both selected entries must describe mapped RGB8 buffers.
    ranges = []
    for i, rows in enumerate((400, 320)):
        base = 0x40 * i
        slot = info[base]
        if slot > 1 or not info[base + 1] & 1:
            sys.exit(f"screens: invalid FBINFO header at frame {k}")
        addr, right, stride, fmt = struct.unpack_from("<4I", info, base + 8 + 0x1C * slot)
        mode = (fmt >> 4) & 3
        if stride != 720 or fmt & ~0x337 or fmt & 7 != 1 or (fmt >> 8) & 3 == 3 or (
                mode and not (i == 0 and mode == 2 and right == addr)):
            sys.exit(f"screens: unsupported FBINFO layout at frame {k}")
        size = stride * rows
        if not (0x14000000 <= addr <= 0x1C000000 - size or 0x1F000000 <= addr <= 0x1F600000 - size):
            sys.exit(f"screens: unmapped FBINFO buffer at frame {k}")
        ranges.append((addr, size))
    return ranges

shown = None
dt_frames, into, cb_in = [], 0, 0
for k in range(n):
    frame, size, off = struct.unpack_from("<IIQ", idx, 16 + 16 * k)
    if frame != k or off != cap.tell() or size < 16:
        sys.exit(f"screens: invalid index at frame {k}")
    rec = cap.read(size)
    if len(rec) != size or rec[:12] != struct.pack("<4sII", b"FRAM", k, size):
        sys.exit(f"screens: invalid frame header at frame {k}")
    count, = struct.unpack_from("<I", rec, 12)
    if not count:
        sys.exit(f"screens: no final FBINFO at frame {k}")
    if k >= first and shown is None:
        sys.exit(f"screens: unknown screen ranges at frame {k}")
    p, dt, expect_fb = 16, False, False
    for j in range(count):
        t, rs = struct.unpack_from("<II", rec, p)
        if t not in (1, 2, 3, 4) or rs < 16 or p + rs > size or (t == 1 and rs != 40):
            sys.exit(f"screens: invalid record at frame {k}")
        # A transfer has its own FBINFO, separate from the one that closes every frame.
        last = j + 1 == count
        if (expect_fb or last) and (t != 4 or rs != 136 or (expect_fb and last)):
            sys.exit(f"screens: missing or invalid FBINFO at frame {k}")
        if t == 1:
            cmd = rec[p + 8]
            expect_fb = cmd in (3, 4)
            dt |= cmd == 3
        elif t == 4 and expect_fb:
            shown = screens(rec[p + 8:p + rs], k)
            expect_fb = False
        elif t == 3 and k >= first:
            a, s = struct.unpack_from("<II", rec, p + 8)
            into += sum(1 for v in shown if a < v[0] + v[1] and v[0] < a + s)
        elif t == 2 and k >= first:
            w = struct.unpack_from("<%dI" % (struct.unpack_from("<I", rec, p + 12)[0] // 4), rec, p + 16)
            i = 0
            while i + 1 < len(w):  # "Command Header" (GPU_Internal Registers - 3dbrew.html)
                hdr = w[i + 1]; reg, cnt, seq = hdr & 0xFFFF, (hdr >> 20) & 0xFF, hdr >> 31
                for j, v in enumerate([w[i]] + list(w[i + 2:i + 2 + cnt])):
                    if (reg + j if seq else reg) == 0x11D:
                        cb_in += sum(1 for s in shown if phys(s[0]) <= v << 3 < phys(s[0]) + s[1])
                i += 2 + cnt + (cnt & 1)
        p += rs
    if p != size:
        sys.exit(f"screens: wrong record count at frame {k}")
    if dt and k >= first:
        dt_frames.append(k)
even = all(b - a == 2 for a, b in zip(dt_frames, dt_frames[1:]))
print("screens: frames %d-%d: %d with a DisplayTransfer, %s; MEMORY records into a screen %d, "
      "colour buffers in a screen %d" % (first, n - 1, len(dt_frames),
      "every second frame" if even else "not every second frame", into, cb_in))
EOF
