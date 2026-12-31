## What and why

<!-- One paragraph. What changes, and what problem it solves. -->

## Evidence

<!-- Commands you ran and their output. "It works" is not evidence. -->

```
```

<!-- For performance changes, compare the same replay before and after the change.
     Link to the measurements in docs/experiments/ if available. -->

## Checklist

- [ ] Reviewed `README.md` against all changes in this PR. Described the updates or explained why none were necessary.
- [ ] No game data, extracted assets, generated game code or shader dumps added
      (guard passes locally: `sh tools/guard-repo.sh`)
- [ ] Followed the clean-room rules in `docs/architecture/10-method.md`. <!-- List sources. -->
- [ ] For any service touched: `docs/hle-services.md` updated, and the status line at its handler
      (`python3 tools/hle-status.py`)
- [ ] Correctness verified by a test or an on-device run, described above
- [ ] No `-ffast-math`, no exceptions/RTTI in `runtime/`, no raw guest pointers

## Risk

<!-- What could break, what is still unverified, what you deliberately left out. -->
