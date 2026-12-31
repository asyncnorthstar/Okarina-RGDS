# The loader must reject the image before transferring control to it.
wrong_image() {  # <status> <log>
  [ "$1" = 2 ] &&
    [ "$(grep -a '^guest: FAIL' "$2")" = 'guest: FAIL state-load: saved from another image' ] &&
    ! grep -aqE '^(debug: |guest: (enter|STATE loaded|STOP))' "$2"
}

# gen.py dumps ten groups of registers through GetSystemTick per block.
# gen_flow.py adds a group for the memory checksum.
complete_trace() {  # <number of tick calls> <filtered service log>
  LC_ALL=C awk -v ticks="$1" '
    NR <= ticks && /^svc 0x28 GetSystemTick / && NF == 10 {next}
    NR == ticks + 1 && /^svc 0x03 ExitProcess / && NF == 10 {next}
    NR == ticks + 2 && $0 == "guest: EXIT ExitProcess" {next}
    {bad = 1}
    END {exit (bad || NR != ticks + 2)}
  ' "$2"
}
