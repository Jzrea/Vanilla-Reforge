# Task: docs-tests

**Status:** done  
**Depends:** md-core  
**Owned files:**
- `docs/bugfix/jet-formation-joint-orbit-hold/README.md` (remediae note only; leave Status in progress)
- `GeneralsMD/Code/Tests/test_gameengine.cpp`
- Optional helpers in AIGroup.cpp / AI.h (MD)

## Objective

Remediae docs note + scoped unit predicates for hold-station skip and minSpeed floor.

## MUST MATCH

- Document: slot-slack hold-station must not apply during jet orbit hold; jet hold pace floors at minSpeed / no heavy damp.
- Unit tests for object-free helpers if extracted (or pure bool helpers for hold-station allowed / speed floor).

## MUST NOT

- Mark README Status done.
- Change CirclingRadius INI.
- Commit / push.
- Run full-project test suite (Test Runner owns scoped run).

## Steps

1. Write remediae section in README (Status stays in progress).
2. Add scoped tests next to existing `formation_jet_leader_keeps_move_escort_*`.
3. Handoff — do not run tests yourself if named editor; Test Runner Auto will.
