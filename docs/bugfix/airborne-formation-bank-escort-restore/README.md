# Airborne formation bank escort restore + wider slots

**Status:** implemented (scoped unit proof; manual in-game verify pending)  
**Ship path:** hotfix  
**Locked plan:** `c:\Users\ZeroTwo\.cursor\plans\widen_air_formation_slots_b802ca38.plan.md`

## Problem

1. Same-type jet/heli Create Formation packs did not curve-bank as a group on MOVE: each craft flew parallel offset waypoints and turned independently.
2. Airborne layout slot spacing (`AI_airborneFormationSpacing`) was too tight (2 pathfind cells).

## Cause

[Formation waypoint-pace](../../enhancement/formation-waypoint-pace/README.md) removed `FORMATION_ESCORT_MOVE` bank escort from `friend_moveFormationToPos`. `AI_tryPickAirborneBankEscortLeader` remained but was never called.

## Fix

- **Bank escort (Generals + GeneralsMD):** On homogeneous airborne MOVE (≥2 all-jet or all-heli movers), pick a near-center leader; mates `startFormationEscort(leader, FORMATION_ESCORT_MOVE)`. Leader keeps plotted path/dest. Facing sync + live slots already in `updateFormationEscort`.
- **Ground / mixed packs:** Unchanged — parallel offset waypoints + pack-progress pace.
- **Spacing (GeneralsMD only):** `AI_airborneFormationSpacing()` → `PATHFIND_CELL_SIZE_F * 4.0f`. Layout coefficients and slot slack unchanged. Existing packs keep baked offsets until Create Formation / layout cycle.

Attack-move / guard / partial-attack escort rules from waypoint-pace stay as-is.

## Acceptance (manual)

1. Form same-type jets (and helis); MOVE through a curve — pack banks as one shape.
2. Mixed/ground packs still use parallel offset waypoints.
3. Create Formation / layout cycle — ~2× wider inter-slot distance.
4. Jet orbit / heli hover hold overlays unchanged.

## Unit proof

Scoped `test_gameengine` filter: `airborne_formation_spacing_*`.

## Related

- [Formation waypoint-pace](../../enhancement/formation-waypoint-pace/README.md) — MOVE waypoints for ground; homogeneous air MOVE is the bank-escort exception.
- [Airborne formation inherits ground](../airborne-formation-inherits-ground/README.md) — bank escort as airborne overlay on shared escort core.
