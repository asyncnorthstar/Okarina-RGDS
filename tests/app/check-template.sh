#!/bin/sh
# Host test of the APK template and the hand-built player's APK (docs/builder.md):
#  1. app/build.sh --template makes an APK with the release package, not debuggable, with
#     assets/template.json naming that package, without the synthetic program, unsigned, aligned;
#  1b. oot3d-builder shell signs it as the release shell (a key made for the check), which
#     apksigner verifies and zipalign -c passes;
#  2. tests/app/hand-build-apk.sh makes from it, with synthetic game data (never ROM bytes), an APK
#     that apksigner verifies, with romfs.bin STORED at a 4-byte aligned data offset, code.elf and
#     settings.properties inside, the template's entries kept (the screens' stone included) and the
#     developer package unchanged.
# Rebuild the template when it is missing or older than the app's sources.
# Usage: sh tests/app/check-template.sh <scratch dir>
# Prints "TEMPLATE CHECK: PASS", "TEMPLATE CHECK: SKIP <why>" (no SDK/NDK here) or "TEMPLATE CHECK: FAIL ...".
set -eu
cd "$(dirname "$0")/../.."
OUT=${1:?usage: check-template.sh <scratch dir>}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
fail() { echo "TEMPLATE CHECK: FAIL $*"; exit 1; }
# These host checks must run even on machines without the Android toolchain.
src=app/src/dev/okarina/app
javac --release 11 -Xlint:-options -d "$OUT" \
  "$src/GameStore.java" "$src/Installation.java" "$src/Release.java" \
  tests/app/GameStoreTest.java tests/app/InstallationTest.java tests/app/ReleaseTest.java
java -cp "$OUT" dev.okarina.app.GameStoreTest "$OUT"
java -cp "$OUT" dev.okarina.app.InstallationTest "$OUT"
java -cp "$OUT" dev.okarina.app.ReleaseTest
if ! sh tests/app/check-launcher.sh >"$OUT/host-launcher.txt" 2>&1 ||
   [ "$(tail -n 1 "$OUT/host-launcher.txt")" != "PASS launcher gestures" ]; then
  cat "$OUT/host-launcher.txt"
  fail "host launcher"
fi
cat "$OUT/host-launcher.txt"
SDK=${ANDROID_SDK:-$HOME/Tools/android-sdk}
BT=$SDK/build-tools/35.0.0
if [ ! -x "$SDK/ndk/27.2.12479018/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android34-clang++" ] ||
   [ ! -x "$BT/aapt2" ] || [ ! -f "$SDK/platforms/android-34/android.jar" ]; then
  echo "TEMPLATE CHECK: SKIP no NDK/SDK under $SDK"
  exit 0
fi

# Serialize updates to the cached template and the APK build's shaderc tree.
mkdir -p build
exec 9>build/.apk.lock
flock 9
TPL_DIR=${BUILD:-build}/app-template
TPL=$TPL_DIR/oot3d-template.apk
# A directory timestamp also catches removal of a source file.
newer=
if [ -f "$TPL" ]; then
  newer=$(find LICENSE licenses tools/package-licenses.sh site/fonts tools/launcher-fonts.* \
      tools/linux/vulkan app runtime/pica runtime/guest runtime/guest64 runtime/hle runtime/shared romtool/src \
      tools/build-guest.sh tools/build-guest64.sh tools/compile.sh tools/ndk-link.sh builder/oot3d_builder/icon.py \
      -name __pycache__ -prune -o -newer "$TPL" -print -quit) || fail "cannot check template inputs"
fi
if [ ! -f "$TPL" ] || [ -n "$newer" ]; then
  sh app/build.sh --template "$TPL_DIR" >"$OUT/template-build.txt" 2>&1 ||
    { sed 's/^/      /' "$OUT/template-build.txt" | tail -n 12; fail "app/build.sh --template failed"; }
  grep -qx "APP TEMPLATE: PASS $(cd "$TPL_DIR" && pwd)/oot3d-template.apk" "$OUT/template-build.txt" ||
    fail "app/build.sh --template did not print its verdict"
fi

# The standalone variant has its own identity and imports on the device.
APK=$OUT/launcher/Okarina.apk
if [ ! -f "$APK" ] || [ "$TPL" -nt "$APK" ]; then
  sh app/build.sh --launcher "$OUT/launcher" >"$OUT/launcher-build.txt" 2>&1 ||
    { tail -n 12 "$OUT/launcher-build.txt"; fail "standalone APK build"; }
