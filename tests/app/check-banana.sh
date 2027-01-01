#!/bin/sh
# BananaOS launch: okarina-import (host build),
# pick.sh, run.sh, install.sh's merge, package.sh's Okarina.sh and its starts on a card, on synthetic
# dumps and systems.conf files only.
# Run by tests/app/run.sh: sh tests/app/check-banana.sh <okarina-import> <scratch dir>
. "$(dirname "$0")/../lib.sh"
set +e
IMP=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); T=$2
rm -rf "$T"; mkdir -p "$T"; T=$(cd "$T" && pwd)
# The card's folder: install.sh refuses a path with a space (the repository's has one).
K=$(mktemp -d)
trap 'rc=$?; rm -rf "$K" "$FIX"; if [ "$rc" -ne 0 ] && [ "$verdict" -eq 0 ]; then echo "FAIL: $0 stopped with exit $rc before its verdict"; fi' EXIT
fail=0
ok() { echo "ok:   $1"; }
no() { echo "FAIL: $1"; fail=1; }
genfix "$T/good.cci" python3 tests/fixtures/make_fixture.py "$T/good.cci" --icon >/dev/null
python3 - "$T/good.cci" "$T" <<'PYEOF'
import struct, sys
d = bytearray(open(sys.argv[1], 'rb').read())
ncch = struct.unpack_from('<I', d, 0x120)[0] * 0x200
def put(name, product):
    e = bytearray(d)
    e[ncch + 0x150:ncch + 0x160] = product.ljust(0x10, b'\0')
    open(sys.argv[2] + '/' + name, 'wb').write(e)
put("Zelda (USA) (En,Fr) O'k.cci", b'CTR-P-AQEE')
put('Europe.3ds', b'CTR-P-AQEP')
put('Japan.3ds', b'CTR-P-AQEJ')
put('other.3ds', b'CTR-P-XXXE')
PYEOF
fixture_builds "$T/Zelda (USA) (En,Fr) O'k.cci"
ROM="$T/Zelda (USA) (En,Fr) O'k.cci"
# id: the build by the headers; a foreign dump one line on stderr and nothing on stdout.
out=$("$IMP" id "$ROM" 2>"$T/err"); rc=$?
case "$rc $out" in "0 "[0-9a-f]*" USA") [ ${#out} -eq 68 ] && ok "okarina-import id names a 64-digit build and USA" || no "id printed '$out'" ;; *) no "id: rc $rc '$out'" ;; esac
out=$("$IMP" id "$T/other.3ds" 2>"$T/err"); rc=$?
[ "$rc" = 1 ] && [ -z "$out" ] && [ "$(wc -l <"$T/err")" = 1 ] && grep -q "^okarina: .*other.3ds: not Ocarina of Time 3D" "$T/err" \
  && ok "id refuses a foreign dump in one line, exit 1" || no "id on a foreign dump: rc $rc '$out' $(cat "$T/err")"
# prepare: imported, then reused; a new mtime or a missing stamp imports again; a refusal preserves a working cache.
mkdir -p "$T/root"
"$IMP" prepare "$ROM" "$T/root" >"$T/p1" 2>"$T/e1"; r1=$?
dir=$(sed -n 's/^dir=//p' "$T/p1"); romfs=$(sed -n 's/^romfs=//p' "$T/p1")
range=$(build/romtool romfs-range "$ROM" 2>/dev/null)
want=$(python3 -c 'import sys; f, o, s = sys.argv[1].rsplit(":", 2); print("%s:%d:%d" % (f, int(o, 16), int(s, 16)))' "$range")
[ "$r1" = 0 ] && grep -q "^import: imported USA" "$T/e1" && [ -f "$dir/code.elf" ] && [ -f "$dir/rom.txt" ] && [ "$romfs" = "$want" ] &&
  cmp -s "$dir/code.elf" "$(build/romtool elf "$ROM" --out "$T/elf" >/dev/null 2>&1; echo "$T/elf/code.elf")" \
  && ok "prepare imports: code.elf as romtool elf writes it, the stamp, the dump's own RomFS range in decimal" || no "prepare: rc $r1 romfs '$romfs' want '$want' $(cat "$T/e1")"
"$IMP" prepare "$ROM" "$T/root" >"$T/p2" 2>"$T/e2"
grep -q "^import: reused" "$T/e2" && cmp -s "$T/p1" "$T/p2" && ok "a second prepare reuses the import" || no "second prepare: $(cat "$T/e2")"
# Damage only the cached output. Each repair must restore romtool's exact bytes once.
case "$dir" in "$T/root/"?*) ;; *) no "unexpected import directory"; exit 1 ;; esac
mkdir -p "$dir/save"
echo keep >"$dir/save/system.dat"
repair() {
  "$IMP" prepare "$ROM" "$T/root" >"$T/result" 2>"$T/log" &&
    grep -q '^import: imported' "$T/log" && cmp -s "$T/p1" "$T/result" &&
    cmp -s "$dir/code.elf" "$T/elf/code.elf" &&
    "$IMP" prepare "$ROM" "$T/root" >/dev/null 2>"$T/log" &&
    grep -q '^import: reused' "$T/log" && echo keep | cmp -s - "$dir/save/system.dat" &&
    ok "$1 repaired once, save kept" || no "$1 repair: $(cat "$T/log")"
}
truncate -s 17 "$dir/code.elf"
repair "short code.elf"
: >"$dir/code.elf"
repair "empty code.elf"
printf X | dd of="$dir/code.elf" conv=notrunc status=none
repair "same-size corruption"
sed -i '1cokarina-import 1
/^elf /d' "$dir/rom.txt"
repair "version 1 stamp"
sed -i '1cokarina-import 2' "$dir/rom.txt"
repair "version 2 stamp"
sed -i '/^elf /s/.$//' "$dir/rom.txt"
repair "incomplete ELF digest"
mv "$dir/rom.txt" "$dir/rom.txt.part"
mkdir "$dir/import.part"
echo partial >"$dir/import.part/code.elf"
repair "interrupted import"
# A file blocking the staging directory forces a write error even as root.
: >"$dir/code.elf"
echo obstacle >"$dir/import.part"
timeout 10 "$IMP" prepare "$ROM" "$T/root" >"$T/result" 2>"$T/log"; rc=$?
[ "$rc" = 1 ] && [ ! -s "$T/result" ] && [ ! -e "$dir/rom.txt" ] &&
  grep -q '^okarina: .*the import could not be written (.*import[.]part:' "$T/log" &&
  echo keep | cmp -s - "$dir/save/system.dat" &&
  ok "blocked repair fails once, names import.part and keeps the save" || no "blocked repair: rc $rc $(cat "$T/log")"
