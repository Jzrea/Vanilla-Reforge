# Formation partial move escort

**Status:** implemented (pending in-game verify)  
**Ship path:** hotfix  
**Locked plan:** `C:\Users\ZeroTwo\.cursor\plans\formation_partial_move_fix_8d2a6925.plan.md`

## Problem

After Create Formation, selecting **one** member and issuing a player move caused:

- Unselected mates to march slower than the selected leader even when all units were the same type.
- The block to lose shape; the selected unit did not hold formation with its mates.

## Root cause

`AI_formationEscortSlotPos` applied an extra `AI_rotateFormationOffset(..., formationFacing)` on top of stored formation offsets. Those offsets are already world displacements from formation center (same convention as `friend_moveFormationToPos` and `AI_formationWorldSlot`). The bad rotation mis-aimed escort goals, which triggered false “ahead of slot” speed damping.

## Fix

- Escort / partial-dest slot goals use `leader + (mateOffset - leaderOffset)` with no absolute facing rotation.
- Move escort no longer clears when the leader briefly reports `AI_IDLE` but still has a path goal or requested destination.
- Escort speed factor stays at 1.0 when the mate is behind its slot along the formation forward axis.

## Acceptance (manual)

1. Create Formation on 3+ identical units (optionally after a facing drag).
2. Select one member → right-click move.
3. Selected unit reaches the click; mates keep relative spacing and match leader pace on a straight march.

## Unit proof

Scoped `test_gameengine` filters: `formation_escort_*`, `formation_dest_from_primary_*`, `formation_world_slot`.