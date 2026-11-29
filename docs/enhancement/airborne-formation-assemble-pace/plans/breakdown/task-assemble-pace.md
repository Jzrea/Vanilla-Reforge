# Task: assemble-pace

**Status:** done  
**Depends:** none  
**Owned files:**
- `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp`
- `GeneralsMD/Code/GameEngine/Include/GameLogic/AI.h`
- `GeneralsMD/Code/Tests/test_gameengine.cpp`

## Objective

Add object-free `AI_formationAssembleSpeedFactor` and wire it into `AI_refreshFormationMovePace` so airborne formation members damp when ahead of their live implied-center slot.

## MUST MATCH (locked plan)

- `AI_formationAssembleSpeedFactor(matePos, slotPos, formationFacing)`: ahead-of-slot damp like escort, **no** heading term; min `0.35`; null → `1.0`.
- Wire into `AI_refreshFormationMovePace`: `target = pace * factor` from implied-center live slot; keep overwrite rule (`desired > target` or `FAST_AS_POSSIBLE`).

## MUST NOT

- Do not add heading/turn damping in the assemble factor.
- Do not change jet/heli locomotor templates or mid-flight heli banking.
- Do not implement bank escort / hold / arrive-facing in this task.
- Do not mirror Generals in this task.

## Steps

1. Declare helper in `AI.h` next to other formation helpers.
2. Implement assemble factor in `AIGroup.cpp` (ahead-only along formationFacing).
3. In `AI_refreshFormationMovePace`, after `pace = group->getSpeed()`, if implied center succeeds build world slot and multiply by assemble factor; else `target = pace`.
4. Add `test_gameengine` cases: ahead / on-slot / behind / null.
5. Handoff with LOCK/PROOF pairs. Name scoped filter for Auto runner (do not run tests yourself).

## Proof

Unit: `formation_assemble_*` filters in `test_gameengine`.