rm "$dir/import.part"
repair "previously blocked import"
touch -d '2020-01-02 03:04:05' "$ROM"
"$IMP" prepare "$ROM" "$T/root" >/dev/null 2>"$T/e3"
grep -q "^import: imported" "$T/e3" && ok "a dump with a new mtime is imported again" || no "changed mtime: $(cat "$T/e3")"
rm "$dir/rom.txt"
"$IMP" prepare "$ROM" "$T/root" >/dev/null 2>"$T/e4"
grep -q "^import: imported" "$T/e4" && ok "a cache without its stamp (an unfinished import) is imported again" || no "no stamp: $(cat "$T/e4")"
cp "$T/other.3ds" "$T/bad.3ds"
out=$("$IMP" prepare "$T/bad.3ds" "$T/root" 2>"$T/e5"); rc=$?
[ "$rc" = 1 ] && [ -z "$out" ] && [ "$(wc -l <"$T/e5")" = 1 ] && ok "prepare refuses a foreign dump in one line, exit 1" || no "prepare foreign: rc $rc"
# pick.sh: our run line for the dump (each path single-quoted, the ' kept), nothing for others.
B="$K/okarina"; mkdir -p "$B"
cp tools/linux/banana/run.sh tools/linux/banana/pick.sh tools/linux/banana/install.sh "$IMP" "$B/"
line=$(sh "$B/pick.sh" "$ROM"); rc=$?
eval "set -- $line"
[ "$rc" = 0 ] && [ "$1" = "$B/run.sh" ] && [ "$2" = "$ROM" ] && [ $# = 2 ] && ok "pick prints run.sh's line with the dump's path intact (spaces, commas, a quote)" || no "pick printed '$line'"
for f in "$T/x.sh" "$T/good.zip"; do
  : >>"$f"; out=$(sh "$B/pick.sh" "$f"); rc=$?
  [ "$rc" = 0 ] && [ -z "$out" ] || { no "pick on $f printed '$out' rc $rc"; continue; }
done
[ "$fail" = 0 ] && ok "pick prints nothing for a .sh and a .zip"
# Every .cci/.3ds/.cia/.cxi goes to run.sh, which says on the panels why one cannot be played.
pk=0
for f in "$T/other.3ds" "$T/a.CIA" "$T/b.cxi" "$T/c.3DS"; do
  : >>"$f"; out=$(sh "$B/pick.sh" "$f"); rc=$?
  set -- "" ""; [ -n "$out" ] && eval "set -- $out"
  [ "$rc" = 0 ] && [ "$1" = "$B/run.sh" ] && [ "$2" = "$f" ] || { no "pick on $f printed '$out' rc $rc"; pk=1; }
done
[ "$pk" = 0 ] && ok "pick prints run.sh's line for a foreign .3ds, a .CIA, a .cxi and a .3DS (run.sh refuses them on the panels)"
# install.sh: idempotent, other sections and keys kept, ext the union with sh cci 3ds cia cxi.
C="$K/banana"; mkdir -p "$C"
printf '[3ds]\nname = Nintendo 3DS\next = sh\nrun = x %%ROM%%\n\n[gba]\next = gba\n' >"$C/systems.conf.default"
printf '# mine\n[gba]\nperf = balanced\n\n[3ds]\next = sh zip\npick = /old %%ROM%%\nperf = steady\n[nds]\nname = X\n' >"$C/systems.conf"
cp "$C/systems.conf" "$T/before"
sh "$B/install.sh" "$C/systems.conf" >/dev/null && cp "$C/systems.conf" "$T/once" && sh "$B/install.sh" "$C/systems.conf" >/dev/null
printf '# mine\n[gba]\nperf = balanced\n\n[3ds]\nperf = steady\npick = %s/pick.sh %%ROM%%\next = sh zip cci 3ds cia cxi\n[nds]\nname = X\n' "$B" >"$T/want"
cmp -s "$T/once" "$T/want" && cmp -s "$C/systems.conf" "$T/once" && cmp -s "$C/systems.conf.before-okarina" "$T/before" \
  && ok "install merges pick and ext into [3ds], keeps the rest and a backup, and a second run changes nothing" || no "install: $(diff "$T/want" "$C/systems.conf" | head -5)"
rm "$C/systems.conf"
sh "$B/install.sh" "$C/systems.conf" >/dev/null
printf '[3ds]\npick = %s/pick.sh %%ROM%%\next = sh cci 3ds cia cxi\n' "$B" >"$T/want2"
cmp -s "$C/systems.conf" "$T/want2" && ok "install makes the card's systems.conf when it has none" || no "install new: $(cat "$C/systems.conf")"
# install.sh --uninstall: [3ds]'s pick and ext back to the card's before the first install, the
# player's later words and anyone else's pick kept, other sections untouched, a second run a no-op.
U="$K/u1"; mkdir -p "$U"; cp "$C/systems.conf.default" "$U/"
cp "$T/before" "$U/systems.conf"
sh "$B/install.sh" "$U/systems.conf" >/dev/null && sh "$B/install.sh" --uninstall "$U/systems.conf" >"$T/u1o" && cp "$U/systems.conf" "$T/u1" &&
  sh "$B/install.sh" --uninstall "$U/systems.conf" >"$T/u1o2"
printf '# mine\n[gba]\nperf = balanced\n\n[3ds]\nperf = steady\npick = /old %%ROM%%\next = sh zip\n[nds]\nname = X\n' >"$T/uwant"
cmp -s "$T/u1" "$T/uwant" && cmp -s "$U/systems.conf" "$T/u1" && cmp -s "$U/systems.conf.before-okarina" "$T/before" && grep -q "taken out" "$T/u1o" && grep -q "nothing to take out" "$T/u1o2" && [ ! -e "$U/systems.conf.okarina-state" ] \
  && ok "uninstall gives [3ds] back the card's own pick and ext, keeps the rest, and a second run changes nothing" || no "uninstall: $(diff "$T/uwant" "$U/systems.conf" | head -5) $(cat "$T/u1o" "$T/u1o2")"
U="$K/u2"; mkdir -p "$U"; cp "$C/systems.conf.default" "$U/"
sh "$B/install.sh" "$U/systems.conf" >/dev/null && sh "$B/install.sh" --uninstall "$U/systems.conf" >/dev/null
printf '[3ds]\n' >"$T/u2want"
cmp -s "$U/systems.conf" "$T/u2want" && ok "uninstall after an install that made the file leaves [3ds] without keys (no empty ext)" || no "uninstall of a made file: $(cat "$U/systems.conf")"
U="$K/u3"; mkdir -p "$U"; cp "$C/systems.conf.default" "$U/"
printf '[3dsx]\npick = %s/pick.sh %%ROM%%\next = cci\n[3ds]\npick = /other/pick %%ROM%%\next = sh cci 3ds zip\nrun = y\n' "$B" >"$U/systems.conf"; cp "$U/systems.conf" "$T/u3want"
sh "$B/install.sh" --uninstall "$U/systems.conf" >"$T/u3o"
cmp -s "$U/systems.conf" "$T/u3want" && grep -q "nothing to take out" "$T/u3o" \
  && ok "uninstall with no state file changes nothing (another pick, cci and 3ds of the card's own stay)" || no "uninstall without state: $(diff "$T/u3want" "$U/systems.conf" | head -5)"
U="$K/u3b"; mkdir -p "$U"; cp "$C/systems.conf.default" "$U/"
printf '[3dsx]\npick = /x %%ROM%%\next = cci\n[3ds]\npick = /old %%ROM%%\next = sh\n' >"$U/systems.conf"
sh "$B/install.sh" "$U/systems.conf" >/dev/null && sed -i 's|^pick = .*pick.sh %ROM%|pick = /other/pick %ROM%|' "$U/systems.conf" && sh "$B/install.sh" --uninstall "$U/systems.conf" >/dev/null
printf '[3dsx]\npick = /x %%ROM%%\next = cci\n[3ds]\npick = /other/pick %%ROM%%\next = sh\n' >"$T/u3bwant"
cmp -s "$U/systems.conf" "$T/u3bwant" && ok "uninstall leaves a pick the player set after the install, takes out only the recorded words, and leaves [3dsx]" || no "uninstall after the player's pick: $(diff "$T/u3bwant" "$U/systems.conf" | head -5)"
U="$K/u4"; mkdir -p "$U"; cp "$C/systems.conf.default" "$U/"
printf '[3ds]\nname = Mine\n' >"$U/systems.conf"; cp "$U/systems.conf" "$T/u4b"
sh "$B/install.sh" "$U/systems.conf" >/dev/null && sed -i 's/^ext = .*/ext = sh cci 3ds cia cxi gba/' "$U/systems.conf" && sh "$B/install.sh" --uninstall "$U/systems.conf" >/dev/null
printf '[3ds]\nname = Mine\next = sh gba\n' >"$T/u4want"
cmp -s "$U/systems.conf" "$T/u4want" && ok "uninstall keeps a word the player added to ext after the install" || no "uninstall later word: $(cat "$U/systems.conf")"
U="$K/u5"; mkdir -p "$U"
sh "$B/install.sh" "$U/systems.conf" "$U/no.default" >/dev/null && sh "$B/install.sh" --uninstall "$U/systems.conf" "$U/no.default" >/dev/null
cmp -s "$U/systems.conf" "$T/u2want" && ok "uninstall with no default file writes no empty ext (which would take [3ds]'s extensions away)" || no "uninstall without a default: $(cat "$U/systems.conf")"
for b in 'ext =' 'ext = zip' 'ext = sh cci'; do
  U="$K/u6"; rm -rf "$U"; mkdir -p "$U"; cp "$C/systems.conf.default" "$U/"
  printf '[3ds]\n%s\n' "$b" >"$U/systems.conf"; cp "$U/systems.conf" "$T/u6b"
  sh "$B/install.sh" "$U/systems.conf" >/dev/null && sh "$B/install.sh" --uninstall "$U/systems.conf" >/dev/null
  cmp -s "$U/systems.conf" "$T/u6b" || { no "uninstall of a card with '$b': $(cat "$U/systems.conf" | tr '\n' '|')"; u6=1; }
done
[ -z "${u6:-}" ] && ok "uninstall gives back a card's own ext exactly: none at all, one without the default's sh, one with cci"
U="$K/u7"; mkdir -p "$U"; cp "$C/systems.conf.default" "$U/"
printf '%s\n' '[3ds]' 'pick = /my\tools\pick %ROM%' >"$U/systems.conf"; cp "$U/systems.conf" "$T/u7b"
sh "$B/install.sh" "$U/systems.conf" >/dev/null && sh "$B/install.sh" --uninstall "$U/systems.conf" >/dev/null
cmp -s "$U/systems.conf" "$T/u7b" && ok "uninstall gives back a pick with backslashes as it was" || no "uninstall backslash pick: $(cat "$U/systems.conf")"
sh "$B/install.sh" --uninstall "$K/none/systems.conf" >/dev/null 2>&1; rc=$?
[ "$rc" = 0 ] && [ ! -e "$K/none" ] && ok "uninstall with no systems.conf changes nothing" || no "uninstall without a file: rc $rc"
# package.sh: Okarina.sh and README.txt only; the payload exactly the named files,
# whatever else lies beside the programs; the same files give the same Okarina.sh.
# Keep this synthetic packaging check runnable on hosts without the NDK.
sdk=${ANDROID_SDK:-$HOME/Tools/android-sdk}
if [ ! -d "${ANDROID_NDK:-$sdk/ndk/27.2.12479018}" ]; then
  export ANDROID_NDK="$T/ndk"
  llvm=$ANDROID_NDK/toolchains/llvm/prebuilt/linux-x86_64
  mkdir -p "$llvm/sysroot"
  echo toolchain >"$llvm/NOTICE"
  echo sysroot >"$llvm/sysroot/NOTICE"
fi
P="$T/bin"; mkdir -p "$P"
python3 -c '
import sys
def elf(path, cls, mach): open(path, "wb").write(b"\x7fELF" + bytes([cls]) + bytes(13) + mach.to_bytes(2, "little") + bytes(44))
elf(sys.argv[1] + "/okarina-ui", 2, 183); elf(sys.argv[1] + "/okarina-import", 2, 183); elf(sys.argv[1] + "/guest", 1, 40); open(sys.argv[1] + "/guest", "ab").write(b"Android")' "$P"
# Give the fixture a real NEEDED entry without a target SDK or host Vulkan.
player() {
  printf 'int stub;\n' | cc -shared -nostdlib -Wl,-soname,"$1" -x c - -o "$P/driver.so" &&
    cc -shared -nostdlib -Wl,--no-as-needed "$P/driver.so" -o "$P/okarina-linux" &&
    printf '\267\000' | dd of="$P/okarina-linux" bs=1 seek=18 conv=notrunc status=none
}
. tools/linux/vulkan/libraries.sh
mkdir "$P/vulkan"
cp "$P/guest" "$P/libguest.so"
for f in $vulkan_libs; do cp "$P/okarina-ui" "$P/vulkan/$f"; done
for f in pan.json NOTICES.txt game.cci recipes.inc okarina-linux libguest.so 0.vert.spv 0.frag.spv; do
  echo fixture >"$P/vulkan/$f"
done
player libother.so.2 && ! sh tools/linux/package.sh --bin "$P" "$T/pkg2" 2>"$T/rejected" &&
  grep -q 'Vulkan-only' "$T/rejected" && ok "reject a player without Vulkan" || no "stale player"
player libvulkan.so.1 || exit 1
mv "$P/vulkan/libvulkan.so.1" "$P/loader"
if sh tools/linux/package.sh --bin "$P" "$T/pkg2" >/dev/null 2>&1; then
  no "package without a Vulkan loader"
else
  ok "a missing private loader blocks packaging"
fi
mv "$P/loader" "$P/vulkan/libvulkan.so.1"
# Give the display enough incompressible data to exercise line wrapping.
python3 -c 'import random, sys; sys.stdout.buffer.write(random.Random(0).randbytes(4096))' >>"$P/okarina-ui"
cp "$ROM" "$P/game.cci"; cp "$dir/code.elf" "$P/code.elf"; : >"$P/romfs.bin"
sh tools/linux/package.sh --bin "$P" "$T/pkg" >/dev/null 2>"$T/pe" ||
  { no "package A (exit $?): $(cat "$T/pe")"; exit 1; }
names=$(cd "$T/pkg" 2>/dev/null && LC_ALL=C ls -A | tr '\n' '|')
skip() { sed -n 's/^SKIP=\([0-9]*\) *$/\1/p' "$1" | head -n 1; }
head -c "$(skip "$T/pkg/Okarina.sh")" "$T/pkg/Okarina.sh" |
  LC_ALL=C awk 'length > 1024 { exit 1 } END { if (!NR) exit 1 }' &&
  ok "short header lines for the BananaOS launcher scan" || no "long shelf script header line"
vers() { sed -n "s/^VERSION='\\(.*\\)'\$/\\1/p" "$1" | head -n 1; }
list=$(tail -c +$(($(skip "$T/pkg/Okarina.sh") + 1)) "$T/pkg/Okarina.sh" | tar -tzf - | tr '\n' '|')
libs=$(printf 'vulkan/%s|' $vulkan_libs)
[ "$names" = "Okarina.sh|README.txt|" ] && [ "$list" = "okarina-linux|okarina-import|libguest.so|run.sh|pick.sh|install.sh|README.txt|LICENSE|THIRD-PARTY.txt|vulkan/pan.json|vulkan/NOTICES.txt|${libs}vulkan/launch.sh|VERSION|" ] &&
  cmp -s "$T/pkg/README.txt" tools/linux/banana/README.txt \
  && ok "package makes Okarina.sh and README.txt; exactly one player and guest with private Vulkan libraries, no game files or external shaders" || no "package: '$names' '$list' $(cat "$T/pe")"
cp "$T/pkg/Okarina.sh" "$T/A.sh"; mkdir -p "$T/relA"; cp "$P/okarina-linux" "$P/okarina-import" "$T/relA/"; cp "$P/guest" "$T/relA/libguest.so"
if sh tools/linux/package.sh --bin "$P" --guest "$P/guest" "$T/repacked" >/dev/null 2>"$T/pe"; then
  cmp -s "$T/A.sh" "$T/repacked/Okarina.sh" && ok "the same files packed twice give the same Okarina.sh" || no "package is not repeatable"
else
  no "repeat package A (exit $?): $(cat "$T/pe")"
fi
if sh tools/linux/package.sh --bin "$P" --guest "$P/code.elf" "$T/pkg2" >/dev/null 2>&1; then no "package took code.elf as the guest"; else ok "package refuses a guest that is not a 32-bit ARM ELF"; fi
# Release B: another okarina-linux, so another version.
printf 'b' >>"$P/okarina-linux"
sh tools/linux/package.sh --bin "$P" --guest "$P/guest" "$T/pkg" >/dev/null 2>"$T/pe" &&
  cp "$T/pkg/Okarina.sh" "$T/B.sh" || { no "package B (exit $?): $(cat "$T/pe")"; exit 1; }
mkdir -p "$T/relB"; cp "$P/okarina-linux" "$P/okarina-import" "$T/relB/"; cp "$P/guest" "$T/relB/libguest.so"
VA=$(vers "$T/A.sh"); VB=$(vers "$T/B.sh")
[ -n "$VA" ] && [ -n "$VB" ] && [ "$VA" != "$VB" ] && ok "another program gives another version ($VA / $VB)" || no "versions '$VA' '$VB'"
(cd / && bash "$OLDPWD/tools/linux/banana/Okarina.sh" >"$T/tpl" 2>&1); rc=$?
[ "$rc" = 2 ] && grep -q "this is the template" "$T/tpl" && ok "the head alone (not packaged) refuses to run" || no "template: rc $rc $(cat "$T/tpl")"
# Use the host importer and a recording player inside the same archive
# layout. Keep the synthetic ARM packages for byte-for-byte install tests.
W="$K/card"; O="$W/okarina"; WC="$W/banana/systems.conf"
mkdir -p "$W/banana" "$W/bin" "$O/0123abcd/save" "$O/0123abcd/mesa-cache" "$O/logs"
printf '[gba]\nperf = balanced\n' >"$WC"; cp "$WC" "$T/conf0"
echo save >"$O/0123abcd/save/system.dat"; echo m >"$O/0123abcd/mesa-cache/x"
echo old >"$O/Install Okarina.sh"
mkdir -p "$O/.okarina-part"; echo junk >"$O/.okarina-part/okarina-linux"
keep() { (cd "$O" && find 0123abcd -type f | LC_ALL=C sort | xargs md5sum); }
keep >"$T/keep0"
cat >"$W/ui" <<'UI'
#!/bin/sh
if [ "$1" = startup ]; then
  [ "$#" = 2 ] || exit 1
  echo "$1 $2 $OKARINA_LANGUAGE $OKARINA_VERSION" >>"$W/said"
  cat >>"$W/said"
  exit 0
fi
echo "$*" >>"$W/said"
if [ "$1" = progress ]; then cat >>"$W/said"; exit 0; fi
if [ -n "$OKARINA_THUMBNAIL" ]; then echo "thumbnail $OKARINA_THUMBNAIL" >>"$W/said"; fi
if [ -n "$OKARINA_PREVIEW" ]; then echo "picture $OKARINA_PREVIEW" >>"$W/said"; fi
if [ -n "$OKARINA_REGION" ]; then
  printf '%s\n' "$OKARINA_FREE_SPACE" >"$W/free-space"
  printf '%s %s %s %s %s\n%s\n' "$OKARINA_VERSION" "$OKARINA_REGION" "$OKARINA_LANGUAGE" "$4" "$1" "$3" >>"$W/home"
  printf '%s %s [%s]\n' "$OKARINA_AUTOSTART" "$4" "$OKARINA_LAST_SAVE" >>"$W/details"
fi
# The first action is the default unless the launcher keeps the focus.
focus=${OKARINA_FOCUS:-${1%%,*}}
printf '%s %s\n%s\n' "$1" "$focus" "$3" >>"$W/menus"
case $1 in
  *,uninstall,back)
    [ "$OKARINA_OPTIONS" = 1 ] && [ "$(printf '%.1s' "$3")" != "$(printf '\t')" ] || exit 1 ;;
  *) [ "$OKARINA_OPTIONS" != 1 ] || exit 1 ;;
