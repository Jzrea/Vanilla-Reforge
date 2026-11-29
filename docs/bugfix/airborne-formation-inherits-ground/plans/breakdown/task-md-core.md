# Task: md-core

**Role:** Builder  
**Depends:** none  
**Owned files:**
- `GeneralsMD/Code/GameEngine/Source/GameLogic/Object/Update/AIUpdate.cpp` (`updateFormationEscort`)
- `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp` (bank escort comments / optional helper)
- `GeneralsMD/Code/GameEngine/Include/GameLogic/AI.h` (helper decl if extracted)

## MUST MATCH (locked plan)

- "Only jet orbit hold may replace pace via `AI_formationJetOrbitHoldDesiredSpeed`."
- "the airborne-only `group->getSpeed()` clamp (`!isDoingGroundMovement() && !catchingUp`) must not undercut living/leader pace or stall jets below minSpeed when not on the orbit-hold path."
- "Align with ground: no extra group-cap that contradicts shared escort desired speed (floor at mate `getMinSpeed()` when loco has minSpeed > 0)."
- "Keep `AI_tryPickAirborneBankEscortLeader` + mate `startFormationEscort(..., FORMATION_ESCORT_MOVE)` in `friend_moveFormationToPos`."
- "Do **not** remove bank escort or force airborne full MOVE onto ground-only parallel paths."
- "Do not revive a parallel assemble throttle" — leave `AI_formationAssembleSpeedFactor` unwired.

## MUST NOT

- Remove bank escort / layout create-cycle.
- Reintroduce hold-station during jet orbit.
- Change ground depart-facing.
- Commit / push / amend.

## Ordered steps

1. In GeneralsMD `updateFormationEscort` MOVE non-orbit branch: remove or gate the `group->getSpeed()` MIN clamp so shared `AI_formationEscortDesiredSpeed` (+ ahead / slow-not-reverse) is the pace policy.
2. Floor desired speed at mate locomotor `getMinSpeed()` when minSpeed > 0 (avoid stall) after shared pace math, off the jet-orbit path.
3. Keep jet-orbit branch using `AI_formationJetOrbitHoldDesiredSpeed` only.
4. Add brief comments at `friend_moveFormationToPos` / `AI_tryPickAirborneBankEscortLeader` that bank escort is an airborne specialization of the shared MOVE escort core.
5. If extracting a gate helper (e.g. whether group-cap applies), keep it object-free and declare in `AI.h`.

## Proof (builder does not run tests)

Source diff showing clamp removed/gated; bank escort call sites intact; handoff `complete` or `blocked`.