fi
"$BT/apksigner" verify "$APK" || fail "launcher signature"
"$BT/zipalign" -c -p 4 "$APK" || fail "launcher alignment"
java -cp "$OUT" dev.okarina.app.InstallationTest "$APK" "$OUT/launcher/apk/lib/arm64-v8a" ||
  fail "launcher installation check"
"$BT/aapt2" dump badging "$APK" >"$OUT/launcher.txt"
grep -q "^package: name='dev.okarina.launcher'" "$OUT/launcher.txt" || fail "launcher package"
grep -q "^launchable-activity: name='dev.okarina.app.Main'" "$OUT/launcher.txt" || fail "launcher activity"
grep -Fq "icon='res/mipmap-anydpi-v26/ic_launcher.xml'" "$OUT/launcher.txt" ||
  fail "standalone launcher does not use its adaptive icon"
"$BT/aapt2" dump xmltree --file res/mipmap-anydpi-v26/ic_launcher.xml "$APK" >"$OUT/icon.txt"
grep -q 'E: adaptive-icon' "$OUT/icon.txt" && grep -q 'E: foreground' "$OUT/icon.txt" &&
  grep -q 'E: background' "$OUT/icon.txt" || fail "incomplete adaptive icon"
"$BT/aapt2" dump xmltree --file res/drawable/launcher_shield.xml "$APK" | grep -q 'E: vector' ||
  fail "missing shield vector"
if unzip -Z1 "$APK" | grep -Eq '^assets/(game/|template\.)|libf_boundary_draw'; then
  fail "launcher must import the game itself"
fi
unzip -p "$APK" lib/arm64-v8a/liboot3d.so >"$OUT/launcher.so"
"$BT/aapt2" dump xmltree --file AndroidManifest.xml "$APK" >"$OUT/launcher-manifest.txt"
if grep -q SettingsScreen "$OUT/launcher-manifest.txt"; then fail "launcher exposes settings"; fi
for symbol in Launcher_displaySettings Launcher_identify Launcher_paint Launcher_flashDuration \
              Main_importGame Main_identifyDocument Main_documentVersion Main_importDocument; do
  grep -aq "Java_dev_okarina_app_$symbol" "$OUT/launcher.so" || fail "missing $symbol"
done

# --- 1. the template ------------------------------------------------------------------------
"$BT/aapt2" dump badging "$TPL" >"$OUT/badging.txt"
head -n 1 "$OUT/badging.txt" | grep -q "^package: name='dev.okarina.game' versionCode='1'" ||
  fail "the template's package is not dev.okarina.game"
if grep -q "debuggable" "$OUT/badging.txt"; then fail "the template is debuggable"; fi
"$BT/aapt2" dump xmltree --file AndroidManifest.xml "$TPL" >"$OUT/manifest.txt"
for value in android.permission.INTERNET android.permission.REQUEST_INSTALL_PACKAGES dev.okarina.app.UpdateProvider; do
  grep -Fq "$value" "$OUT/launcher-manifest.txt" || fail "launcher missing $value"
  if grep -Fq "$value" "$OUT/manifest.txt"; then fail "template contains $value"; fi
done
grep -q "dev.okarina.app.Main" "$OUT/manifest.txt" || fail "the template's activity is not the app's Main class"
# The player starts the game from the launcher: the activity is MAIN/LAUNCHER, the application has
# the icon template.json names (the builder swaps in the dump's own; docs/builder.md).
grep -q "launchable-activity: name='dev.okarina.app.Main'" "$OUT/badging.txt" ||
  fail "the template has no launcher activity"
grep -q "application: label='Okarina RGDS' icon='res/mipmap-mdpi-v4/ic_launcher.png'" "$OUT/badging.txt" ||
  fail "the template's application has no launcher icon"
unzip -lv "$TPL" | grep -q " Stored .* res/mipmap-mdpi-v4/ic_launcher.png$" || fail "the template's icon is not STORED"
# Only Main has a launcher entry. The builder opens SettingsScreen by class
# name, so it stays in the manifest and exported.
grep -q "dev.okarina.app.SettingsScreen" "$OUT/manifest.txt" || fail "the template has no settings screen"
[ "$(grep -c 'android.intent.category.LAUNCHER' "$OUT/manifest.txt")" -eq 1 ] ||
  fail "the template does not have exactly one launcher entry (the game)"
