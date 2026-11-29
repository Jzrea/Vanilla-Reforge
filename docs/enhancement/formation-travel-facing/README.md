# Formation travel facing

**Status:** implemented (GeneralsMD); Generals helpers mirrored, defer wiring N/A (no stored formation facing)

**Related:** [Formation depart facing](../formation-depart-facing/README.md) — from-still face-before-march and mid-march bank (ground).

## Rules

1. **Normal formation move** — When the player issues a plain Create Formation move (not hold-to-direct), formation facing is set to the **travel direction** from the group center toward the destination: opposite of where the formation came from. Stored offsets rotate with that angle, slot goals use the updated offsets, and arrive-facing (`setPendingFormationFacing`) matches the same angle.

2. **Hold-to-direct only** — `MSG_DO_FORMATION_MOVE_FACING` applies the player’s drag angle via `AI_applyFormationFacingToID` (offsets + facing + pending). That facing must **not** be overwritten by travel auto-facing on the same move.

3. **Plain move offset rotate (auto travel facing)** — On a plain Create Formation move, always apply travel facing via `AI_applyFormationFacingToID` / `applyFormationFacingToObject`: rotate stored offsets, update formation facing, and set pending arrive-facing **before** slot goals are issued. **Hold-to-direct unchanged** — player drag angle via `AI_applyFormationFacingToID`; not overwritten by travel auto-facing on the same move.

### Hold-to-direct destinations (addendum)

- Hold-to-direct issues **move goals + arrive facing** only. It does **not** assign a new `FormationID` or call Create Formation.
- **Formed units** (`FormationID != NO_FORMATION_ID`): goals use the current formation layout at `dest` — `getFormationOffset` plus `AI_facingDragGoalFromFormationOffset` with baseline `getFormationFacing()` (offset rotated by `newFacing - baselineFacing`). No width-based re-layout.
- **Unformed multi** (≥2 movers with `NO_FORMATION_ID`): **4-stage RA3 auto-pack** on the press destination. **Drag length** sets the **width envelope** only (`AI_facingDragWorldDragLength`); pitch **S** comes from unit geometry (`AI_facingDragAutoFormationSpacing`); row order from weapon range + role (`AI_facingDragAutoFormationPackForMovers`); within-row left→right from lateral projection (anti-crossover). Message **depth** remains a `0` sentinel. Stage 4: `adjustDestination`, `AI_armFormationMoveFacingPending`, `AI_facingDragApplyUnformedMovePace`. See [RA3 auto formation layout](../ra3-auto-formation-layout/README.md).
- **Single unformed** unit: goal is `dest` (unchanged).
- `AI_facingDragGoalFromSelection` remains for tests/legacy centroid math; gameplay dispatch and `InGameUI::syncFormationFacingGhosts` use the formed vs unformed split above.
- `MSG_DO_FORMATION_MOVE_FACING` does **not** route member destinations through `groupMoveToPosition` or `m_preserveFormationFacingForMove`; per-member goals are computed from the helpers above (see `GameLogicDispatch` / preview in `InGameUI`).

## Implementation notes

- `AI_formationTravelFacing(from, to)` returns `ATan2(dy, dx)` for center → goal.
- Auto-facing is skipped when travel length² is below `sqr(PATHFIND_CELL_SIZE_F)` (near-clicks).
- On **plain** formation moves (not hold-to-direct), `friend_moveFormationToPos` skips travel auto-face while `getPreserveFormationFacingForMove()` is set (e.g. partial-move paths that must keep the current facing).
- `AI_formationTravelFacingDeltaNeedsDefer(old, new)` — helper retained for unit tests (PI/8 threshold); **not** used for auto travel facing (plain moves always rotate offsets immediately).

### Playable binary

In-game behavior is **`GeneralsMD/Run/generals.exe`**, not the test harness alone. After changing `AIGroup.cpp`, rebuild the **`generals`** CMake target (or full MD build) so `Run/generals.exe` picks up travel facing.

### Call sites (GeneralsMD `AIGroup.cpp`)

| Path | Behavior |
| --- | --- |
| `friend_moveFormationToPos` | Travel auto-face when `!m_preserveFormationFacingForMove` and move is long enough; uses `AI_applyFormationFacingToID` when the group shares one `FormationID`, else per-member `applyFormationFacingToObject`. Pending after each member order. |
| `maybeApplyFormationTravelFacingAtClick` | Implied formation center → click; `AI_applyFormationFacingToID` when long enough. |
| `issueFullFormationMembersAtClick` | Calls helper before issuing guard / attack-move / move to offset slots (full formation at click). Pending after each order. |
| `issuePartialFormationPlayerOrder` (plain move branch) | Calls helper when `!getPreserveFormationFacingForMove()` before `issueDestToSelectedFormationMembers`. |
| `issueDestToSelectedFormationMembers` | Pending after each selected member’s move / attack-move order. |

### Generals (non-MD) tree

| Item | Generals |
| --- | --- |
| Object-free helpers (`AI_formationTravelFacing*`, `AI_formationTravelFacingDeltaNeedsDefer`) | Mirrored in `Generals/.../AIGroup.cpp` + `AI.h` for test / API parity |
| `friend_moveFormationToPos` travel facing (`applyFormationAutoTravelFacingOnID`) | **Not wired** — Generals has no `Object::getFormationFacing` / `setPendingFormationFacing` / preserve-move flag; `AI_applyFormationFacingToID` remains no-op |
| Hold-to-direct | Not present in Generals gameplay surface |

## Out of scope

- Partial-formation escort slot math (world-delta slots; no extra rotate).
- Full Generals travel-facing gameplay parity (would need stored formation facing on objects).
- Line-draw formation messages (`MSG_DO_FORMATION_MOVETO`, etc.).