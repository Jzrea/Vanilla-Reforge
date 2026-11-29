# Task: GeneralsMD core — soft escort, travel defer, slot slow

**Status:** remediae in progress  
**Role:** Builder  
**Depends:** none  
**Locked plan:** `C:\Users\ZeroTwo\.cursor\plans\formation_partial_stopgo_remediae.plan.md`

## Objective

Implement all GeneralsMD product + unit-test changes for the three locked remediae: soft MOVE escort retarget, large travel-facing delta defer (translate not rotate offsets), slot approach slow-not-reverse.

## Owned files

- `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp`
- `GeneralsMD/Code/GameEngine/Include/GameLogic/AI.h`
- `GeneralsMD/Code/GameEngine/Source/GameLogic/Object/Update/AIUpdate.cpp`
- `GeneralsMD/Code/Tests/test_gameengine.cpp`

## MUST MATCH (verbatim from locked plan)

1. Soft when already moving: `setGoalPositionClipped` + `pathfinder()->updateGoal`; still `setDesiredSpeed`; **no** `privateMoveToPosition` / `setTemporaryState`.
2. Hard only when idle / first escort / slot drifted more than ~1 cell.
3. Helper: `AI_formationEscortNeedsHardRetarget(currentGoal, newSlot)`.
4. Large travel delta: set facing + pending to travelFacing; **Do not** call `AI_rotateFormationOffset` / do not rewrite stored offsets; destinations from current world offsets.
5. Hold-to-direct keeps immediate offset rotate.
6. Helper: `AI_formationTravelFacingDeltaNeedsDefer(oldFacing, newFacing)` → true when |delta| > ~PI/8.
7. Slot behind + mate ahead: do not hard-steer U-turn; continuous speed damp floor ≥ ~0.35; soft goal forward/lateral; `AI_formationSlotApproachShouldSlowNotReverse`.

## MUST NOT

- Rewriting `friend_moveFormationToPos` path spine / crowd lane reassignment.
- Changing hold-to-direct immediate rotate.
- Commit / push / PR.
- Marking docs `done`.

## Ordered steps

1. Add failing TESTs for the three helpers in `test_gameengine.cpp` (filters named in plan).
2. Implement object-free helpers in `AIGroup.cpp` + declare in `AI.h`.
3. Wire soft/hard retarget + slot slow-not-reverse in `updateFormationEscort` (FORMATION_ESCORT_MOVE).
4. Wire travel-facing defer in `friend_moveFormationToPos` / `maybeApplyFormationTravelFacingAtClick` / apply path so large delta does not rotate offsets.
5. Wire pace/bumper damp for slow-not-reverse where plan requires (escort + reforming members) without crowd-lane rewrite.
6. Handoff with lock↔diff evidence. Do **not** run test binary (TEST AND SCRIPT BAN).

## Proof

Unit filters: `formation_escort_needs_hard_retarget_*`, `formation_travel_facing_delta_needs_defer_*`, `formation_slot_approach_slow_not_reverse_*`. Orchestrator spawns Auto Test Runner after.

## Decision boundary

If arrive-time offset rotate vs next-Create-only is ambiguous beyond plan preference ("prefer: rotate offsets when the move completes / pending facing is applied — not at order time"), implement arrive/pending-apply path if an existing hook exists; else leave offsets unrotated until next Create/hold-to-direct and note in handoff. Do not invent a third rotate policy.

## Remediae (re-lock after in-game fail)

**User:** still stop-and-go; ALL throttling even when already in formation.

**MUST:**
1. While effectively moving on FORMATION_ESCORT_MOVE: **never** hard-retarget for live-slot drift (`needsHard = !effectivelyMoving` only).
2. Skip same-formation `*= 0.55f` in `calculateMaxBlockedSpeed` when **both** units are within `AI_formationWithinSlotSlack` of their goals.
3. Mirror Generals; update README; tests for skip-crowd helper if added.

**Locked plan:** `C:\Users\ZeroTwo\.cursor\plans\formation_partial_stopgo_remediae.plan.md`