esac
[ "$(printf '%s\n' "$1" | tr ',' '\n' | wc -l)" = "$(printf '%s\n' "$3" | wc -l)" ] || exit 1
case ",$1," in *",$focus,"*) ;; *) exit 1 ;; esac
choice=$(head -n 1 "$W/choices")
if [ "$choice" = search ] && [ -f "$W/restored" ]; then mv "$W/restored" "$W/Zelda.3DS"; fi
sed -i '1d' "$W/choices"
case $choice in
  '') exit 1 ;;
  confirm) echo "$focus" ;;
  prev-*) case ",$1," in *",${choice#prev-},"*) echo "$choice" ;; *) exit 1 ;; esac ;;
  back) echo back ;;
  home) echo home ;;
  none)
    [ "$4" = auto ] || exit 1
    # Allow the local update fixture the same two seconds as the real menu.
    if [ -f "$W/asset" ]; then sleep 2; fi
    echo none ;;
  *) case ",$1," in *",$choice,"*) echo "$choice" ;; *) exit 1 ;; esac ;;
esac
UI
chmod +x "$W/ui"
# Never contact GitHub during a synthetic start.
printf '#!/bin/sh\nexit 7\n' >"$W/bin/curl"
chmod +x "$W/bin/curl"
start() {
  cp "$1" "$W/Okarina.sh"
  : >"$W/said"
  : >"$W/home"
  : >"$W/details"
  : >"$W/menus"
  printf '%s\n' "${STUB_ACTIONS:-back}" | tr ' ' '\n' >"$W/choices"
  (cd / && W="$W" OKARINA_DIR="$O" OKARINA_CONF="$WC" OKARINA_UI="$W/ui" PATH="$W/bin:$PATH" bash "$W/Okarina.sh" ${2:+"$2"} >"$W/out" 2>&1)
}
is() {
  for f in okarina-linux okarina-import libguest.so; do cmp -s "$T/$1/$f" "$O/$f" || return 1; done
  for f in run.sh pick.sh install.sh README.txt; do cmp -s "tools/linux/banana/$f" "$O/$f" || return 1; done
  python3 -I tests/app/check-licenses.py "$O" || return 1
  [ "$(cat "$O/VERSION")" = "$2" ]
}
python3 - "$T/A.sh" "$IMP" "$T/host.sh" <<'PY'
import io, hashlib, re, sys, tarfile
from pathlib import Path
src, imp, dest = map(Path, sys.argv[1:])
data = src.read_bytes()
skip = int(re.search(rb'\nSKIP=(\d+)', data)[1])
out = io.BytesIO()
with tarfile.open(fileobj=io.BytesIO(data[skip:]), mode='r:gz') as old, tarfile.open(fileobj=out, mode='w:gz') as new:
    for m in old:
        content = old.extractfile(m).read()
        if m.name == 'okarina-import':
            content = imp.read_bytes()
        if m.name == 'okarina-linux':
            content = b'#!/bin/sh\nprintf "%s\\n" "$OKARINA_VERSION" "$@" >"$W/played"\necho "$OKARINA_LANGUAGE" >"$W/language"\n'
            content += b'echo "${OKARINA_HAS_LAUNCHER:-0}" >>"$W/launcher-runs"\nexit "${STUB_PLAYER_EXIT:-0}"\n'
        m.size = len(content)
        new.addfile(m, io.BytesIO(content))
payload = out.getvalue()
dest.write_bytes(re.sub(rb'\nSUM=[a-f0-9]+', b'\nSUM='+hashlib.sha256(payload).hexdigest().encode(), data[:skip])+payload)
PY
head -c -100 "$T/B.sh" >"$T/Bcut.sh"
start "$T/Bcut.sh"; rc=$?
grep -Fq "OKARINA   /   BananaOS" "$W/said" && ok "installer identifies BananaOS" || no "installer platform"
[ "$rc" = 1 ] && [ ! -e "$O/VERSION" ] && grep -q "Copy Okarina.sh" "$W/said" &&
  ok "a truncated first download can report the error before installation" || no "cut short: $(cat "$W/out")"
printf '#!/bin/sh\necho "disk 1000 999 1 99%% /"\n' >"$W/bin/df"; chmod +x "$W/bin/df"
start "$T/host.sh"; rc=$?; rm "$W/bin/df"
[ "$rc" = 1 ] && grep -q "Available  0 MiB" "$W/said" && [ ! -e "$O/VERSION" ] &&
  ok "space check precedes staging" || no "low space: $(cat "$W/out")"
start "$T/host.sh" && grep -q 'No compatible game' "$W/said" && [ ! -e "$O/VERSION" ] &&
  ok "missing game explains the required format" || no "missing dump"
cp "$T/other.3ds" "$W/other.3ds"
start "$T/host.sh" && grep -q 'not Ocarina' "$W/said" && [ ! -e "$O/VERSION" ] &&
  ok "a foreign game cannot complete the install" || no "foreign game: $(cat "$W/out")"
cp "$ROM" "$T/exefs.cci"
python3 -c '
import struct, sys
d = bytearray(open(sys.argv[1], "rb").read())
n = struct.unpack_from("<I", d, 0x120)[0] * 0x200
e = n + struct.unpack_from("<I", d, n + 0x1A0)[0] * 0x200
d[e + 0xB0] ^= 0x5a
open(sys.argv[1], "wb").write(d)' "$T/exefs.cci"
# Same build, size and mtime. Only a full check detects the damaged ExeFS.
mkdir "$T/source-cache"
cp -p "$ROM" "$T/source.cci"
touch -r "$ROM" "$T/exefs.cci"
reject_damage() {
  "$IMP" prepare "$1" "$T/source-cache" >"$T/result" 2>"$T/log"; rc=$?
  [ "$rc" = 1 ] && [ ! -s "$T/result" ] && grep -q 'the dump is damaged' "$T/log" &&
    ok "$2" || no "$2: rc $rc $(cat "$T/log")"
}
reject_damage "$T/exefs.cci" "cold cache refuses damaged dump"
prime_source() {
  "$IMP" prepare "$T/source.cci" "$T/source-cache" >/dev/null 2>"$T/log" &&
    grep -q '^import: imported' "$T/log" || no "prime source: $(cat "$T/log")"
}
ln "$T/source.cci" "$T/alias.cci" || no "link source"
prime_source
"$IMP" prepare "$T/alias.cci" "$T/source-cache" >/dev/null 2>"$T/log" &&
  grep -q '^import: imported' "$T/log" && ok "another canonical path rechecks the same inode" ||
  no "hard link: $(cat "$T/log")"
prime_source
reject_damage "$T/exefs.cci" "warm cache refuses another dump with matching size and mtime"
"$IMP" prepare "$T/source.cci" "$T/source-cache" >/dev/null 2>"$T/log" &&
  grep -q '^import: reused' "$T/log" && ok "a refused dump preserves the previous cache" ||
  no "previous cache: $(cat "$T/log")"
cp -p "$T/exefs.cci" "$T/replacement.cci" && mv "$T/replacement.cci" "$T/source.cci" || no "replace dump"
reject_damage "$T/source.cci" "warm cache refuses a replacement at the same path"
# Simulate a card whose change time follows mtime. A restored mtime
# then hides an in-place overwrite from every field in the stamp.
cc -shared -fPIC -x c -o "$T/card.so" - <<'CARD' || no "build card fixture"
#include <fcntl.h>
#include <linux/magic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/vfs.h>
int statfs(const char *path, struct statfs *fs) {
  fs->f_type = EXFAT_SUPER_MAGIC;
  return 0;
}
int stat(const char *path, struct stat *st) {
  // Replace the selected path after the ELF has been staged.
  const char *selected = getenv("TEST_SELECTED");
  if (selected && !strcmp(path, selected) && access(getenv("TEST_STAGED"), F_OK) == 0)
    rename(getenv("TEST_OTHER"), selected);
  int rc = fstatat(AT_FDCWD, path, st, 0);
  if (!rc) st->st_ctim = st->st_mtim;
  return rc;
}
CARD
cp -p "$ROM" "$T/source.cci"
card_prepare() {
  LD_PRELOAD="$T/card.so" "$IMP" prepare "$T/source.cci" "$T/source-cache"
}
card_prepare >"$T/card-first" 2>"$T/log" && grep -q '^import: imported' "$T/log" ||
  no "first card import: $(cat "$T/log")"
card_dir=$(sed -n 's/^dir=//p' "$T/card-first")
case "$card_dir" in "$T/source-cache/"?*) ;; *) no "unexpected card directory"; exit 1 ;; esac
cp "$card_dir/rom.txt" "$T/old-stamp"
cp "$card_dir/code.elf" "$T/old-elf"
cp "$ROM" "$T/selected.cci"
cp "$T/exefs.cci" "$T/switch.cci"
TEST_SELECTED="$T/selected.cci" TEST_OTHER="$T/switch.cci" TEST_STAGED="$card_dir/import.part/code.elf" \
  LD_PRELOAD="$T/card.so" "$IMP" prepare "$T/selected.cci" "$T/source-cache" >"$T/result" 2>"$T/log"; rc=$?
[ "$rc" = 1 ] && [ ! -e "$T/switch.cci" ] && grep -q 'dump changed' "$T/log" &&
  cmp -s "$card_dir/rom.txt" "$T/old-stamp" && cmp -s "$card_dir/code.elf" "$T/old-elf" &&
  [ ! -e "$card_dir/import.part" ] && [ ! -e "$card_dir/rom.txt.part" ] &&
  ok "a path swap before publication preserves the Linux cache" || no "source swap: $(cat "$T/log")"
ln "$card_dir/code.elf" "$T/original.elf" || no "link original ELF"
sed -i 's/^romfs .*/romfs 0 1/' "$card_dir/rom.txt"
card_prepare >"$T/card-next" 2>"$T/log" && cmp -s "$T/card-first" "$T/card-next" &&
  [ "$T/original.elf" -ef "$card_dir/code.elf" ] && grep -q '^import: 100 %' "$T/log" && grep -q '^import: reused' "$T/log" &&
  ok "weak metadata forces verification but keeps the verified ELF" || no "card reuse: $(cat "$T/log")"
