# Airborne formation inherits ground core

**Status:** remediae implemented (scoped unit proof green; in-game verify pending) — remediae implemented (Generals + GeneralsMD mirror landed; scoped verify pending)  
**Ship path:** hotfix  
**Locked plan:** `c:\Users\ZeroTwo\.cursor\plans\airborne_inherits_ground_0d8cb337.plan.md`

## Objective

Treat ground formation behavior as the shared base. Airborne keeps bank-escort / layouts / jet-heli holds / Z as overlays. Remediae escort pace forks so airborne MOVE does not contradict ground catch-up rules.

## Locked choice

User option **2**: Ground core + bank-escort kept as extension (do **not** remove bank escort).

## Inheritance model

| Layer | Applies to | Behavior |
| --- | --- | --- |
| **Ground core** | Formed ground and airborne | FormationID/offsets, travel facing (where wired), living pace + primary wait, soft MOVE escort retarget, slow-not-reverse, slot slack, partial plain MOVE = all living parallel dests, attack/guard escort |
| **Airborne overlays** | Airborne only | Finger-Four…Fluid Four create/cycle, same-type full-MOVE **bank escort**, jet orbit / heli hover keep-escort, airborne Z, facing sync while banking |

Bank escort is **not** a second formation system: the leader still issues the formation move; homogeneous jet/heli mates bind `FORMATION_ESCORT_MOVE` on the shared `updateFormationEscort` path.

## Kept overlays (explicit non-goals)

- **Bank escort** — `AI_tryPickAirborneBankEscortLeader` + mate `startFormationEscort` in `friend_moveFormationToPos` (Generals + GeneralsMD).
- **Jet orbit hold** — pace via `AI_formationJetOrbitHoldDesiredSpeed` only on that branch; hold-station skip / idle hard-retarget per [jet-formation-joint-orbit-hold](../jet-formation-joint-orbit-hold/README.md).
- **Heli hover hold** — `AI_formationHeliLeaderKeepsMoveEscort` guard-on-slot path unchanged.
- **Layout create/cycle** — airborne layout tables + `groupCycleAirborneFormation`; no change to product layout behavior.
- **Assemble policy** — living formation pace from `AI_refreshFormationMovePace` is the assemble/catch-up policy; `AI_formationAssembleSpeedFactor` stays unwired (do **not** revive a parallel assemble throttle).

## Remediae: escort pace / group-cap conflict

In `updateFormationEscort` (`FORMATION_ESCORT_MOVE`, non–jet-orbit branch):

1. **Removed** airborne-only `MIN(speed, group->getSpeed())` when `!isDoingGroundMovement()` — it undercut shared `AI_formationEscortDesiredSpeed` catch-up (behind → full speed) and could stall jets below locomotor minSpeed.
2. **Added** minSpeed floor on mate loco when `getMinSpeed() > 0` after the shared escort pace table (same order as ground: jet-orbit override → else escort desired speed + floor).
3. **Code comments** at bank-escort entry points in `AIGroup.cpp` document overlay vs shared MOVE escort core.

**Mirror:** Generals `AIUpdate.cpp` / `AIGroup.cpp` aligned with GeneralsMD md-core remediae.

## Related workstreams

- [Formation partial move escort](../formation-partial-move-escort/README.md) — live anchor, catch-up table, soft escort, living primary pace (ground core source).
- [Jet formation joint orbit hold](../jet-formation-joint-orbit-hold/README.md) — orbit-hold pace branch and hold-station skip (jet overlay).
- [Airborne formation assemble pace](../../enhancement/airborne-formation-assemble-pace/README.md) — bank escort + catch-up/cruise product goals; living pace is policy (no second assemble throttle).

## Tasks

| ID | File | Depends |
| --- | --- | --- |
| md-core | [plans/breakdown/task-md-core.md](plans/breakdown/task-md-core.md) | none |
| tests | [plans/breakdown/task-tests.md](plans/breakdown/task-tests.md) | md-core |
| mirror-docs | [plans/breakdown/task-mirror-docs.md](plans/breakdown/task-mirror-docs.md) | md-core |

## Out of scope

Removing bank escort or layout catalog; mixed jet+heli; ground depart-facing rework; full-project suites; commit/push.

## Generals ↔ GeneralsMD parity notes

- **Matched:** `updateFormationEscort` pace remediae; bank-escort comments; bank escort helpers present in both trees.
- **Known gap (unchanged this stream):** Generals `friend_moveFormationToPos` has **no** stored formation travel-facing / `getPreserveFormationFacingForMove` block present in GeneralsMD (see formation-travel-facing docs). Depart-facing work stays ground-only per locked plan.