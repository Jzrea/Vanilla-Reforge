# Facing-drag selection centroid goals

**Status:** implemented (GeneralsMD)

## Problem

Hold-to-direct formation moves (`MSG_DO_FORMATION_MOVE_FACING`) placed multi-unit destinations as if the click anchored the **formation center**, so the pack slid sideways when the player meant “this spot” for the **current selection**. A lone selected unit could also inherit formation-center offset math instead of going to the drag point.

## Fix

- `AI_facingDragSelectionCenter` — arithmetic mean of selected unit positions.
- `AI_facingDragGoalFromSelection` — one unit → `dest`; two or more → `dest` plus each unit’s offset from the selection centroid, rotated by the facing delta (`AI_rotateFormationOffset`).
- Dispatch and UI preview call these helpers directly; they do not use `groupMoveToPosition` / `m_preserveFormationFacingForMove` for destination placement.

Object-free helpers live in `AIGroup.cpp` and are covered by `test_gameengine` cases `facing_drag_*`.

See also [Formation travel facing](../../enhancement/formation-travel-facing/README.md) (hold-to-direct addendum).