cp -p "$T/exefs.cci" "$T/source.cci"
card_prepare >"$T/result" 2>"$T/log"; rc=$?
[ "$rc" = 1 ] && [ ! -s "$T/result" ] && grep -q 'the dump is damaged' "$T/log" &&
  ok "matching card metadata cannot hide damage" || no "card damage: rc $rc $(cat "$T/log")"
cp "$T/exefs.cci" "$W/damaged.cci"
STUB_ACTIONS='play back' start "$T/host.sh"; rc=$?
[ "$rc" = 1 ] && grep -q 'Damaged or incomplete' "$W/said" && [ ! -e "$O/VERSION" ] && [ ! -e "$W/played" ] &&
  ok "header alone cannot publish an installation after full verification fails" || no "full verification: $(cat "$W/said")"
grep -q 'Preparing graphics can take several minutes' "$W/said" &&
  grep -Fxq "startup package 0 ${VA%% *}" "$W/said" && grep -Fxq "startup game 0 ${VA%% *}" "$W/said" &&
  ! grep -q '^startup install' "$W/said" &&
  ok "a failed game check stops the first launch at step two" || no "verification steps: $(cat "$W/said")"
rm "$W/damaged.cci"
cp "$ROM" "$W/Zelda.3DS"
STUB_ACTIONS='prev-language prev-language prev-language prev-language back' start "$T/host.sh" &&
  grep -qx 'Language  English' "$W/menus" && grep -qx 'Lingua  Italiano' "$W/menus" &&
  grep -qx 'Idioma  Español' "$W/menus" && grep -qx 'Langue  Français' "$W/menus" &&
  grep -qx 'Sprache  Deutsch' "$W/menus" && grep -q 'Installieren' "$W/said" &&
  grep -qx 'play,language,back language' "$W/menus" && [ ! -e "$O/VERSION" ] &&
  ok "Language changes the text and keeps focus until Back" || no "language/cancel: $(cat "$W/menus")"
cp "$T/Europe.3ds" "$W/another.cci"
STUB_ACTIONS='game play' start "$T/host.sh" && grep -Fxq "startup game 1 ${VA%% *}" "$W/said" && grep -q '100 %' "$W/said" &&
  grep -qx 'play,game,language,back game' "$W/menus" &&
  [ ! -s "$W/home" ] &&
  grep -q 'Zelda.3DS:' "$W/played" && [ -f "$O/VERSION" ] && [ ! -e "$O/.okarina-part" ] &&
  [ "$(head -n 1 "$W/played")" = "${VA%% *}" ] &&
  [ ! -e "$O/Install Okarina.sh" ] && cmp -s "$WC" "$T/conf0" && keep | cmp -s - "$T/keep0" &&
  ok "pick a game, check it and play without a shelf change" || no "direct launch: $(cat "$W/out" "$W/said")"
cover=$W/media/box/Okarina.png
python3 - "$cover" <<'PYICON' && ok "centred gold shelf icon with a white border" || no "wrong shelf icon"
import struct, sys, zlib
sys.path.insert(0, "tests/fixtures")
sys.path.insert(0, "tools/linux/banana")
from make_fixture import icon_pixel
from shelf_icon import cover
white, silver, blue = (255, 255, 255), (214, 219, 189), (0, 0, 255)
pixels = [[white]*8 + [silver, white] + [blue]*30 + [white]*8 for _ in range(48)]
pixels[:2] = [[white]*48 for _ in range(2)]
pixels[-2:] = [[white]*48 for _ in range(2)]
picture = cover(pixels)
for row in pixels[2:-2]:
    assert all(r > g > b for r, g, b in row[:8] + row[-8:])
    assert row[8:40] == [silver, white] + [blue]*30
data = open(sys.argv[1], "rb").read()
assert struct.unpack_from(">II", data, 16) == (512, 512)
raw = zlib.decompress(data[41:])
def pixel(x, y):
    i = y * (512 * 3 + 1) + 1 + x * 3
    return raw[i:i+3]
for i in range(512):
    for j in (0, 39, 472, 511):
        assert pixel(i, j) == pixel(j, i) == bytes(white)
for i in range(40, 472):
    for j in (40, 471):
        for r, g, b in (picture[i][j], picture[j][i]):
            assert r > g > b and b <= 190
assert picture[40][40] != picture[40][471]
def centre(n):
    return int(40 + (44.5 + 9*n) * 432 / 512)
for x, y in ((5, 6), (19, 21), (40, 42)):
    r, g, b = icon_pixel(x, y)
    expected = (r * 255 / 31, g * 255 / 63, b * 255 / 31)
    actual = pixel(centre(x), centre(y))
    assert max(abs(p - q) for p, q in zip(actual, expected)) < 20
PYICON
cmp -s "$cover" "$W/media/label/Okarina.png" && ok "cartridge label matches the cover" || no "wrong cartridge label"
echo custom >"$cover"
grep -E '^(startup|progress) ' "$W/said" >"$W/stages"
printf 'startup %s 1 %s\n' package "${VA%% *}" game "${VA%% *}" install "${VA%% *}" |
  cmp -s - "$W/stages" && grep -qx 1 "$W/language" && grep -q 'für schnellere Starts' "$W/said" &&
  ok "the German setup steps lead into graphics preparation in German" || no "setup flow: $(cat "$W/said")"
rm -f "$W/played" "$W/language"
STUB_ACTIONS='options prev-autostart back back' start "$T/host.sh" &&
  grep -qx 'Autostart  Aus' "$W/menus" && grep -qx 'Autostart  Ein' "$W/menus" &&
  printf '0 wait []\n1 wait []\n' | cmp -s - "$W/details" && [ ! -e "$W/played" ] &&
  ok "the first warm start waits for input and lets the player enable automatic start for next time" ||
  no "default start: $(cat "$W/details" "$W/menus")"
STUB_ACTIONS=none start "$T/host.sh" && grep -q 'Zelda.3DS:' "$W/played" && grep -q '^import: reused' "$O/logs/import-last.txt" &&
  ! grep -Eq '^(startup|progress) ' "$W/said" && grep -qx 1 "$W/language" &&
  grep -Fq "${VA%% *}" "$W/said" && ! grep -Fq "$VA" "$W/said" &&
  ok "warm launch remembers the selection and starts on timeout" || no "warm launch: $(cat "$W/out" "$W/said")"
echo custom | cmp -s - "$cover" && ok "warm launch keeps custom artwork" || no "custom artwork replaced"
home() {
  printf '%s %s 1 %s play,options,back\nSpielen\nOptionen\nVerlassen\n' "${VA%% *}" "$1" "$2"
}
home USA auto | cmp -s - "$W/home" && grep -Fxq '1 auto []' "$W/details" &&
  ok "only Play, Options and Exit appear during automatic start" || no "home: $(cat "$W/home")"
: >"$W/launcher-runs"
STUB_PLAYER_EXIT=42 STUB_ACTIONS='play play back' start "$T/host.sh" &&
  printf '1\n1\n' | cmp -s - "$W/launcher-runs" &&
  { home USA auto; home USA wait; home USA wait; } | cmp -s - "$W/home" &&
  grep -qx 1 "$O/launcher-autostart" &&
  ok "returning from play shows the launcher with automatic start paused, also on a second return" ||
  no "return to launcher: $(cat "$W/home" "$W/launcher-runs" "$W/out")"
STUB_PLAYER_EXIT=1 STUB_ACTIONS='play' start "$T/host.sh"; rc=$?
[ "$rc" = 1 ] && home USA auto | cmp -s - "$W/home" &&
  ok "a failed game exits and a fresh launcher keeps automatic start" || no "failed game: $rc $(cat "$W/home")"
# Refresh the stamp using the simulated card's timestamps, then reuse it.
LD_PRELOAD="$T/card.so" STUB_ACTIONS=play start "$T/host.sh" &&
  LD_PRELOAD="$T/card.so" STUB_ACTIONS=play start "$T/host.sh" &&
  grep -q '^import: reused' "$O/logs/import-last.txt" && grep -q '^import: 100 %' "$W/said" &&
  grep -Fxq "startup game 1 ${VA%% *}" "$W/said" && ! grep -Eq '^startup (package|install)' "$W/said" &&
  ok "a warm exFAT start still shows the required ROM check" || no "card verification: $(cat "$W/said")"
rm -f "$W/played"
STUB_ACTIONS='options home' start "$T/host.sh" && [ ! -e "$W/played" ] &&
  [ "$(grep -Fc "${VA%% *}" "$W/said")" = 2 ] &&
  tail -n 10 "$W/menus" >"$W/options" &&
  printf 'game,language,autostart,check,updates,reset,progress,uninstall,back game\nSpiel  2/2\n\tSprache  Deutsch\nAutostart  Ein\n\tInstallation prüfen\nUpdates suchen\nGrafik-Cache leeren\nSpielstände & Sicherungen\n\tDeinstallieren\n\tZurück\n' |
    cmp -s - "$W/options" &&
  ok "Options places Back last when switching games is available" || no "options: $(cat "$W/menus")"
mv "$W/another.cci" "$T/another.cci"
STUB_ACTIONS='options autostart back back' start "$T/host.sh" &&
  grep -qx 'language,autostart,check,updates,reset,progress,uninstall,back autostart' "$W/menus" &&
  grep -qx 'Autostart  Aus' "$W/menus" && grep -qx 0 "$O/launcher-autostart" &&
  printf '1 auto []\n0 wait []\n' | cmp -s - "$W/details" && [ ! -e "$W/played" ] &&
  ok "turning automatic start off keeps focus and leaves home paused" || no "disable: $(cat "$W/menus")"
STUB_ACTIONS=play start "$T/host.sh" && grep -Fxq '0 wait []' "$W/details" && grep -q 'Zelda.3DS:' "$W/played" &&
  ok "the next start waits for Play" || no "disabled: $(cat "$W/details")"
rm -f "$W/played"
STUB_ACTIONS='options autostart back back' start "$T/host.sh" && grep -qx 1 "$O/launcher-autostart" &&
  printf '0 wait []\n1 wait []\n' | cmp -s - "$W/details" && [ ! -e "$W/played" ] &&
  ok "turning automatic start on only affects the next start" || no "enable: $(cat "$W/details")"
STUB_ACTIONS='options uninstall back back back' start "$T/host.sh" &&
  grep -Fxq "$(printf '\t\tDeinstallieren')" "$W/menus" &&
  grep -qx 'language,autostart,check,updates,reset,progress,uninstall,back language' "$W/menus" &&
  grep -qx 'language,autostart,check,updates,reset,progress,uninstall,back uninstall' "$W/menus" &&
  [ -f "$O/VERSION" ] && [ ! -e "$W/played" ] && { home USA auto; home USA wait; } | cmp -s - "$W/home" &&
  ok "Back is last with one game and B cancels uninstall before leaving Options" || no "options: $(cat "$W/menus")"
# The regional fixtures share a build. Select one with different code to
# verify that the displayed save belongs to the selected build.
genfix "$T/alternate.cci" python3 tests/fixtures/make_fixture.py --code-compressed "$T/alternate.cci" >/dev/null
fixture_builds "$ROM" "$T/alternate.cci"
cp "$T/alternate.cci" "$W/alternate.cci"
first=$O/$("$IMP" id "$ROM" | cut -d' ' -f1)/save/savedata
second=$O/$("$IMP" id "$T/alternate.cci" | cut -d' ' -f1)/save/savedata
mkdir -p "$first/save04.bin" "$second"
echo save >"$first/save00.bin"; touch -t 202412011230 "$first/save00.bin"
echo save >"$first/save01.bin"; touch -t 202412010915 "$first/save01.bin"
echo save >"$second/save02.bin"; touch -t 202502030904 "$second/save02.bin"
echo newer >"$first/system.dat"; echo newer >"$first/save000.bin"
ln -s system.dat "$first/save02.bin"; touch "$first/save03.bin"
STUB_ACTIONS='options game back back' start "$T/host.sh" &&
  printf '1 auto [01.12.2024 12:30]\n1 wait [03.02.2025 09:04]\n' | cmp -s - "$W/details" &&
  ok "home shows the newest nonempty regular save slot for the selected build" || no "save: $(cat "$W/details")"
