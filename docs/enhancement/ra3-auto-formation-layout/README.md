# RA3 auto formation layout (hold-to-direct)

**Status:** 4-stage size-aware pack (GeneralsMD)

## Scope

Hold-to-direct (`MSG_DO_FORMATION_MOVE_FACING`) for **unformed multi** (≥2 units without a shared `FormationID`) auto-packs destinations with a **4-stage RA3 model**. **Drag length** from press to cursor is the **width envelope** only—not neighbor spacing, not a 2D width×depth control surface, and not RA3 LMB+RMB axes.

Formed selections, single unformed movers, and Create Formation baking are unchanged.

## Four stages

### Stage 1 — coordinate frame + grid

- **F** = formation forward (drag angle); **R** = (−F_y, F_x).
- **Width envelope:** `AI_facingDragWorldDragLength(dest, cursor)` → message third real.
- **Spacing S** (from selected unit size, not drag): `S = 2×max(Geometry.MajorRadius) + padding`. Default padding uses lane body clearance (`0.15×(2×max radius)`, same family as crowd lane `1.15×` body width). `AI_facingDragAutoFormationSpacing`.
- **Cols** = `clamp(round(|D| / S), 1, N)` via `AI_facingDragAutoFormationCols`.
- **Rows** = `ceil(N / Cols)` via `AI_facingDragAutoFormationRows`.
- Spacing is part of Stage 1—not `width/(N−1)` or drag-stretched gaps.

### Stage 2 — role / range sort

- Sort unformed movers ascending by **primary weapon max range** (`Object::getLargestWeaponRange`), then **RoleWeight** tie-break (`AI_facingDragAutoFormationRoleWeight`: crusher / huge vehicle front; aircraft / support rear).
- Slice sorted list into row chunks of `Cols`; chunk 0 = front row along **F**.

### Stage 3 — anti-crossover assignment

Within each row chunk: project `(P_u − P_centroid)·R`, sort left→right, assign columns 0…`Cols−1`.

Slot formula:

```text
Offset_X = (c − (Cols−1)/2) × S
Offset_Y = −r × S
P_slot = P_target + Offset_X×R + Offset_Y×F
```

Live dispatch and ghost preview: `AI_facingDragAutoFormationPackForMovers` / object-free `AI_facingDragAutoFormationPackGoals`.

### Stage 4 — passability + speed + facing

- Each slot goal: `TheAI->pathfinder()->adjustDestination` (nearest passable snap).
- Arrive facing **F**: `AI_armFormationMoveFacingPending` after `aiMoveToPosition`.
- **Group pace:** `AI_facingDragApplyUnformedMovePace` caps movers to `AI_formationLivingPaceFromSpeeds` (minimum member cruise). Formed-ID escort pace (`AI_refreshFormationMovePace`) does not apply to unformed packs.

## Helpers

| Helper | Role |
| --- | --- |
| `AI_facingDragAutoFormationSpacing` | Stage 1 S |
| `AI_facingDragAutoFormationCols` / `Rows` | Stage 1 grid |
| `AI_facingDragAutoFormationSortOrder` | Stage 2 (tests) |
| `AI_facingDragAutoFormationSlotGoal` | Stage 3 slot math |
| `AI_facingDragAutoFormationPackGoals` | Stages 1–3 object-free |
| `AI_facingDragAutoFormationPackForMovers` | Stages 1–3 on live objects |
| `AI_facingDragAutoFormationGoal` | Legacy cell-grid test helper only |
| `AI_facingDragAutoLineGoal` | Legacy line helper (forbidden on live path) |

## Related

- [Formation travel facing](../formation-travel-facing/README.md) — hold-to-direct rules and message arguments.