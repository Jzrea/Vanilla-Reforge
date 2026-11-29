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
- **`AI_formationReformingMatePass`** — also pass-through when either mate is **off slot** (not within `AI_formationSlotSlack` of its goal) or in **formation pivot phase** (`hasFormationPivotTranslatePending` on GeneralsMD).
- In `AIUpdate.cpp` `blockedBy`: when both share a formation ID and reforming mate pass applies, return **FALSE** for **mobile** mates (including idle-but-capable); **`AI_formationSolidPathBlocker`** (structures, trees, disabled/immobile allies, non-steer hulls) stays **blocked** — no stack-through; **repath around**.
- In `calculateMaxBlockedSpeed`: **skip** the `*= 0.55f` same-formation factor when reforming mate pass applies; keep 0.55 anti-crowd when **both** are on-slot and marching together.
- **`stuckRescue` rung 2** — any nearby **solid obstacle** (`AI_formationSolidPathBlocker`) **escalates to `crowdRepath`** instead of `setIgnoreCollisionTime` + step-aside (step-aside cannot clear buildings, trees, or immobile hulls).
- Mirror `AI_formationReformingMatePass` and off-slot collision wiring in Generals (pivot flags false there).

Collision policy only—no formation path rewrite or expand-on-move.

## Obstacle go-around (any impassable blocker)

When **any obstacle** stops progress on a spine or choke — **buildings, trees/shrubs, disabled or immobile allies** (EMP, held, unmanned, paralyzed, `KINDOF_IMMOBILE`, etc.) — formed and single-file movers must **repath around** it (`crowdRepath` / stuck ladder), not clamp-park or ignore-collision stack into the hull.

- **`AI_formationSolidPathBlocker`** — true obstacles (incl. non-crushable structures and terrain objects).
- **`AI_formationAllyImmobilePathBlocker`** — ally subset (disabled / immobile / no AI); **idle mobile allies are not** immobile blockers.
- Mate pass-through applies to **mobile** same-formation mates while off-slot or pivoting; it must **not** treat a true obstacle as soft ignore.

See GeneralsMD `AIGroup.cpp` helpers and `AIUpdate.cpp` `blockedBy` / `stuckRescue`.

## Acceptance (manual)

1. Create Formation on 4+ identical ground units.
2. Force a column (narrow choke or line them up), then issue a formation move into open ground with a wide stored shape.
3. Rear / flank members peel past to their slots at near group pace; the group does **not** crawl as one single-file bumper train.
4. Once on slots and marching, members still keep spacing (0.55 anti-crowd still applies when goals align).

## Unit proof

Scoped `test_gameengine` filters: `formation_need_pass_*`, `formation_reforming_mate_pass_*`, `formation_pivot_world_slot_at_center`. (`AI_formationSolidPathBlocker` / ally immobile are object-bound — no object-free unit test.)