[ "$(grep -c "^launchable-activity:" "$OUT/badging.txt")" -eq 1 ] ||
  fail "the template's badging does not show exactly one launchable activity"
awk '/E: activity/{a=""} /dev.okarina.app.SettingsScreen/{a="s"} a=="s" && /android:exported/{print; exit}' "$OUT/manifest.txt" | grep -q ":exported(0x01010010)=true" ||
  fail "the template's SettingsScreen is not exported"
"$BT/aapt2" dump strings "$TPL" >"$OUT/strings.txt"
grep -q "Okarina RGDS Settings" "$OUT/strings.txt" && grep -q "Okarina RGDS Einstellungen" "$OUT/strings.txt" ||
  fail "the settings entry's label is not in English and German"
if grep -q "debuggable" "$OUT/manifest.txt"; then fail "the manifest names debuggable"; fi
unzip -l "$TPL" >"$OUT/template.list"
if grep -q "libf_boundary_draw" "$OUT/template.list"; then fail "the template carries libf_boundary_draw.so"; fi
grep -q "lib/arm64-v8a/libguest.so" "$OUT/template.list" || fail "the template has no libguest.so"
unzip -p "$TPL" lib/arm64-v8a/libguest.so | file - | grep -q "ELF 32-bit LSB executable, ARM" || fail "libguest.so is not the 32-bit guest"
unzip -p "$TPL" lib/arm64-v8a/libguest64.so 2>/dev/null | file - | grep -q "ELF 64-bit LSB executable, ARM aarch64" || fail "the template has no 64-bit libguest64.so"
grep -q "lib/arm64-v8a/liboot3d.so" "$OUT/template.list" || fail "the template has no liboot3d.so"
grep -q "classes.dex" "$OUT/template.list" || fail "the template has no classes.dex"
if grep -q "META-INF" "$OUT/template.list"; then fail "the template is signed (META-INF)"; fi
unzip -p "$TPL" assets/template.json >"$OUT/template.json" 2>/dev/null || fail "the template has no assets/template.json"
[ "$(cat "$OUT/template.json")" = '{"template": 3, "package": "dev.okarina.game", "versionCode": 1, "icon": "res/mipmap-mdpi-v4/ic_launcher.png"}' ] ||
  fail "assets/template.json is not the expected line: $(cat "$OUT/template.json")"
"$BT/zipalign" -c -p 4 "$TPL" || fail "the template is not zipaligned"
# The app's own screens' background (docs/builder.md "The look on the device"): the committed
# light stone, byte for byte.
unzip -p "$TPL" assets/ui/stone-light.jpg >"$OUT/stone-light.jpg" 2>/dev/null || fail "the template has no assets/ui/stone-light.jpg"
cmp -s "$OUT/stone-light.jpg" app/ui/stone-light.jpg || fail "the template's stone-light.jpg is not app/ui/stone-light.jpg"
# The developer manifest stays what it was: its package, debuggable, the relative activity name.
grep -q 'package="dev.okarina.app"' app/AndroidManifest.xml && grep -q 'android:debuggable="true"' app/AndroidManifest.xml &&
  grep -q 'android:name=".Main"' app/AndroidManifest.xml || fail "app/AndroidManifest.xml (the developer build) was changed"

# Sign the release shell with a disposable key. Verify the signature,
# alignment and package name.
SK=$OUT/shell-keys
rm -rf "$SK"; mkdir -p "$SK"
PYTHONPATH=builder python3 -c "import sys; from pathlib import Path; from oot3d_builder import keys; keys.load_or_create(Path(sys.argv[1]))" "$SK" ||
  fail "no key for the shell check (python3 cryptography)"
python3 builder/oot3d-builder shell --template "$TPL" --out "$OUT/shell.apk" --key-dir "$SK" >"$OUT/shell.txt" 2>&1 ||
  { sed 's/^/      /' "$OUT/shell.txt"; fail "oot3d-builder shell failed on the template"; }
