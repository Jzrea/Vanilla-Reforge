# Task: mirror-generals

**Status:** done  
**Depends:** md-core  
**Owned files:**
- `Generals/Code/GameEngine/Source/GameLogic/Object/Update/AIUpdate.cpp`
- Optional Generals AIGroup/AI.h if MD extracted helpers

## Objective

Mirror GeneralsMD jet orbit-hold escort + minSpeed pace into Generals tree.

## MUST MATCH

Same behavior as MD: skip holdStation on jet orbit hold; minSpeed floor; no ahead/group throttle on hold; catch-up when behind slack.

## MUST NOT

- Change GeneralsMD.
- Port unrelated MD-only features.
- Commit / push.

## Steps

1. Read MD `updateFormationEscort` after md-core.
2. Apply equivalent edits in Generals `AIUpdate.cpp`.
3. Mirror any new helpers.
4. Handoff LOCK/PROOF — do not mark docs done.
