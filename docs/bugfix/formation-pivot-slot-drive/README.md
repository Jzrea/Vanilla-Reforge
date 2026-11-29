# Formation pivot slot drive (off-slot path vs on-slot face)

**Status:** implemented (GeneralsMD)  
**Ship path:** hotfix

See also: [Formation depart facing](../../enhancement/formation-depart-facing/README.md) (pivot-then-go rules). [Formation pivot translate stuck](../formation-pivot-translate-stuck/README.md) (march after pivot clears).

## Problem

During **pivot-then-go** from still, ground formations were supposed to **path into travel-rotated pivot slots** first, then align travel facing only when on-slot. Instead, depart-facing often issued **face-only** locomotor goals (in-place `ANGLE` or a distant `POSITION_EXPLICIT` face point) **before** members reached their slot, so wheeled units spun or crept with no real slot drive, and path follow could stomp the short alignment nudge.

## Root cause

`aiUpdateFormationPendingFacing` (depart path in `aiUpdateFormationDepartFacing`) treated pivot the same as post-arrival facing: off-slot members still got turn-in-place or 4-cell `facePos` goals while `hasFormationPivotTranslatePending()` was true. `setLocomotorGoalPositionOnPath` could also replace an on-slot wheeled **short explicit** align goal with `POSITION_ON_PATH` during pivot.

## Fix

- Object-free [`AI_formationPivotDepartFaceMode`](../../../GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp) in `AIGroup.cpp` — classifies pivot depart-face: off-slot **DEFER** (no face loco), on-slot tracked **ANGLE**, on-slot wheeled **ALIGN_DRIVE** (used by the pivot gate below).
- [`AIStates.cpp`](../../../GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIStates.cpp) — `aiUpdateFormationPendingFacing` pivot gate while `hasFormationPivotTranslatePending()`:
  - **Off-slot** — `formationMemberWithinPivotSlot` false → return `STATE_CONTINUE` without `ANGLE` or `facePos`; slot motion comes from the pivot-slot path order only.
  - **Tracked, on-slot** (`getMinSpeed() == 0`) — `setLocomotorGoalOrientation( pending )` (`ANGLE`).
  - **Wheeled, on-slot** — short explicit from slot: `2 * PATHFIND_CELL_SIZE_F` along travel heading; flip sign via `AI_formationTrackedPreferReverse( goalCos )` for reverse; never the 4-cell `facePos` used after pivot / arrive paths.
- [`AIUpdate.cpp`](../../../GeneralsMD/Code/GameEngine/Source/GameLogic/Object/Update/AIUpdate.cpp) — `setLocomotorGoalPositionOnPath`: while pivot translate is pending and depart-face holds `POSITION_EXPLICIT`, return early so path follow does not overwrite the wheeled on-slot align goal.

## Behavior summary

| Phase | Off-slot | Tracked on-slot | Wheeled on-slot |
| --- | --- | --- | --- |
| Pivot (translate pending) | Path to slot; no depart face loco | Turn in place (`ANGLE`) | Forward / reverse / 3-point via 2-cell explicit from slot |
| After slot + pivot clear | N/A (translate march) | Normal depart/face rules at destination | 4-cell `facePos` only when pivot pending is false |

## Acceptance (manual)

1. From still, formation facing away → members **drive** to rotated slots (visible pathing), then wheeled units **reverse or nudge** on-slot; tanks **spin on-slot**; pack translates after pivot-ready.
2. Wheeled pivot: no lone 4-cell face point march in the middle of pivot; short align from slot only.
3. Mid-march re-click → bank; no stop-and-pivot (unchanged).
4. With [pivot translate stuck](../formation-pivot-translate-stuck/README.md) fix: after slots + depart clear, pack **marches** to click.

## Out of scope

- Generals (non-MD) gameplay pivot wiring.
- Airborne / jet formation behavior.
- Travel-facing or facing-drag goal math.
- Pivot center / slot issuance (`AI_issueFormationGroundMove`).