# Formation depart facing (ground)

**Status:** implemented (GeneralsMD); Generals object-free helpers mirrored

See also: [Formation travel facing](../formation-travel-facing/README.md) (offset rotate + arrive-facing at order time). Hotfixes: [Formation pivot slot drive](../../bugfix/formation-pivot-slot-drive/README.md), [Formation pivot translate stuck](../../bugfix/formation-pivot-translate-stuck/README.md).

## Rules

1. **From still — pivot then go** — Ground formations **pivot around the current implied center** onto travel-rotated slots, then **translate** to the click. Depart-facing stays **armed** for pivot-ready, but **face-only locomotor goals apply only after on-slot arrival** during the pivot phase (rule 2); off-slot motion is path-to-slot only. `AI_issueFormationGroundMove` stashes the translate destination on `AIUpdate` and issues pivot-slot goals first; `AI_tryFormationPivotTranslate` issues the march when `AI_formationPivotReady` is true.

2. **From still — depart-face during pivot** — `m_hasPendingFormationDepartFacing` stays armed for pivot-ready gating, but **loco goals are slot-aware** while `hasFormationPivotTranslatePending()`: off-slot members path to pivot slots only (no in-place face or 4-cell `facePos`); **tracked on-slot** use `ANGLE`; **wheeled on-slot** use a short explicit nudge from the slot (`2 * PATHFIND_CELL_SIZE_F`, forward/reverse/3-point via `AI_formationTrackedPreferReverse`) — **never** the 4-cell `facePos` reserved for post-slot / post-pivot facing. After the member is on-slot and pivot translate fires, normal face-only rules apply at the destination path end.

3. **Already moving** — When `isMoving() || isWaitingForPath()` **before** the move order is issued, pivot is skipped and the unit keeps rolling (bank onto travel heading; no stop-and-pivot). `AI_formationShouldBankNotDepartFace` gates pivot and depart arming.

4. **Arrive facing unchanged** — `setPendingFormationFacing` / arrive gate at path end is unchanged and independent of pivot clearing.

5. **Airborne / formation jets** — No pivot-then-go or depart-face arming (same skip as arrive-facing jets).

## Implementation notes

- **Pivot state (GeneralsMD `AIUpdate`)** — `m_formationPivotTranslateDest`, `m_hasFormationPivotTranslateDest`, optional `m_formationPivotTranslatePath[]` for group spine paths after pivot. Xfer version **30** (CRC stays at 24).
- **Helpers** — `AI_formationPivotReady`, `AI_formationMemberPivotReadyAtCenter`, `AI_issueFormationGroundMove`, `AI_tryFormationPivotTranslate` in `AIGroup.cpp` / `AI.h`.
- **Loco guards** — `setLocomotorGoalPositionOnPath` is a no-op while depart-face holds `ANGLE`, or while depart-face is active without pivot pending. During pivot, it also skips when depart-face holds `POSITION_EXPLICIT` (wheeled on-slot align). Pivot approach may still path when pivot translate is armed; see [pivot slot drive](../../bugfix/formation-pivot-slot-drive/README.md).
- **Depart-face pivot gate** — `aiUpdateFormationPendingFacing` in `AIStates.cpp` (depart branch): off-slot `STATE_CONTINUE` without face loco; tracked on-slot `ANGLE`; wheeled on-slot short explicit from slot.
- **Move states** — `AIMoveToState` / `AIFollowPathState` allow translation during depart-face when `hasFormationPivotTranslatePending()`. While pivot translate is still pending after the pivot slot, they skip arrive-facing and return `STATE_CONTINUE` so the pack march can fire; `AIUpdate` also retries `AI_tryFormationPivotTranslate` when pending even if idle.
- **Call sites** — `friend_moveFormationToPos`, `issueFullFormationMembersAtClick` / partial / selected plain moves, `MSG_DO_FORMATION_MOVE_FACING` (`GameLogicDispatch`). Attack-move and guard orders still go direct.

### Object-free helpers (`AI.h` / `AIGroup.cpp`)

| Helper | Purpose |
| --- | --- |
| `AI_formationDepartFacingNeeded(unitOrient, formationFacing)` | \|delta\| > ~0.035f |
| `AI_formationShouldBankNotDepartFace(alreadyMoving)` | Skip pivot/depart when already moving |
| `AI_formationTrackedPreferReverse(goalCos)` | goalCos < -0.34f |
| `AI_formationPivotDepartFaceMode(onPivotSlot, canTurnInPlace)` | Pivot depart-face loco mode while translate pending: off-slot → `DEFER_FACE` (path only); on-slot tracked → `ANGLE`; on-slot wheeled → `ALIGN_DRIVE` (short explicit from slot) |
| `AI_formationPivotReady` / `AI_formationMemberPivotReadyAtCenter` | Pack at pivoted slots + depart cleared |
| `AI_formationReformingMatePass` | Mate pass-through while pivoting or off-slot (mobile mates only; solid obstacles repath via `AI_formationSolidPathBlocker`) |

### Generals tree

Object-free helpers mirrored for `test_gameengine` linkage. Pivot `AIUpdate` state and gameplay wiring remain GeneralsMD-only.

## Out of scope

- Offset defer via `AI_formationTravelFacingDeltaNeedsDefer`.
- Airborne bank escort / heli loco banking changes.
- Group-wide synchronized face barrier without pivot slots.
- Custom ground arc pathfinder.

## Acceptance (manual)

1. From still, facing away from a distant click → pack pivots on **current** center first, then marches; arrive face still applies.
2. Mid-march re-click → bank; no stop-and-pivot.
3. Tank from still with face goal behind → backs while pivoting rather than 180° spin-then-drive only.
4. Hold-to-direct from still uses pivot-then-go when formed; if already moving, banks instead.
5. Jets/helis unchanged vs current airborne formation rules.