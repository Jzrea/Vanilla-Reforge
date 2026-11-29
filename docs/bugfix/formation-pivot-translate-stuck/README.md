# Formation pivot translate stuck after rotate

**Status:** implemented (GeneralsMD)  
**Ship path:** hotfix

See also: [Formation depart facing](../../enhancement/formation-depart-facing/README.md) (pivot-then-go rules).

## Problem

From still, a ground Create Formation move that rotates the pack (plain travel facing or hold-to-direct) would **pivot / rotate the shape at the current center** and then stop. Units never marched to the click destination.

## Root cause

`AI_issueFormationGroundMove` stashes the click as `m_formationPivotTranslateDest` and issues pivot-slot goals first. `AI_tryFormationPivotTranslate` (via `AI_refreshFormationMovePace`) is supposed to fire the march when `AI_formationPivotReady` is true.

Two gaps left the pack idle with translate still pending:

1. **Arrive-facing at the pivot** — `AIMoveToState` / `AIFollowPathState` treated pivot-slot success as path end and ran arrive-facing while `hasFormationPivotTranslatePending()` was still true. When facing cleared, the move state returned `STATE_SUCCESS` and exited without issuing the march.

2. **Retry only while `isMoving()`** — `AIUpdate` called `AI_refreshFormationMovePace` only when moving. Idle members with pending pivot translate never retried. Combined with `AI_formationPivotTranslateGateID` (lowest ObjectID must fire the pack translate), a gate unit that went idle first stalled the pack forever.

## Fix

- [`AIStates.cpp`](../../../GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIStates.cpp) — While pivot translate is pending, skip arrive-facing and return `STATE_CONTINUE` after the pivot slot / path end so the unit keeps calling `AI_tryFormationPivotTranslate`. If translate fires in the same frame (pending cleared by refresh), still return `STATE_CONTINUE` so arrive-face does not run at the pivot. Arrive-face only after a true destination end with no pivot pending.
- [`AIUpdate.cpp`](../../../GeneralsMD/Code/GameEngine/Source/GameLogic/Object/Update/AIUpdate.cpp) — Call `AI_tryFormationPivotTranslate` whenever `hasFormationPivotTranslatePending()`, even when not moving. Living-pace refresh still runs only while moving.

## Acceptance (manual)

1. From still, Create Formation → hold-to-direct rotate then release on a distant click → pack pivots, then **marches** to the click; arrive-face only at destination.
2. From still, plain formation move facing away → same pivot-then-go.
3. Mid-march re-click → bank; no stop-and-pivot.

## Out of scope

- Generals (non-MD) gameplay pivot wiring.
- Airborne / jet formation behavior.
- Travel-facing or facing-drag goal math.
