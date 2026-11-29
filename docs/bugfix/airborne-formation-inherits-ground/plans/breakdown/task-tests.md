# Task: tests

**Role:** Builder (test source) + later Auto test runner  
**Depends:** md-core  
**Owned files:**
- `GeneralsMD/Code/Tests/test_gameengine.cpp`
- Helpers in GeneralsMD `AIGroup.cpp` / `AI.h` only if needed for object-free proof

## MUST MATCH

- "add a small test that airborne MOVE escort catch-up path matches ground table (behind → FAST_AS_POSSIBLE)."
- "Scoped `test_gameengine` filters for escort desired speed / jet orbit / hold-station regression"

## MUST NOT

- Full-project suites; invent second assemble policy; remove existing orbit/hold tests; commit/push.

## Ordered steps

1. Add/adjust unit test proving `AI_formationEscortDesiredSpeed` catch-up (behind slack → FAST_AS_POSSIBLE) remains the shared table used for airborne MOVE escort (non-orbit).
2. Keep existing `formation_jet_orbit_hold_*` / `formation_escort_hold_station_*` / `formation_escort_*` coverage intact.
3. If a new group-cap gate helper was extracted, test it returns false / no-op for formation escort living-pace path.

## Proof

Named filters for Auto runner; handoff with filter list.
