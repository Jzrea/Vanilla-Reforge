# Airborne formation slot slack

**Status:** implemented (pending in-game verify)  
**Ship path:** hotfix  
**Locked plan:** `C:\Users\ZeroTwo\.cursor\plans\air_formation_slot_slack_27a48ba6.plan.md`

## Problem

Airborne formation mates flicker near their slots: constant catch-up / repath prevents a steady living-pace cruise once the group is roughly formed.

## Fix

- Add object-free helpers `AI_formationSlotSlack()` (2 pathfind cells) and `AI_formationWithinSlotSlack()` in `AIGroup.cpp` / `AI.h`.
- Apply slack as a deadband in `AI_formationPrimaryWaitFactorOneMate`, `AI_formationAssembleSpeedFactor`, `AI_formationEscortAheadSpeedFactor`, and `AI_formationEscortDesiredSpeed` (catch-up only when more than slack behind).
- In `AIUpdate.cpp` `updateFormationEscort`: airborne MOVE escort skips repath when within slot slack and leader is stationary; `catchingUp` uses `-escortSlack` instead of `0`.
- Mirror helper and wiring in Generals.

No living-pace, layout, or locomotor rate changes.

## Remediae (formation mate stranded)

Within-slack “hold station — no retarget” applies only while the leader is **not** still moving (`isMoving`, `isWaitingForPath`, or pathfinder goal). When the leader is still going, MOVE escorts always run the soft/hard retarget path so live slot goals track the marching anchor (fixes helis stopping short while the leader flies away).

## Acceptance (manual)

1. Create Formation on jets and/or helis; issue formation MOVE.
2. Mates catch up when clearly behind, then cruise at living pace without thrash.
3. Slight slot offset adjusts without constant repath flicker.

## Unit proof

Scoped `test_gameengine` filters (GeneralsMD): `formation_slot_slack_*`, `formation_within_slot_slack_*`, `formation_escort_slightly_behind_*`, `formation_escort_ahead_within_*`, `formation_assemble_ahead_within_*`, `formation_primary_wait_slight_*`.