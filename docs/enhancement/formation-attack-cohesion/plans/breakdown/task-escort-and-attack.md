# Task: escort runtime + attack branch (GeneralsMD)

Status: **done**  
Role: Backend Builder (C++)  
Depends: none  
Parallel: no (blocks mirror-generals)

## Objective

Implement continuous formation escort (live offset goals + turn/ahead speed damping) and wire `groupAttackObjectPrivate` for full vs partial Create Formation attacks per the locked plan.

## Locked plan path

`C:\Users\ZeroTwo\.cursor\plans\formation_attack_cohesion_97982478.plan.md`

## MUST MATCH (verbatim from lock)

- "Only selected unit(s) attack (normal approach). Unselected mates do not attack; if primary is out of range they escort — continuously keep formation offsets relative to the primary as it moves and turns"
- "offsets are held for the whole trip. On a turn, members that would break the line (typically a flank that races the short chord) slow down so the formation pivots together — not a one-shot walk to the final contact point"
- "goal = leaderMoveGoalOrPos + rotate(mateOffset - leaderOffset, formationFacingOrLeaderHeading)"
- "Partial: existing attack loop for selected only. If primary out of range, start escort on each non-selected mate"
- "Full: every member attacks; each non-leader also runs the same escort/offset close"
- "Partial: leader keeps normal AIAttackApproachTargetState / requestAttackPath"
- "Do not rely on end-only setFormationAttackStation as the sole mechanism"

## MUST NOT (verbatim)

- "Attack does not expand who receives the attack order"
- "not a one-shot walk to the final contact point that lets everyone take their own corner"
- Mates must not receive `aiAttackObject` / `aiForceAttackObject` from a partial selection attack
- Do not invent attack-move / ground force-fire scope
- Do not mark this task or README done

## Owned files

- `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp`
- `GeneralsMD/Code/GameEngine/Include/GameLogic/AI.h` (if declarations needed)
- `GeneralsMD/Code/GameEngine/Include/GameLogic/Module/AIUpdate.h`
- `GeneralsMD/Code/GameEngine/Source/GameLogic/Object/Update/AIUpdate.cpp`
- `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIStates.cpp` (only if approach/clear escort wiring requires it)
- `GeneralsMD/Code/Tests/test_gameengine.cpp` (helpers + damping tests)

## Ordered steps

1. Add free helpers (object-free, testable): formation slot from leader pose/heading; ahead-of-slot speed factor.
2. Add AIUpdate escort API: start escort (leader ObjectID), clear escort, periodic retarget of move goal + `setDesiredSpeed` damping; clear on new player order / dissolve / leader gone / attack done relocating.
3. In `groupAttackObjectPrivate` for `CMD_FROM_PLAYER` + shared FormationID: detect full vs partial (count living members with ID vs selected); partial → attack selected only + escort mates if primary out of range; full → all attack + non-leaders escort leader.
4. Write unit tests in `test_gameengine.cpp` for slot math (incl. 90° rotate) and damping (ahead &lt; 1, on-slot ~1).
5. Do **not** run the test binary — name the scoped command for Auto.

## Test plan (Auto later)

- Scoped: build/run `test_gameengine` filters for the new formation escort / slot / damping TESTs (same harness as existing `formation_shared_id_*`).

## Verification plan

- Source: partial path never calls attack on mates; escort uses live leader goal; damping present.
- Diff must not be end-station-only.

## Decision boundary

Blocked if locked plan ambiguous on escort tick rate vs state machine — prefer AIUpdate periodic retarget as plan says; do not invent a second design.

## Handoff

Paths changed, helper names, how escort clears, Solutions already tried if blocked. Status claim `complete` only as handoff — do not write docs `done`.