grep -q "^SHELL: PASS $OUT/shell.apk" "$OUT/shell.txt" || fail "oot3d-builder shell did not print its verdict"
"$BT/apksigner" verify --verbose "$OUT/shell.apk" >"$OUT/shell-verify.txt" 2>&1 || fail "apksigner verify fails on the shell"
grep -q "Verified using v2 scheme (APK Signature Scheme v2): true" "$OUT/shell-verify.txt" || fail "the shell has no v2 signature"
"$BT/zipalign" -c -p 4 "$OUT/shell.apk" || fail "the shell is not zipaligned"
"$BT/aapt2" dump badging "$OUT/shell.apk" | head -n 1 | grep -q "^package: name='dev.okarina.game'" ||
  fail "the shell's package is not dev.okarina.game"

# --- 2. the hand-built player's APK ----------------------------------------------------------
G=$OUT/game
rm -rf "$G"; mkdir -p "$G"
# Synthetic bytes (a counter pattern), never ROM data. 64 KiB + 3 and 1 MiB + 1 bytes: sizes that
# are not multiples of 4, so the next entry's alignment is real work for zipalign.
python3 -I -c "
import sys
def blob(n, seed): return bytes((i * 31 + seed) & 255 for i in range(n))
open(sys.argv[1] + '/code.elf', 'wb').write(blob(65539, 7))
open(sys.argv[1] + '/romfs.bin', 'wb').write(blob(1048577, 11))
" "$G"
printf 'native=1\nlever=8\ngyro=0\n' >"$G/settings.properties"
sh tests/app/hand-build-apk.sh "$TPL" "$G/code.elf" "$G/romfs.bin" "$G/settings.properties" "$G/game.apk" >"$G/build.txt" 2>&1 ||
  { sed 's/^/      /' "$G/build.txt" | tail -n 12; fail "hand-build-apk.sh failed"; }
grep -qx "HAND BUILD: PASS $G/game.apk" "$G/build.txt" || fail "hand-build-apk.sh did not print its verdict"
"$BT/apksigner" verify --verbose "$G/game.apk" >"$G/verify.txt" 2>&1 || fail "apksigner verify fails on the hand-built APK"
grep -q "Verified using v2 scheme (APK Signature Scheme v2): true" "$G/verify.txt" || fail "no v2 signature"
# Entry by entry: the template's, the three assets, romfs.bin STORED at an aligned data offset.
python3 -I - "$G/game.apk" "$G/code.elf" "$G/romfs.bin" "$G/settings.properties" <<'PY' || fail "the hand-built APK's entries are wrong"
import struct, sys, zipfile
apk, elf, romfs, props = sys.argv[1:5]
z = zipfile.ZipFile(apk)
names = set(z.namelist())
for n in ("assets/template.json", "classes.dex", "lib/arm64-v8a/liboot3d.so", "lib/arm64-v8a/libguest.so",
          "lib/arm64-v8a/libguest64.so",
          "assets/game/code.elf", "assets/game/romfs.bin", "assets/settings.properties",
          "assets/ui/stone-light.jpg"):
    assert n in names, "missing " + n
assert not any("libf_boundary_draw" in n for n in names)
i = z.getinfo("assets/game/romfs.bin")
assert i.compress_type == zipfile.ZIP_STORED, "romfs.bin is compressed"
assert z.read("assets/game/romfs.bin") == open(romfs, "rb").read(), "romfs.bin differs"
assert z.read("assets/game/code.elf") == open(elf, "rb").read(), "code.elf differs"
assert z.read("assets/settings.properties") == open(props, "rb").read(), "settings differ"
with open(apk, "rb") as f:
    f.seek(i.header_offset)
    sig, = struct.unpack("<I", f.read(4))
    assert sig == 0x04034B50
    f.seek(i.header_offset + 26)
    n, m = struct.unpack("<HH", f.read(4))
    data = i.header_offset + 30 + n + m
assert data % 4 == 0, "romfs.bin's data starts at %d, not 4-byte aligned" % data
print("romfs.bin STORED at data offset %d, %d bytes" % (data, i.file_size))
PY
"$BT/zipalign" -c -p 4 "$G/game.apk" || fail "the hand-built APK is not zipaligned"
python3 -I tests/app/check-licenses.py "$APK" "$TPL" "$OUT/shell.apk" "$G/game.apk" || fail "license bundle"
if grep -q ' assets/game/' "$OUT/template.list"; then fail "the template carries game data"; fi
echo "TEMPLATE CHECK: PASS"