slot=${second%/save/savedata}/states/slot12
mkdir -p "$slot"
touch "$slot/guest.bin" "$slot/renderer.bin"
touch -t 202503041301 "$slot"
STUB_ACTIONS='options game back back' start "$T/host.sh" &&
  grep -q ' auto play,options,back$' "$W/home" &&
  grep -q ' wait play,continue,options,back$' "$W/home" &&
  grep -Fxq "$(printf 'Fortsetzen\tPlatz 12   /   04.03.2025 13:01')" "$W/home" &&
  grep -qx 'play,continue,options,back options' "$W/menus" &&
  [ "$(grep -c '^game,language,autostart,check,updates,reset,progress,uninstall,back game$' "$W/menus")" = 2 ] &&
  ok "changing games refreshes Continue only on the start screen" || no "state after game switch: $(cat "$W/menus")"
STUB_ACTIONS='options game language back options language back options language back options language language back back' \
  start "$T/host.sh" &&
  grep -qx 'Quitter' "$W/home" && grep -qx 'Salir' "$W/home" && grep -qx 'Esci' "$W/home" &&
  [ "$(grep -Fc '04/03/2025 13:01' "$W/home")" = 3 ] &&
  [ "$(grep -Fc '03/02/2025 09:04' "$W/details")" = 3 ] && grep -qx 1 "$O/launcher-language" &&
  ok "changing language refreshes Exit and both dates on Home" || no "localized home: $(cat "$W/home" "$W/details")"
rm "$W/alternate.cci"
fixture_builds "$ROM"
# Installation checks run from the embedded archive even when the installed
# player is damaged. Keep progress and the original dump under observation.
game=${first%/save/savedata}
other=${second%/save/savedata}
mkdir -p "$game/states/0" "$game/mesa-cache/driver" "$other/mesa-cache"
echo settings >"$game/settings.txt"; echo state >"$game/states/0/state"
echo shader >"$game/mesa-cache/driver/entry"; echo driver >"$game/vulkan-driver.bin"
echo snapshot >"$game/vulkan.bin"; echo other >"$other/mesa-cache/entry"
touch "$game/vulkan.bin.tmp" "$game/vulkan-driver.bin.tmp"
sha256sum "$W/Zelda.3DS" "$first/save00.bin" "$game/settings.txt" "$game/states/0/state" \
  "$other/mesa-cache/entry" "$O/launcher-language" "$O/launcher-autostart" >"$T/progress"
cp "$game/code.elf" "$T/good.elf"
STUB_ACTIONS='options check back back back' start "$T/host.sh" &&
  grep -q 'Installation geprüft' "$W/said" && grep -q '^import: 100 %' "$W/said" &&
  [ ! -e "$O/.okarina-check" ] && [ ! -e "$W/played" ] &&
  ok "a healthy installation checks the complete game without starting it" || no "verify: $(cat "$W/said" "$W/out")"
printf '#!/bin/sh\necho "disk 1000 999 1 99%% /"\n' >"$W/bin/df"; chmod +x "$W/bin/df"
STUB_ACTIONS='options check back back back' start "$T/host.sh" &&
  grep -q 'Speicher freigeben' "$W/said" && [ ! -e "$O/.okarina-check" ] &&
  ok "low space prevents staging a repair" || no "repair space: $(cat "$W/said")"
printf '#!/bin/sh\nexit 1\n' >"$W/bin/df"
STUB_ACTIONS='options check back back back' start "$T/host.sh" &&
  grep -q 'Kein Zugriff auf die Karte' "$W/said" && [ ! -e "$O/.okarina-check" ] &&
  ok "unavailable storage is distinct from low space" || no "storage: $(cat "$W/said")"
rm "$W/bin/df"
head -c -100 "$T/host.sh" >"$T/checkcut.sh"
STUB_ACTIONS='options check back back back' start "$T/checkcut.sh" &&
  grep -q 'Okarina.sh erneut' "$W/said" && cmp -s "$game/code.elf" "$T/good.elf" &&
  ok "a damaged repair source asks for the shelf script again" || no "repair package: $(cat "$W/said")"
mv "$W/Zelda.3DS" "$W/restored"
STUB_ACTIONS='options check search repair back back play' start "$T/host.sh" &&
  grep -q 'Zelda.3DS' "$W/said" && grep -q 'roms/3ds' "$W/said" && grep -q 'auf der Karte bleiben' "$W/said" &&
  grep -q 'Erneut suchen' "$W/said" && grep -q 'Installation geprüft' "$W/said" &&
  grep -q 'Zelda.3DS:' "$W/played" &&
  ok "missing ROM names the file and folder and can be restored without restarting" || no "missing source: $(cat "$W/said")"
rm -f "$W/played"
mv "$W/Zelda.3DS" "$W/kept"; cp "$T/exefs.cci" "$W/Zelda.3DS"
STUB_ACTIONS='options check back back back' start "$T/host.sh" &&
  grep -q 'Spiel fehlt oder ist beschädigt' "$W/said" && ! grep -q 'Installation geprüft' "$W/said" &&
  cmp -s "$game/code.elf" "$T/good.elf" && cmp -s "$W/Zelda.3DS" "$T/exefs.cci" &&
  ok "a damaged source cannot be used to repair an import" || no "bad source: $(cat "$W/said")"
mv "$W/kept" "$W/Zelda.3DS"
# Corrupt a package file without breaking the player. A write fault after
# replacement must be detected on readback. A killed helper must recover
# the previous files before the next start.
cc -shared -fPIC -x c -o "$T/repair.so" - <<'FAULT' || no "build repair fault fixture"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int rename(const char *from, const char *to) {
  int rc = renameat(AT_FDCWD, from, AT_FDCWD, to);
  if (!rc && strstr(from, "/.okarina-check/README.txt")) {
    if (getenv("INTERRUPT_REPAIR")) _exit(70);
    truncate(to, 1);
  }
  return rc;
}
FAULT
echo changed >"$O/README.txt"
LD_PRELOAD="$T/repair.so" STUB_ACTIONS='options check repair back back back' start "$T/host.sh" &&
  grep -q 'Programmdateien fehlen' "$W/said" && grep -q 'Kein Zugriff' "$W/said" &&
  grep -qx changed "$O/README.txt" && [ ! -e "$O/.okarina-repair" ] &&
  ok "failed readback rolls back the repair immediately" || no "repair verification: $(cat "$W/said")"
INTERRUPT_REPAIR=1 LD_PRELOAD="$T/repair.so" STUB_ACTIONS='options check repair back back play' start "$T/host.sh" &&
  grep -q 'Reparatur unterbrochen' "$W/said" && [ ! -e "$W/played" ] && [ -f "$O/.okarina-repair/README.txt" ] &&
  STUB_ACTIONS=play start "$T/host.sh" && grep -q 'Zelda.3DS:' "$W/played" &&
  grep -qx changed "$O/README.txt" && [ ! -e "$O/.okarina-repair" ] &&
  ok "a start after interrupted repair recovers the working installation" || no "repair interruption: $(cat "$W/said")"
rm -f "$W/played"
echo damaged >"$game/code.elf"
STUB_ACTIONS='options check confirm back back' start "$T/host.sh" &&
  grep -qx 'cancel,repair cancel' "$W/menus" && grep -q 'Importierte Spieldaten' "$W/said" &&
  grep -qx damaged "$game/code.elf" && grep -qx changed "$O/README.txt" &&
  ok "repair reports app and game damage and defaults to Cancel" || no "repair cancellation: $(cat "$W/said")"
STUB_ACTIONS='options check repair back back play' start "$T/host.sh" &&
  grep -q 'Installation geprüft' "$W/said" && grep -q 'Zelda.3DS:' "$W/played" &&
  cmp -s "$game/code.elf" "$T/good.elf" && cmp -s "$O/README.txt" tools/linux/banana/README.txt &&
  grep -q '^import: reused' "$O/logs/import-last.txt" && [ ! -e "$O/.okarina-repair" ] &&
  ok "repair rebuilds and verifies app files and game data before Play" || no "repair: $(cat "$W/said")"
rm -f "$W/played" "$O/okarina-import"
STUB_ACTIONS='options check repair back back play' start "$T/host.sh" &&
  grep -q 'Installation geprüft' "$W/said" && cmp -s "$O/okarina-import" "$IMP" &&
  grep -q 'Zelda.3DS:' "$W/played" &&
  ok "the verified package restores a missing importer" || no "missing importer: $(cat "$W/said")"
rm -f "$W/played"
STUB_ACTIONS='options reset confirm back back' start "$T/host.sh" &&
  grep -Fxq "$(printf '\t\tLeeren')" "$W/menus" &&
  grep -qx 'cancel,reset cancel' "$W/menus" && grep -q 'mehrere Minuten' "$W/said" &&
  [ -s "$game/vulkan.bin" ] && [ -s "$game/vulkan-driver.bin" ] && [ -s "$game/mesa-cache/driver/entry" ] &&
  ok "cache reset warns about the next start and defaults to Cancel" || no "cancel reset: $(cat "$W/said")"
STUB_ACTIONS='options reset reset back back back' start "$T/host.sh" &&
  [ ! -e "$game/vulkan.bin" ] && [ ! -e "$game/vulkan-driver.bin" ] && [ ! -e "$game/mesa-cache" ] &&
  [ ! -e "$game/vulkan.bin.tmp" ] && [ ! -e "$game/vulkan-driver.bin.tmp" ] &&
  sha256sum --status -c "$T/progress" && cmp -s "$game/code.elf" "$T/good.elf" &&
  ok "only the selected graphics caches change, all progress and the source survive" || no "reset: $(cat "$W/said")"
mv "$T/another.cci" "$W/another.cci"
STUB_ACTIONS='options back home' start "$T/host.sh" && [ ! -e "$W/played" ] &&
  { home USA auto; home USA wait; } | cmp -s - "$W/home" &&
  grep -qx 'play,options,back options' "$W/menus" &&
  ok "Back returns to home without restarting the countdown" || no "paused home: $(cat "$W/home")"
STUB_ACTIONS='options prev-game back back' start "$T/host.sh" && [ ! -e "$W/played" ] &&
  { home USA auto; home EUR wait; } | cmp -s - "$W/home" &&
  ok "a game chosen in options sets the paused home's region" || no "home region: $(cat "$W/home")"
STUB_ACTIONS='options game back play' start "$T/host.sh" && grep -q 'another.cci:' "$W/played" &&
  STUB_ACTIONS='options game back play' start "$T/host.sh" && grep -q 'Zelda.3DS:' "$W/played" &&
  ok "Play on the start screen uses the game selected in Options" || no "Play after game selection"
rm -f "$W/played"
STUB_ACTIONS='options updates back back back' start "$T/host.sh" && grep -q 'Suche fehlgeschlagen' "$W/said" &&
  grep -qx 'game,language,autostart,check,updates,reset,progress,uninstall,back updates' "$W/menus" &&
  { home USA auto; home USA wait; } | cmp -s - "$W/home" &&
  ok "Back closes the offline message and then Options" || no "offline manual check"
printf '%s\n' "$W/another.cci" >"$O/launch-once"
rm -f "$W/language" "$W/launcher-runs"
start "$T/host.sh" && grep -q 'another.cci:' "$W/played" && [ ! -s "$W/said" ] && [ ! -e "$O/launch-once" ] &&
  grep -qx 1 "$W/language" && grep -qx 0 "$W/launcher-runs" &&
  ok "play.sh launches its selected file once without prompting" || no "developer launch"
# The missing game and its replacement share a prompt. Place accents
# across both cut points in the byte-oriented BananaOS shell.
prefix=$(printf '%028d' 1)
suffix=$(printf '%023d.3DS' 2)
middle=$(printf '%0160d' 3)
renamed="${prefix}ä${middle}ö${suffix}"
printf 'Missing%s-USA.3DS\n' "$middle" >"$O/launcher-game"
mv "$W/Zelda.3DS" "$W/$renamed"
STUB_ACTIONS='game play' start "$T/host.sh" && grep -Fq "$renamed:" "$W/played" &&
  grep -Fxq "$renamed" "$O/launcher-game" &&
  grep -Eq '^Missing[0-9]+\.\.\.[0-9]+-USA\.3DS$' "$W/said" &&
  grep -Fq "Spielen   $prefix...$suffix" "$W/said" &&
  grep -Fxq "startup game 1 ${VA%% *}" "$W/said" && ! grep -Eq '^startup (package|install)' "$W/said" &&
  ok "the prompt shortens both names but Play remembers the full path" || no "renamed dump"
