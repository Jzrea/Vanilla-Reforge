# Task: md-core

**Status:** done  
**Depends:** none  
**Owned files:**
- `GeneralsMD/Code/GameEngine/Source/GameLogic/Object/Update/AIUpdate.cpp`
- Optional: `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp`, `GeneralsMD/Code/GameEngine/Include/GameLogic/AI.h` if helpers extracted

## Objective

GeneralsMD: jet orbit hold keeps live-slot escort (no holdStation) and minSpeed cruise pace (no heavy throttle).

## MUST MATCH

- Do not apply `holdStationNoRetarget` when `leaderHoldMoveEscort && AI_formationJetLeaderKeepsMoveEscort(leader)`.
- Always soft/hard retarget to live slots on that path.
- Floor `setDesiredSpeed` at mate `getMinSpeed()`.
- Skip ahead/turn `AI_formationEscortAheadSpeedFactor` damp and airborne `MIN(speed, group->getSpeed())` on jet orbit hold.
- Pace: leader `getCurLocomotorSpeed()` when desired uncapped; catch-up `FAST_AS_POSSIBLE` only when more than slack behind.

## MUST NOT

- Change CirclingRadius / MinSpeed INI, flyJet, maintainCurrentPositionWings.
- Change heli hover hold branch or airfield jet ops.
- Lower global 0.35 floors for non-hold moves.
- Edit Generals tree (mirror task owns that).
- Commit / push.

## Steps

1. In `updateFormationEscort` MOVE branch: compute `jetOrbitHold`; gate `holdStationNoRetarget` with `&& !jetOrbitHold`.
2. In pace block after retarget: when `jetOrbitHold`, use minSpeed-floor cruise path (skip ahead damp + group cap); else keep existing pace.
3. Extract tiny object-free helpers only if useful for unit tests.
4. Handoff with LOCK/PROOF quotes — do not mark docs done.

## Proof

Source review of hold-station gate + pace; helpers unit-tested in docs-tests task.
