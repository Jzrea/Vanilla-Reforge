# Formation overtake to slot

**Status:** implemented (pending in-game verify)  
**Ship path:** hotfix  
**Locked plan:** `C:\Users\ZeroTwo\.cursor\plans\formation_overtake_slots_020f821b.plan.md`

## Problem

After Create Formation, when members start or reform in a **single file**, the whole column crawls and units that need **lateral slots** cannot pass mates in front to peel into position.

## Root cause

Formation moves take the `groupMoveToPosition` early-return into `friend_moveFormationToPos` (no crowd lane spread). Each member still follows the spine path plus its stored offset. In a stacked corridor, `blockedBy` treats formation mates as solid blockers, and `calculateMaxBlockedSpeed` applies an extra **0.55×** same-formation crowding factor—so rear/flank units trying to reach beside-ahead slots are throttled harder than on a normal group move, and the bumper train never breaks up.

## Fix

- Add object-free helper `AI_formationNeedsMatePass(myPos, myGoal, otherPos, otherGoal)` in `AIGroup.cpp` / `AI.h` (lateral goal separation or need to pass a mate along travel → true; same station corridor → false).
- In `AIUpdate.cpp` `blockedBy`: when both share a formation ID and `AI_formationNeedsMatePass` is true, return **FALSE** (pass-through, same spirit as head-on / infantry cross).
- In `calculateMaxBlockedSpeed`: **skip** the `*= 0.55f` same-formation factor when `AI_formationNeedsMatePass` is true; keep 0.55 anti-crowd when goals align and mates are already near their slots.
- Mirror helper and collision wiring in Generals.

Collision policy only—no formation path rewrite or expand-on-move.

## Acceptance (manual)

1. Create Formation on 4+ identical ground units.
2. Force a column (narrow choke or line them up), then issue a formation move into open ground with a wide stored shape.
3. Rear / flank members peel past to their slots at near group pace; the group does **not** crawl as one single-file bumper train.
4. Once on slots and marching, members still keep spacing (0.55 anti-crowd still applies when goals align).

## Unit proof

Scoped `test_gameengine` filters: `formation_need_pass_*`.