STUB_ACTIONS='options uninstall confirm back back' start "$T/host.sh" &&
  grep -qx 'back,uninstall back' "$W/menus" && grep -q 'Okarina deinstallieren?' "$W/said" &&
  [ "$(grep -Fxc "$(printf '\tDeinstallieren')" "$W/menus")" = 2 ] &&
  [ "$(grep -Fxc "$(printf '\t\tDeinstallieren')" "$W/menus")" = 1 ] && [ -f "$O/VERSION" ] &&
  ok "a second A cancels uninstall and returns to Options" || no "uninstall default: $(cat "$W/menus")"
STUB_ACTIONS='options uninstall home' start "$T/host.sh" && [ -f "$O/VERSION" ] ||
  no "home cancels uninstall"
sh "$O/install.sh" "$WC" >/dev/null
if [ "$(id -u)" != 0 ]; then
  chmod 555 "$W/banana"
  STUB_ACTIONS='options uninstall uninstall back' start "$T/host.sh"; rc=$?
  chmod 755 "$W/banana"
  [ "$rc" = 1 ] && [ -f "$O/pick.sh" ] && [ -f "$O/VERSION" ] &&
    ok "failed legacy cleanup preserves installed programs" || no "legacy cleanup failure"
fi
STUB_ACTIONS='options uninstall uninstall back' start "$T/host.sh" && [ ! -e "$O/VERSION" ] && ! grep -q pick "$WC" &&
  [ ! -e "$O/launcher-autostart" ] && [ -s "$first/save00.bin" ] && [ -s "$second/save02.bin" ] &&
  keep | cmp -s - "$T/keep0" && ok "uninstall from options keeps saves and caches" || no "confirm uninstall"
cp "$T/conf0" "$WC"
start "$T/A.sh" --install-only && is relA "$VA" && cmp -s "$WC" "$T/conf0" && [ ! -s "$W/said" ] &&
  ok "headless deployment uses no panels or shelf edits" || no "first deployment"
touch -d '2001-02-03 04:05:06' "$O"/okarina-linux "$O"/VERSION "$O"/pick.sh
start "$T/A.sh" --install-only && [ -z "$(find "$O/okarina-linux" "$O/VERSION" "$O/pick.sh" -newer "$T/conf0")" ] &&
  ok "same version unpacks nothing" || no "second deployment"
start "$T/B.sh" --install-only && is relB "$VB" && keep | cmp -s - "$T/keep0" &&
  ok "update preserves saves and caches" || no "update"
start "$T/A.sh" --install-only && is relA "$VA" && keep | cmp -s - "$T/keep0" &&
  ok "older release can replace a newer release" || no "older after newer"
rm -f "$O/VERSION" "$O/pick.sh"; mkdir -p "$O/.okarina-part"
start "$T/A.sh" --install-only && is relA "$VA" && [ ! -e "$O/.okarina-part" ] &&
  ok "interrupted install is repaired" || no "interrupted"
printf '#!/bin/sh\ncase "$*" in *libguest.so*) exit 1 ;; esac\nexec %s "$@"\n' "$(command -v mv)" >"$W/bin/mv"; chmod +x "$W/bin/mv"
start "$T/B.sh" --install-only; rc=$?; rm "$W/bin/mv"
[ "$rc" = 1 ] && [ ! -e "$O/VERSION" ] && [ ! -e "$O/pick.sh" ] && cmp -s "$T/relB/okarina-linux" "$O/okarina-linux" &&
  start "$T/A.sh" --install-only && is relA "$VA" && keep | cmp -s - "$T/keep0" &&
  ok "failed swap blocks the old shelf until repaired" || no "half swap"
start "$T/Bcut.sh"; rc=$?
[ "$rc" = 1 ] && is relA "$VA" && grep -q "Copy Okarina.sh" "$W/said" &&
  ok "damaged update preserves the installation" || no "bad update"
for f in THIRD-PARTY.txt libguest.so; do
  rm -f "$O/$f"
  start "$T/A.sh" --install-only && is relA "$VA" && ok "missing $f repaired" || no "repair $f"
done
python3 -c '
import sys
d = open(sys.argv[1], "rb").read()
i = d.index(b"\nVERSION=\x27") + 10
j = d.index(b"\x27", i) - 1
d = d[:j] + (b"0" if d[j:j + 1] != b"0" else b"1") + d[j + 1:]
open(sys.argv[2], "wb").write(d)' "$T/B.sh" "$T/Bver.sh"
start "$T/Bver.sh"; rc=$?
[ "$rc" = 1 ] && is relA "$VA" && [ ! -e "$O/.okarina-part" ] && grep -q "version does not match" "$O/logs/install.log" \
  && ok "a head whose VERSION is not its payload's changes nothing" || no "version mismatch: rc $rc $(cat "$W/out")"
# Check the cache's other keys, pick's extension filter, install's section bounds,
# and no hash read from the dump in a refusal.
"$IMP" prepare "$ROM" "$T/root" >"$T/f1" 2>"$T/fe1"; dir=$(sed -n 's/^dir=//p' "$T/f1")
rm -f "$dir/code.elf"
"$IMP" prepare "$ROM" "$T/root" >/dev/null 2>"$T/fe2"
grep -q "^import: imported" "$T/fe2" && [ -f "$dir/code.elf" ] && ok "a stamp without code.elf is imported again" || no "stamp without code.elf: $(cat "$T/fe2")"
cp "$ROM" "$T/zip.cci"; cp "$ROM" "$T/game.zip"
sh "$B/pick.sh" "$T/zip.cci" >"$T/fz1"; sh "$B/pick.sh" "$T/game.zip" >"$T/fz2"
[ -s "$T/fz1" ] && [ ! -s "$T/fz2" ] && ok "pick prints nothing for an accepted dump named .zip" || no "pick on game.zip printed '$(cat "$T/fz2")'"
cp "$ROM" "$T/grow.cci"
"$IMP" prepare "$T/grow.cci" "$T/root" >/dev/null 2>&1
touch -r "$T/grow.cci" "$T/ref"; printf x >>"$T/grow.cci"; touch -r "$T/ref" "$T/grow.cci"
"$IMP" prepare "$T/grow.cci" "$T/root" >/dev/null 2>"$T/fe3"
! grep -q "^import: reused" "$T/fe3" && ok "a dump of another size with the same mtime is not reused" || no "size change reused: $(cat "$T/fe3")"
printf '[gba]\npick = /x %%ROM%%\next = gba\n[3dsx]\next = a\npick = /y\n[3ds]\next = sh\n' >"$C/f.conf"
sh "$B/install.sh" "$C/f.conf" "$C/none" >/dev/null
printf '[gba]\npick = /x %%ROM%%\next = gba\n[3dsx]\next = a\npick = /y\n[3ds]\npick = %s/pick.sh %%ROM%%\next = sh cci 3ds cia cxi\n' "$B" >"$T/fwant"
cmp -s "$C/f.conf" "$T/fwant" && ok "install leaves pick and ext of [gba] and [3dsx] alone" || no "install other sections: $(diff "$T/fwant" "$C/f.conf" | head -5)"
"$IMP" prepare "$T/exefs.cci" "$T/root" >/dev/null 2>"$T/fe4"; rc=$?
[ "$rc" = 1 ] && grep -q "^okarina: .*the dump is damaged" "$T/fe4" && ! grep -Eq "[0-9a-f]{64}|expected" "$T/fe4" \
  && ok "a damaged ExeFS is refused without the hashes read from the dump" || no "damaged ExeFS: rc $rc $(cat "$T/fe4")"
# run.sh with a stand-in okarina-linux that records its arguments: the dump's own RomFS range and
# the build's folder reach it intact, its exit code is run.sh's, and a refused dump starts nothing.
cat >"$B/okarina-linux" <<'EOF'
#!/bin/sh
[ "$LD_LIBRARY_PATH" = "$(dirname "$0")/vulkan" ] || exit 8
printf '%s\n' "$@" >"$(dirname "$0")/args"
exit 7
EOF
chmod +x "$B/okarina-linux"
mkdir "$B/vulkan"
cp tools/linux/vulkan/launch.sh "$B/vulkan/"
cp "$P/libguest.so" "$B/"
cp "$P/vulkan/libvulkan_panfrost.so" "$B/vulkan/"
mkdir -p "$T/ro ms"; cp "$ROM" "$T/ro ms/-a \$b O'k.cci"
eval "$(sh "$B/pick.sh" "$T/ro ms/-a \$b O'k.cci")"; rc=$?
"$IMP" prepare "$T/ro ms/-a \$b O'k.cci" "$B" >"$T/fr" 2>/dev/null
printf -- '--files\n%s\n--libs\n%s\n--image\ncode.elf\n--save\nsave\n--audio\n1\n--audio-hw\n22\n--audio-buffer\n40\n--romfs\n%s\n' "$(sed -n 's/^dir=//p' "$T/fr")" "$B" "$(sed -n 's/^romfs=//p' "$T/fr")" >"$T/fargs"
[ "$rc" = 7 ] && cmp -s "$B/args" "$T/fargs" && [ -f "$(sed -n 's/^dir=//p' "$T/fr")/code.elf" ] && ls "$B"/logs/okarina-*.log >/dev/null 2>&1 \
  && ok "run.sh starts okarina-linux on the dump's import (a path with a space, \$, ' and a leading -) and returns its exit" || no "run.sh: rc $rc $(diff "$T/fargs" "$B/args" | head -4)"
rm -f "$B/args"
sh "$B/run.sh" "$T/exefs.cci"; rc=$?
# The refusal on the panels: okarina-linux --message with the file's name and import's reason.
[ "$rc" = 1 ] && [ "$(sed -n 1p "$B/args")" = --message ] && sed -n 2p "$B/args" | grep -q "^Okarina cannot start this file:$" &&
  sed -n 3p "$B/args" | grep -qx "exefs.cci" && sed -n 5p "$B/args" | grep -q "^the dump is damaged" && [ "$(sed -n 6,7p "$B/args" | tr '\n' ' ')" = "--message-keys any " ] &&
  ! grep -q -- --files "$B/args" && grep -q "okarina: not started: the dump is damaged" "$(ls -1t "$B"/logs/okarina-*.log | head -n 1)" \
  && ok "run.sh on a refused dump shows import's reason with the file's name on the panels, logs it, starts no game and exits 1" || no "run.sh refused dump: rc $rc, args $(cat "$B/args" 2>/dev/null | tr '\n' '|')"
rm -f "$B/args"
sh "$B/run.sh" "$T/other.3ds"; rc=$?
[ "$rc" = 1 ] && sed -n 5p "$B/args" | grep -q "^not Ocarina of Time 3D" && ! grep -q -- --files "$B/args" \
  && ok "run.sh on another game's dump says so on the panels" || no "run.sh other game: rc $rc, args $(cat "$B/args" 2>/dev/null | tr '\n' '|')"
cp "$ROM" "$T/real.cia"; rm -f "$B/args"
sh "$B/run.sh" "$T/real.cia"; rc=$?
[ "$rc" = 1 ] && sed -n 5p "$B/args" | grep -q "^A .cia file is an install package" && ! grep -q -- --files "$B/args" \
  && ok "run.sh on a .cia (even one holding a good dump) says a .cia is not a card dump and starts nothing" || no "run.sh .cia: rc $rc, args $(cat "$B/args" 2>/dev/null | tr '\n' '|')"
# Check install.sh --uninstall's section bounds, an ext equal to the default's, a word
# the player took out, and no temporary file left beside the card's file.
U="$K/f1"; mkdir -p "$U"; cp "$C/systems.conf.default" "$U/"
printf '[3ds]\next = sh\n' >"$U/systems.conf"; cp "$U/systems.conf" "$T/f1b"
sh "$B/install.sh" "$U/systems.conf" >/dev/null && sh "$B/install.sh" --uninstall "$U/systems.conf" >/dev/null; t1=$(ls "$U" | grep -c okarina-tmp)
sh "$B/install.sh" --uninstall "$U/systems.conf" >/dev/null; t2=$(ls "$U" | grep -c okarina-tmp)
cmp -s "$U/systems.conf" "$T/f1b" && [ "$t1$t2" = 00 ] \
  && ok "uninstall gives back a card's own ext equal to the default's and leaves no temporary file" || no "uninstall own default ext: $(tr '\n' '|' <"$U/systems.conf") $(ls "$U")"
