# Task: Partial group MOVE + dead-safe + throttle remediae

**Status:** complete (source LOCK↔PROOF; in-game verify / README not marked done per orchestrator)  
**Role:** Builder  
**Locked plan:** `C:\Users\ZeroTwo\.cursor\plans\formation_partial_stopgo_remediae.plan.md`

## Objective

1. Plain MOVE with partial formation selection issues parallel moves to **all living** members (no MOVE escort).
2. Never wait on dead queue/formation members; clear FormationID on death.
3. Escort (remaining paths): no hard retarget while moving; skip 0.55 when both on-slot.

## MUST MATCH

- All living formation members get `aiMoveToPosition` via `formationDestAtPrimaryClick`; no `startFormationEscortOnUnselectedMates` for plain MOVE.
- Attack/guard keep escort; do not expand attack receivers.
- `OrderQueue::isStepOver`: skip `obj == NULL || isEffectivelyDead()`.
- On death: `setFormationID(NO_FORMATION_ID)` + clear formation escort.
- Skip effectively dead in `friend_moveFormationToPos` / living issue helpers.
- Escort while moving: `needsHard = !effectivelyMoving` only.
- Skip `*= 0.55f` when both within `AI_formationWithinSlotSlack` of goals.

## MUST NOT

- Expand partial attack receivers.
- Commit/push; mark README done.

## Owned files

- `GeneralsMD/.../AIGroup.cpp` (issuePartialFormationPlayerOrder, friend_moveFormationToPos)
- `GeneralsMD/.../AIUpdate.cpp` (escort needsHard, calculateMaxBlockedSpeed, death/clear if here)
- `GeneralsMD/.../OrderQueue.cpp` (isStepOver)
- `GeneralsMD/.../Object.cpp` or die path for FormationID clear
- Helpers/tests in AI.h / AIGroup.cpp / test_gameengine.cpp as needed
- Generals mirrors where paths exist
- `docs/bugfix/formation-partial-move-escort/README.md` (in progress notes only)

## Proof (LOCK↔PROOF)

| Lock | Source |
| --- | --- |
| Plain MOVE → all living via `formationDestAtPrimaryClick`; no MOVE escort | `issuePartialFormationPlayerOrder` else branch + `issueLivingFormationMembersAtPrimaryClick` (`AIGroup.cpp` GeneralsMD + Generals) |
| Attack/guard escort unchanged | `startFormationEscortOnUnselectedMates` retained on attack/guard branches only |
| `isStepOver` dead skip | `OrderQueue.cpp` (GeneralsMD) |
| Death clears formation | `Object::onDie` (GeneralsMD + Generals) |
| `friend_moveFormationToPos` dead skip | `AIGroup.cpp` move loop (both trees) |
| Escort `needsHard = !effectivelyMoving` | `AIUpdate.cpp` `updateFormationEscort` (pre-existing) |
| Skip 0.55 on-slot | `calculateMaxBlockedSpeed` + `AI_formationSkipCrowdThrottle` (pre-existing) |

Scoped `test_gameengine` filters unchanged; no test binary run (orchestrator ban).
