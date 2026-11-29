# Task: air-bank-escort

**Status:** done  
**Depends:** assemble-pace  
**Owned files:**
- `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp`
- `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIStates.cpp`
- `GeneralsMD/Code/GameEngine/Include/GameLogic/AI.h` (only if new predicates)
- Related `AIUpdate` only if needed to start escort from formation move

## Objective

Same-type airborne formation moves (all jets or all helis) use leader path + mate `FORMATION_ESCORT_MOVE` with facing sync so the pack banks as a block. Skip jet post-arrival facePos.

## MUST MATCH

- All jets or all helicopters (not mixed): leader follows formation path; others `startFormationEscort(leader, FORMATION_ESCORT_MOVE)`.
- Sync `formationFacing` to leader orientation; rotate offsets so layout stays nose-aligned.
- Path banking from existing loco only — do not retune `flyJet` or heli mid-flight bank.
- Arrive facing: formation jet (`minSpeed > 0`, FormationID set) clears pending facing — no 4-cell facePos.

## MUST NOT

- Do not re-implement heli loco banking.
- Do not jet-orbit or heli-hover hold logic here (hold-behaviors task).
- Do not port to Generals here.
- Do not change airfield/taxi/landing behavior.

## Steps

1. Detect same-type jet pack vs same-type heli pack for formation moves that currently call `friend_moveFormationToPos`.
2. Leader takes path; mates escort; sync facing during escort updates as needed.
3. Patch `aiUpdateFormationArriveFacing` for formation jets only.
4. Handoff LOCK/PROOF; name any Auto checks (no self-run).

## Proof

Source review + any new object-free predicates in `test_gameengine` if extracted.