U="$K/f2"; mkdir -p "$U"; cp "$C/systems.conf.default" "$U/"
printf '[gba]\next = gba\npick = /g %%ROM%%\n[3ds]\nname = A\npick = /mine %%ROM%%\n[nds]\npick = /n %%ROM%%\n' >"$U/systems.conf"; cp "$U/systems.conf" "$T/f2b"
sh "$B/install.sh" "$U/systems.conf" >/dev/null && sh "$B/install.sh" --uninstall "$U/systems.conf" >/dev/null
cmp -s "$U/systems.conf" "$T/f2b" \
  && ok "uninstall reads the backup's pick and ext from its [3ds] only (another section's pick and ext do not count)" || no "uninstall backup bounds: $(diff "$T/f2b" "$U/systems.conf" | head -5)"
U="$K/f3"; mkdir -p "$U"
printf '[3ds]\next = sh gba\n' >"$U/systems.conf.default"; printf '[3ds]\nname = A\n' >"$U/systems.conf"
sh "$B/install.sh" "$U/systems.conf" >/dev/null && sed -i 's/^ext = .*/ext = sh cci 3ds cia cxi/' "$U/systems.conf" && sh "$B/install.sh" --uninstall "$U/systems.conf" >/dev/null
printf '[3ds]\nname = A\next = sh\n' >"$T/f3want"
cmp -s "$U/systems.conf" "$T/f3want" && ok "uninstall keeps an ext from which the player took one of the default's words" || no "uninstall player's removal: $(tr '\n' '|' <"$U/systems.conf")"
# Two install/uninstall cycles with the player's edits between them give back the card of the
# second install; a backup left from a card file that is
# gone is not used for a new one.
Y="$K/cycle"; mkdir -p "$Y"; printf '[3ds]\next = sh\n' >"$Y/systems.conf.default"
printf '[3ds]\npick = /old %%ROM%%\next = sh zip\n' >"$Y/systems.conf"
sh "$B/install.sh" "$Y/systems.conf" >/dev/null && sh "$B/install.sh" --uninstall "$Y/systems.conf" >/dev/null
printf '[3ds]\npick = /new %%ROM%%\next = sh zip cci\n' >"$Y/systems.conf"; cp "$Y/systems.conf" "$T/ymine"
sh "$B/install.sh" "$Y/systems.conf" >/dev/null && sh "$B/install.sh" "$Y/systems.conf" >/dev/null &&
  sh "$B/install.sh" --uninstall "$Y/systems.conf" >/dev/null && cp "$Y/systems.conf" "$T/y1" && sh "$B/install.sh" --uninstall "$Y/systems.conf" >/dev/null
cmp -s "$T/y1" "$T/ymine" && cmp -s "$Y/systems.conf" "$T/ymine" \
  && ok "a second install/uninstall cycle gives back the card as it was before that install (a repeated install or uninstall changes nothing)" || no "second cycle: want '$(tr '\n' '|' <"$T/ymine")', got '$(tr '\n' '|' <"$Y/systems.conf")'"
printf '[3ds]\npick = /mine %%ROM%%\next = sh zip\n' >"$Y/systems.conf"; cp "$Y/systems.conf" "$T/ymine2"
sh "$B/install.sh" "$Y/systems.conf" >/dev/null && sed -i 's/^ext = .*/ext = sh zip cci/' "$Y/systems.conf" &&
  sh "$B/install.sh" "$Y/systems.conf" >/dev/null && sh "$B/install.sh" --uninstall "$Y/systems.conf" >/dev/null
cmp -s "$Y/systems.conf" "$T/ymine2" && ok "an install that rewrites a card already holding Okarina's pick keeps the backup of the card before it" || no "repeated install rewrote the backup: $(tr '\n' '|' <"$Y/systems.conf")"
rm "$Y/systems.conf" "$Y/systems.conf.okarina-state" 2>/dev/null
sh "$B/install.sh" "$Y/systems.conf" >/dev/null && sh "$B/install.sh" --uninstall "$Y/systems.conf" >/dev/null
[ ! -e "$Y/systems.conf.okarina-state" ] && printf '[3ds]\n' | cmp -s - "$Y/systems.conf" \
  && ok "an install that makes the card file uninstalls to [3ds] without keys, and the state file goes" || no "made card: $(tr '\n' '|' <"$Y/systems.conf")"
# Install from two folders (Okarina moved), a second uninstall after
# the player's edit, a repeated install onto a made card; and a card installed before the state
# file existed (old install.sh: Okarina's pick, no state).
B2="$K/moved/okarina"; mkdir -p "$B2"; cp "$B/install.sh" "$B2/"
Z="$K/rr"; zcard() { rm -rf "$Z"; mkdir -p "$Z"; printf '[3ds]\next = sh\n' >"$Z/systems.conf.default"; }
zcard; printf '[3ds]\npick = /old %%ROM%%\next = sh zip\n' >"$Z/systems.conf"; cp "$Z/systems.conf" "$T/zw"
sh "$B/install.sh" "$Z/systems.conf" >/dev/null; sh "$B2/install.sh" "$Z/systems.conf" >/dev/null; sh "$B2/install.sh" --uninstall "$Z/systems.conf" >/dev/null
cmp -s "$Z/systems.conf" "$T/zw" && ok "install from two folders, then uninstall, gives back the player's card" || no "two folders: $(tr '\n' '|' <"$Z/systems.conf")"
zcard; printf '[3ds]\npick = /old %%ROM%%\next = sh zip\n' >"$Z/systems.conf"
sh "$B/install.sh" "$Z/systems.conf" >/dev/null; sh "$B/install.sh" --uninstall "$Z/systems.conf" >/dev/null
sed -i 's/^ext = .*/ext = sh zip cci/' "$Z/systems.conf"; cp "$Z/systems.conf" "$T/zw"
sh "$B/install.sh" --uninstall "$Z/systems.conf" >/dev/null
cmp -s "$Z/systems.conf" "$T/zw" && ok "a second uninstall after the player added cci leaves the card alone" || no "second uninstall: $(tr '\n' '|' <"$Z/systems.conf")"
zcard
sh "$B/install.sh" "$Z/systems.conf" >/dev/null; sed -i 's/^ext = .*/ext = sh cci/' "$Z/systems.conf"
sh "$B/install.sh" "$Z/systems.conf" >/dev/null; sh "$B/install.sh" --uninstall "$Z/systems.conf" >/dev/null
! grep -q "pick.sh" "$Z/systems.conf" && ok "uninstall after a repeated install onto a made card takes Okarina's pick out" || no "repeated install on a made card: $(tr '\n' '|' <"$Z/systems.conf")"
zcard; printf '[3ds]\npick = %s/pick.sh %%ROM%%\next = sh cci 3ds\n' "$B" >"$Z/systems.conf"
sh "$B/install.sh" "$Z/systems.conf" >"$T/zo" && cp "$Z/systems.conf" "$T/zi" && sh "$B/install.sh" --uninstall "$Z/systems.conf" >/dev/null
printf '[3ds]\npick = %s/pick.sh %%ROM%%\next = sh cci 3ds cia cxi\n' "$B" | cmp -s - "$T/zi" && printf '[3ds]\n' | cmp -s - "$Z/systems.conf" \
  && ok "a card installed before the state file (Okarina's pick, sh cci 3ds, no state): install adds cia cxi and records them, uninstall then takes all of Okarina's out" || no "pre-state card: $(tr '\n' '|' <"$Z/systems.conf") $(cat "$T/zo")"
# Simulate an update from a package with a second player.
for f in okarina-linux libguest.so 0.vert.spv 0.frag.spv; do cp "$P/vulkan/$f" "$O/vulkan/"; done
rm -f "$O/VERSION"
sh tools/linux/package.sh --bin "$P" --guest "$P/guest" "$T/linux" >/dev/null &&
  start "$T/linux/Okarina.sh" --install-only && [ -f "$O/vulkan/libvulkan_panfrost.so" ] &&
  python3 -I tests/app/check-licenses.py "$O" && cmp -s "$P/vulkan/NOTICES.txt" "$O/vulkan/NOTICES.txt" &&
  [ ! -e "$O/vulkan/game.cci" ] && [ ! -e "$O/vulkan/recipes.inc" ] &&
  keep | cmp -s - "$T/keep0" && ok "Linux update adds the private driver and excludes game files" || no "Linux install"
cp "$IMP" "$O/okarina-import"
for f in okarina-linux libguest.so 0.vert.spv 0.frag.spv; do
  [ ! -e "$O/vulkan/$f" ] || no "obsolete $f left after update"
done
cat >"$O/okarina-linux" <<'STUB'
#!/bin/sh
[ "$LD_LIBRARY_PATH" = "$(dirname "$0")/vulkan" ] || exit 8
if [ "$1" = --message ]; then echo "$2"; exit 0; fi
if [ "$9" = --check-state ]; then
  echo "${10}" >>"$W/checks"
  echo "state ${10}" >>"$W/said"
  [ "${10}" = preview ] || [ -n "$8" ] || exit 2
  case "${10}" in
    preview) [ -z "$8" ] || exit 2 ;;
    latest)
      [ ! -f "$W/changed" ] || { echo 'slot7|1735732800|changed'; exit 0; }
      [ ! -f "$W/older" ] || { echo 'slot2|1735732700|older'; exit 0; } ;;
    'slot2|1735732700|older') echo "${10}"; exit 0 ;;
    *) exit 2 ;;
  esac
  echo 'slot7|1735732800|original'
  exit 0
fi
[ "${#VK_PLAY_KEY}" = 64 ] || exit 9
[ -z "${OKARINA_HAS_LAUNCHER:-}" ] || [ ! -f "$XDG_CACHE_HOME/.play-build" ] || exit 10
printf '%s\n' "$@" >"$(dirname "$0")/args"
echo "$VK_DRIVER_FILES $XDG_CACHE_HOME $OKARINA_VULKAN_PLAY"
STUB
chmod +x "$O/okarina-linux"
sed 's/^H4sI/AAAA/' "$T/linux/Okarina.sh" >"$T/bad-display.sh"
start "$T/bad-display.sh"; rc=$?
[ "$rc" = 1 ] && grep -q 'Copy Okarina.sh' "$W/out" &&
  ok "damaged display uses installed player with private loader" || no "damaged display"
echo obsolete >"$O/renderer.txt"
echo "--files $dir --input play.input --native 1 --render 640x384:640x480" >"$O/next-run.txt"
[ "$(sh "$O/run.sh" "$ROM")" = "$O/vulkan/pan.json $dir 1" ] &&
  [ "$(tail -n 6 "$O/args" | paste -sd ' ' -)" = "--input play.input --native 1 --render 640x384:640x480" ] &&
  ok "Vulkan replay uses the replay cache and forwards display choices" || no "Linux replay"
for game in "$ROM" "$T/Europe.3ds" "$T/Japan.3ds"; do
  files=$("$IMP" prepare "$game" "$O" 2>/dev/null | sed -n 's/^dir=//p')
  [ -n "$files" ] || { no "fixture import $game"; continue; }
  echo render=1 >"$files/settings.txt"
  [ "$(sh "$O/run.sh" "$game")" = "$O/vulkan/pan.json $files 1" ] &&
    ! grep -Eq '^--(native|render)$' "$O/args" &&
    ok "Vulkan respects saved size and ignores renderer.txt for $(basename "$game")" || no "launch $game"
done
# Reuse the second build to exercise a stale request after the host disconnects.
fixture_builds "$ROM" "$T/alternate.cci"
us=$("$IMP" prepare "$ROM" "$O" 2>/dev/null | sed -n 's/^dir=//p')
replay=$O/replay/test
mkdir -p "$replay"
cp "$us/code.elf" "$replay/code.elf"
echo "$us" >"$replay/.play-build"
queue_replay() {
  printf '%s\n' "--files $replay --save replay-save --frames 8" "play-build=$us" >"$O/next-run.txt"
  rm -f "$O/args"
}
queue_replay
sh "$O/run.sh" "$T/alternate.cci"; rc=$?
[ "$rc" = 1 ] && [ ! -e "$O/args" ] && [ ! -e "$O/next-run.txt" ] &&
  grep -q "pending replay does not match" "$O"/logs/okarina-*.log &&
  ok "a stale replay cannot override another build" || no "stale replay"
queue_replay
[ "$(OKARINA_HAS_LAUNCHER=1 sh "$O/run.sh" "$ROM")" = "$O/vulkan/pan.json $replay 1" ] &&
  [ ! -e "$O/next-run.txt" ] && grep -qx replay-save "$O/args" &&
  ok "the matching import consumes the replay" || no "matching replay"
