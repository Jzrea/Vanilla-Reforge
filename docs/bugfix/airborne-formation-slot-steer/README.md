# Airborne formation slot steer

**Status:** remediae implemented (scoped unit proof; in-game verify pending)  
**Ship path:** hotfix  
**Locked plan:** `c:\Users\ZeroTwo\.cursor\plans\air_slot_soft_sync_f74fc05f.plan.md`

## Problem

Airborne formation mates were not adjusting into assigned live slots after Create Formation / layout nudge, bank MOVE escort, or jet orbit hold. Soft escort retarget looked like it updated goals but units kept the first destination; jets also ignore goals inside their turn circle.

## Cause

1. Soft `FORMATION_ESCORT_MOVE` retarget called `setGoalPositionClipped` + pathfinder `updateGoal`, but `AIMoveToState` caches `m_goalPosition` and only refreshed it for missiles / goal-objects — not for formation escorts already moving.
2. Even after soft sync, move state drove the locomotor along **path waypoints** (`setLocomotorGoalPositionOnPath`), so live slot goals did not steer the nose.
3. `Locomotor::moveTowardsPositionJet` zeros heading error when the goal is inside the instantaneous turn circle. Formation slots (~4 pathfind cells) usually sit inside that circle → wings level, no bank toward the slot.
4. Ground `slowNotReverse` lateral soft goals for airborne mates put the goal beside the craft (inside the turn circle) and blocked hard retarget.

## Fix

- **Soft escort sync (Generals + GeneralsMD):** In `AIMoveToState::update`, when `isFormationEscorting()` and there is no goal object, refresh `m_goalPosition` from `getMachineGoalPosition()` each frame.
- **Air escort loco goal (Generals + GeneralsMD):** While formation-escorting and not ground movement, drive `setLocomotorGoalPositionExplicit(m_goalPosition)` instead of path-follow; escort soft path also sets the explicit loco goal.
- **Jet bank while escorting (GeneralsMD):** In `moveTowardsPositionJet`, do **not** zero heading error inside the turn circle when `isFormationEscorting()` — keep banking onto the slot.
- **Jet slot steer helper:** Object-free `AI_formationJetSlotSteerGoal` — slot outside turn circle → identity; inside → ahead ≥ radius with lateral bias. Wired in `updateFormationEscort` MOVE for jets; GeneralsMD also applies it in `AI_nudgeFormationMembersToSlots`.
- **Airborne off-slot hard retarget:** When outside slot slack and goal drifted (`AI_formationEscortNeedsHardRetarget`), hard-retarget. Skip `slowNotReverse` for airborne MOVE escort.

## Related

- [Airborne formation bank escort restore](../airborne-formation-bank-escort-restore/README.md)
- [Jet formation joint orbit hold](../jet-formation-joint-orbit-hold/README.md)
- [Airborne formation inherits ground](../airborne-formation-inherits-ground/README.md)

## Unit proof

Scoped `test_gameengine` filters: `formation_jet_slot_steer_*`, `formation_escort_needs_hard_retarget_*`.

## Acceptance (manual)

1. Create Formation / layout cycle — jets and helis visibly bank/fly toward assigned slots.
2. Homogeneous airborne MOVE — mates continuously adjust onto live escort slots through banks.
3. Jet idle orbit hold — mates close onto live slots rather than ignoring them.
4. Soft escort while on-slot does not reintroduce stop-go hard retarget spam.
