# A failed CHECK exits normally via t_exit(). A later STOP or signal is a
# separate failure even when the assertion text has already been printed.
assertion_failed() {  # <test name> <status> <log>
  [ "$2" = 0 ] && grep -aq "^debug: FAIL $1[.]c:" "$3" &&
    grep -axq 'guest: EXIT ExitProcess' "$3" &&
    ! grep -aqE '^(debug: PASS|guest: (FAIL|STOP))' "$3"
}