queue_replay
echo changed >"$replay/code.elf"
sh "$O/run.sh" "$ROM"; rc=$?
[ "$rc" = 1 ] && [ ! -e "$O/args" ] && [ ! -e "$O/next-run.txt" ] &&
  ok "a changed replay ELF is refused at launch" || no "changed replay ELF"
fixture_builds "$ROM"
# Continue shows a preview before asking the importer or guest to check anything.
cp "$ROM" "$W/resume.cci"
echo resume.cci >"$O/launcher-game"
mkdir -p "$us/states/slot7"
touch "$us/states/slot7/guest.bin" "$us/states/slot7/renderer.bin"
touch -t 202501011200 "$us/states/slot7"
mkdir "$us/states/slot7.old" "$us/states/quick.old"
touch "$us/states/slot7.old/guest.bin" "$us/states/slot7.old/renderer.bin" "$us/states/slot7.old/OOT3DSST"
touch "$us/states/quick.old/guest.bin" "$us/states/quick.old/renderer.bin"
ln -s slot7.old "$us/states/slot9"
STUB_ACTIONS='confirm' start "$T/linux/Okarina.sh" &&
  grep -Fxq "$(printf 'Continue\tSlot 7   /   2025-01-01 12:00')" "$W/home" &&
  grep -Fxq "thumbnail $us/states/slot7/picture.ppm" "$W/said" &&
  grep -Eq '^([0-9]+ MiB|[0-9]+\.[0-9] GiB) free$' "$W/free-space" &&
  [ ! -e "$W/checks" ] && ! grep -qx -- --state "$O/args" &&
  ok "Home shows state metadata and free space without checking a state" || no "default Play with a state: $(cat "$W/home" "$W/free-space")"
touch "$us/states/quick.old/OOT3DSST"
touch -t 202503041301 "$us/states/quick.old"
STUB_ACTIONS='back' start "$T/linux/Okarina.sh" &&
  grep -Fxq "$(printf 'Continue\tQuick   /   2025-03-04 13:01')" "$W/home" &&
  grep -Fxq "thumbnail $us/states/quick.old/picture.ppm" "$W/said" &&
  [ ! -e "$W/checks" ] && [ -f "$us/states/quick.old/OOT3DSST" ] && [ ! -e "$us/states/quick" ] &&
  ok "Home reads the newest recoverable Quick without changing it" || no "Quick hint: $(cat "$W/home")"
rm "$us/states/slot9"
rm -r "$us/states/slot7.old" "$us/states/quick.old"
STUB_ACTIONS='options back back' start "$T/linux/Okarina.sh" &&
  grep -qx 'play,continue,options,back play' "$W/menus" &&
  grep -qx 'play,continue,options,back options' "$W/menus" &&
  grep -qx 'game,language,autostart,check,updates,reset,progress,uninstall,back game' "$W/menus" &&
  [ ! -e "$W/checks" ] &&
  ok "Play and Continue stay on Home and are absent from Options with a saved state" ||
  no "launch actions in Options: $(cat "$W/menus")"
echo untouched >"$O/logs/import-last.txt"
LD_PRELOAD="$T/card.so" STUB_ACTIONS='continue back back' start "$T/linux/Okarina.sh" &&
  grep -Fxq "picture $us/states/slot7/picture.ppm" "$W/said" &&
  grep -qx 'play,continue,options,back continue' "$W/menus" &&
  [ "$(cat "$W/checks")" = preview ] && [ "$(cat "$O/logs/import-last.txt")" = untouched ] &&
  ok "Back from the preview skips ROM and compatibility checks" || no "cancel Continue: $(cat "$W/said")"
: >"$W/checks"
LD_PRELOAD="$T/card.so" STUB_ACTIONS='continue continue' start "$T/linux/Okarina.sh" &&
  grep -q 'Slot 7.*2025-01-' "$W/said" &&
  [ "$(grep -E '^(state |picture |startup game )' "$W/said" | cut -d' ' -f1 | paste -sd ' ' -)" = 'state picture startup state' ] &&
  [ "$(paste -sd ' ' "$W/checks")" = 'preview latest' ] &&
  [ "$(tail -n 2 "$O/args" | paste -sd ' ' -)" = "--state slot7" ] &&
  ok "Continue confirms the slot before one exFAT check and one compatibility check" || no "Continue: $(tail -n 16 "$W/said")"
: >"$W/checks"
touch "$W/older"
LD_PRELOAD="$T/card.so" STUB_ACTIONS='continue continue continue' start "$T/linux/Okarina.sh" &&
  grep -Fxq "picture $us/states/slot2/picture.ppm" "$W/said" &&
  [ "$(grep -c '^startup game ' "$W/said")" = 1 ] &&
  [ "$(paste -sd ' ' "$W/checks")" = 'preview latest preview slot2|1735732700|older' ] &&
  [ "$(tail -n 2 "$O/args" | paste -sd ' ' -)" = "--state slot2" ] &&
  ok "an older compatible slot needs its own confirmation without another ROM check" || no "older state: $(cat "$W/said")"
rm "$W/older"
touch "$W/changed"
STUB_ACTIONS='continue continue play' start "$T/linux/Okarina.sh" &&
  grep -q 'Cannot resume' "$W/said" && ! grep -qx -- --state "$O/args" &&
  ok "a changed slot offers a normal start" || no "Continue rejection"
rm -r "$us/states/slot7"
rm -f "$W/resume.cci" "$O/launcher-game" "$W/changed"
# Starts in different seconds rotate out the original log. Check that the
# uninstall preserves the saves, caches and logs present after both launches.
keep >"$T/before-linux-uninstall"
sh "$O/install.sh" "$WC" >/dev/null
STUB_ACTIONS='options uninstall uninstall back' start "$T/linux/Okarina.sh"
[ ! -e "$O/vulkan" ] && [ ! -e "$WC.okarina-state" ] && ! grep -q pick "$WC" && keep | cmp -s - "$T/before-linux-uninstall" &&
  ok "uninstall removes Vulkan and keeps saves" || no "Linux uninstall"
# Exercise the exact embedded helper with local API responses and a synthetic shelf.
# This works in source snapshots without git tags as well.
mkdir -p "$T/online"
mv "$W"/*.cci "$W"/*.3DS "$T/online/"
cat >"$T/online/git" <<'GIT'
#!/bin/sh
echo v0.0.9
GIT
chmod +x "$T/online/git"
PATH="$T/online:$PATH" sh tools/linux/package.sh --bin "$P" --guest "$P/guest" "$T/local" >/dev/null || no "update fixture"
sed -i 's/v0.0.9/v0.0.10/' "$T/online/git"
PATH="$T/online:$PATH" sh tools/linux/package.sh --bin "$P" --guest "$P/guest" "$T/newer" >/dev/null || no "update fixture"
cp "$T/newer/Okarina.sh" "$W/asset"
cat >"$W/bin/curl" <<'CURL'
#!/bin/sh
for url; do :; done
case "$url" in
  https://api.github.com/repos/asyncnorthstar/Okarina-RGDS/releases*)
    echo check >>"$W/requests"
    printf '[{"draft":true,"prerelease":false,"tag_name":"v9.0.0"},{"draft":false,"prerelease":true,"tag_name":"v0.0.11"}'
    if [ -f "$W/no-stable" ]; then echo ']'; exit 0; fi
    printf ',{"draft":false,"prerelease":false,"tag_name":"v0.0.10","body":"## Notes - Release note","assets":[{"name":"Okarina.sh","state":"uploaded","size":%s,"digest":"sha256:%s"}]}]' \
      "$(wc -c <"$W/asset")" "$(sha256sum <"$W/asset" | cut -d' ' -f1)" ;;
  https://github.com/asyncnorthstar/Okarina-RGDS/releases/download/v0.0.10/Okarina.sh)
    cat "$W/download" ;;
  *) exit 1 ;;
esac
CURL
start "$T/local/Okarina.sh" --install-only || no "install update fixture"
touch "$W/no-stable"
STUB_ACTIONS='updates back back' start "$T/local/Okarina.sh" &&
  grep -q 'Up to date' "$W/said" && ! grep -q '^update,later,skip ' "$W/menus" &&
  ok "drafts and pre-releases alone give no offer" || no "no stable update: $(cat "$W/said")"
rm "$W/no-stable"
start "$T/newer/Okarina.sh" && grep -Fq 'OKARINA v0.0.9   /   BananaOS' "$W/said" &&
  ok "a replacement script shows the installed version before confirmation" || no "version before replacement"
STUB_ACTIONS='updates back back' start "$T/local/Okarina.sh" &&
  grep -qx 'language,options,updates,back updates' "$W/menus" && [ ! -e "$O/launcher-skip" ] &&
  ok "B dismisses a manual offer and returns to the picker" || no "manual offer: $(cat "$W/menus")"
# Simulate an installed game. The automatic offer distinguishes B from choosing Later with A.
cp "$IMP" "$O/okarina-import"
cp "$ROM" "$W/update.cci"
echo update.cci >"$O/launcher-game"
printf 'touch "$W/played"\n' >"$O/run.sh"
rm -f "$W/played"
: >"$W/requests"
[ ! -e "$O/launcher-autostart" ] && STUB_ACTIONS='options updates back back back' start "$T/local/Okarina.sh" &&
  grep -qx 'Automatic start  Off' "$W/menus" && grep -q '^update,later,skip ' "$W/menus" &&
  [ "$(wc -l <"$W/requests")" = 1 ] && [ ! -e "$W/played" ] &&
  ok "by default only the manual update check runs" || no "default update: $(cat "$W/menus")"
echo 1 >"$O/launcher-autostart"
STUB_ACTIONS='none back back' start "$T/local/Okarina.sh" &&
  grep -q '^update,later,skip ' "$W/menus" && grep -q ' wait play,options,back$' "$W/home" &&
  [ ! -e "$W/played" ] && [ ! -e "$O/launcher-skip" ] &&
  ok "B closes an automatic offer and leaves the start screen paused" || no "automatic offer: $(cat "$W/menus")"
STUB_ACTIONS='none later' start "$T/local/Okarina.sh" &&
  grep -q '^update,later,skip ' "$W/menus" && [ -f "$W/played" ] &&
  ok "Later continues with automatic play" || no "later: $(cat "$W/menus")"
rm -f "$W/update.cci" "$O/launcher-game"
cp tools/linux/banana/run.sh "$O/run.sh"
STUB_ACTIONS='updates skip back' start "$T/local/Okarina.sh" && grep -q 'Release note' "$W/said" &&
  grep -qx 'v0.0.10' "$O/launcher-skip" && ok "skip the newest stable release" || no "skip: $(cat "$W/said")"
cp "$W/asset" "$W/download"
printf Z | dd of="$W/download" conv=notrunc 2>/dev/null
STUB_ACTIONS='updates update back back' start "$T/local/Okarina.sh" && grep -q 'Download failed' "$W/said" &&
  cmp -s "$W/Okarina.sh" "$T/local/Okarina.sh" && [ ! -e "$W/Okarina.sh.bak" ] &&
  ok "wrong digest leaves shelf intact" || no "digest: $(cat "$W/said")"
head -c -100 "$T/newer/Okarina.sh" >"$W/asset"
cp "$W/asset" "$W/download"
STUB_ACTIONS='updates update back' start "$T/local/Okarina.sh"; rc=$?
[ "$rc" = 1 ] && grep -q 'Update failed' "$W/said" &&
  cmp -s "$W/Okarina.sh" "$T/local/Okarina.sh" && grep -q '^v0.0.9 ' "$O/VERSION" &&
  ok "installation failure restores the old launcher" || no "restore: $(cat "$W/out" "$W/said")"
cp "$T/newer/Okarina.sh" "$W/asset"
cp "$W/asset" "$W/download"
STUB_ACTIONS='updates update back' start "$T/local/Okarina.sh" && cmp -s "$W/Okarina.sh" "$W/asset" &&
  cmp -s "$W/Okarina.sh.bak" "$T/local/Okarina.sh" && grep -q '^v0.0.10 ' "$O/VERSION" &&
  grep -Fq 'OKARINA v0.0.10   /   BananaOS' "$W/said" &&
  keep | cmp -s - "$T/before-linux-uninstall" &&
  ok "manual update overrides skip, backs up and restarts" || no "update: $(cat "$W/out" "$W/said")"
verdict=1
exit $fail
