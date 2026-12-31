# ROM checks get ELF, GUEST, ROM and OUT from tests/rom/run.sh.
#   lever_pair <mask>          record a title variant in OUT and find its control in CONTROL
#   rt_init            sets ROMFILE and ROMTOOL; or exits 0 with a named skip
#   rt <verb>          romtool's output (`tree` with every path), printed from a per-stage cache
#                      (the stage clears it), so the seconds `verif` takes are paid once per
#                      stage, not once per check
#   rt_field <verb> <pattern>   the text after a `  ok    <pattern>   ` line of that output
ROMFILE=${ROM%:*:*}

# All three real-game state checks require a complete comparison and sound.
# Only capture compares the recorded commands as well as both screens.
state_result() (  # <log> <exit> <route> <N> <M> [capture|boundary]
  last=$(tail -n 1 "$1")
  rc=$2 route=$3 n=$4 m=$5 mode=${6:-}
  want="STATE: SAME $route${mode:+ $mode} saved at $n, loaded to $m: $m GX fingerprints, [0-9]+ lines"
  want="$want, the states at $m equal \([1-9][0-9]* records\), [1-9][0-9]* bytes of sound"
  if [ -n "$mode" ]; then
    count=$((m - n + 1))
    [ "$mode" != capture ] || want="$want, $count frame records equal"
    want="$want, $count pictures from frame $n equal"
  fi
  if [ "$rc" -ne 0 ] || ! printf '%s\n' "$last" | grep -Exq "$want"; then
    echo "$route $n/$m${mode:+ $mode} (exit $rc): $last"
    exit 1
  fi
)

# title_facts: the row of runtime/guest/title.cpp for $REGION (usa when unset; tests/rom/run.sh sets
# it from the ROM's product code): TITLE_OPT (--title's name), TITLE_NAME (the guest's messages),
# POLL_SITE, DIV_FRAME, DIV_PRESENT, PANEL_1..3 (docs/architecture/04-native-execution.md).
title_facts() {
  case ${REGION:-usa} in
    usa) TITLE_OPT=usa TITLE_NAME="USA Rev 1" POLL_SITE=0x00494BE4 DIV_FRAME=0x0041AF74 DIV_PRESENT=0x003FD3C4
         PANEL_1=0x00478F30 PANEL_2=0x00478FD8 PANEL_3=0x0047905C ;;
    eur) TITLE_OPT=eur TITLE_NAME="EUR" POLL_SITE=0x00494C04 DIV_FRAME=0x0041AF98 DIV_PRESENT=0x003FD3C4
         PANEL_1=0x00478F50 PANEL_2=0x00478FF8 PANEL_3=0x0047907C ;;
    jpn) TITLE_OPT=jpn TITLE_NAME="JPN" POLL_SITE=0x00494BBC DIV_FRAME=0x0041AF4C DIV_PRESENT=0x003FD3C4
         PANEL_1=0x00478F08 PANEL_2=0x00478FB0 PANEL_3=0x00479034 ;;
    *) echo "FAIL: unknown REGION ${REGION}"; exit 1 ;;
  esac
}
rt_init() {
  ROMTOOL=$(dirname "$(dirname "$ELF")")/romtool
  if [ ! -f "$ROMFILE" ]; then echo "skip no ROM at $ROMFILE"; exit 0; fi
  if [ ! -x "$ROMTOOL" ]; then echo "skip no romtool at $ROMTOOL"; exit 0; fi
  RTC=$(dirname "$OUT")/romtool-cache
  mkdir -p "$RTC"
}
rt() {
  f="$RTC/$1"
  if [ ! -s "$f" ]; then
    more=""; [ "$1" = tree ] && more="--limit 5000"
    # shellcheck disable=SC2086
    "$ROMTOOL" "$1" "$ROMFILE" $more >"$f.tmp" 2>&1 || { cat "$f.tmp"; echo "romtool $1 failed"; exit 1; }
    mv "$f.tmp" "$f"
  fi
  cat "$f"
}
rt_field() { rt "$1" | sed -n "s/^  ok    $2  *//p" | head -n 1; }

record_title() (  # <output prefix> [--lever <mask>]
  prefix=$1
  shift
  mkdir -p "$prefix-save" || exit 1
  rc=0
  sh tools/run-guest.sh "$ELF" 120 "$GUEST" --romfs "$ROM" --save-dir "$prefix-save" \
    --frames 240 --capture "$prefix-cap" "$@" >"$prefix.log" 2>&1 || rc=$?
  if [ "$rc" -ne 4 ] || ! grep -aqx 'guest: END after 240 frames' "$prefix.log"; then
    echo "$prefix run: exit $rc"; tail -n 2 "$prefix.log"; exit 1
  fi
  # Capture includes frame zero as well as each VBlank.
  if ! "$REPLAY" digest "$prefix-cap" >"$prefix.dig" 2>&1 ||
     [ "$(tail -n 1 "$prefix.dig")" != "pica: END after 241 frames" ]; then
    echo "$prefix replay failed"; tail -n 2 "$prefix.dig"; exit 1
  fi
)

lever_pair() {
  [ -f "$ELF" ] || { echo "skip no code.elf at $ELF"; exit 0; }
  [ -f "$ROMFILE" ] || { echo "skip no ROM at $ROMFILE"; exit 0; }
  REPLAY=$(dirname "$(dirname "$GUEST")")/pica-replay
  [ -x "$REPLAY" ] || { echo "skip no pica-replay at $REPLAY"; exit 0; }
  # The stage runs the two lever checks in series in a fresh directory. Publish only
  # after both recording and replay succeed. Standalone checks start fresh.
  CONTROL=${ROM_LEVER_CONTROL:-$OUT}
  if [ -z "${ROM_LEVER_CONTROL:-}" ]; then
    record_title "$OUT/plain" || exit 1
  elif [ ! -d "$CONTROL" ]; then
    record_title "$OUT/control/plain" || exit 1
    mv "$OUT/control" "$CONTROL" || exit 1
  fi
  record_title "$OUT/lever" --lever "$1" || exit 1
}
