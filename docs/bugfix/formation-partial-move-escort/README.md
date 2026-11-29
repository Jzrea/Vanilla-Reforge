# Formation partial move escort

**Status:** remediae implemented (pending in-game verify) — partial plain MOVE = whole living group; dead-safe queue/formation; on-slot skip 0.55  
**Ship path:** hotfix  
**Locked plan (prior):** `C:\Users\ZeroTwo\.cursor\plans\partial_formation_live_escort_23120f07.plan.md`  
**Re-lock (stop-go / no reverse):** `C:\Users\ZeroTwo\.cursor\plans\formation_partial_stopgo_remediae.plan.md`  
**Re-lock (user correction):** selected primary must respect formation pace — must not race at full individual speed while the pack lags.

## Problem

After **Create Formation**, selecting **one** member and issuing a player move caused:

- Unselected mates to march slower than the selected leader even when all units were the same type.
- The block to lose shape in transit; mates did not keep relative spacing with the selected unit (ground and airborne).
- If the selected unit raced ahead, mates did **not** accelerate to close the gap—they stayed at leader pace while slots drifted behind the live pack.
- Airborne packs were especially prone to the leader leaving mates because escort anchors could follow path goals instead of the live leader.
- **(Re-lock)** The **selected unit still speeds ahead** and ignores formation speed; only mates were adjusted. Primary must wait / match formation pace when mates are catching from behind.

## Root cause

### Slot math (prior remediae)

`AI_formationEscortSlotPos` applied an extra `AI_rotateFormationOffset(..., formationFacing)` on top of stored formation offsets. Those offsets are already world displacements from formation center (same convention as `friend_moveFormationToPos` and `AI_formationWorldSlot`). The bad rotation mis-aimed escort goals, which triggered false “ahead of slot” speed damping.

### Live anchor during MOVE escort

In `updateFormationEscort` (`FORMATION_ESCORT_MOVE`), escort slot positions were anchored to the leader’s **pathfinder goal** or **requested destination** instead of the leader’s **live position** while moving. Mates path toward final formation slots on independent routes while the primary leaves the pack.

`friend_getRequestedDestination()` is never NULL (it returns `&m_requestedDestination`), so a bogus “has destination” check overwrote the live pose whenever `goalPosition` failed (common for aircraft) and corrupted the “leader still going” idle gate.

### Catch-up pace capped to leader speed

Escort desired speed was always `leaderDesiredSpeed * AI_formationEscortAheadSpeedFactor(...)`. The factor already returns **1.0 when behind** and damps only when ahead—but multiplying by leader speed means mates **behind** the live slot never run at full locomotor speed to close a gap when the primary has pulled ahead. Destination-anchored slots could also falsely treat rear units as on/ahead and damp them.

### Primary ignores formation pace (re-lock)

Partial-move primary gets a normal player `aiMoveToPosition` at `FAST_AS_POSSIBLE`. `AI_refreshFormationMovePace` only runs for **airborne**, only when `getGroup()` is non-null, and that group is often **only the selected unit** (escorts are outside the AIGroup)—so the primary never waits for lagging mates and never uses living-formation pace.

## Fix

### Slot goals (prior remediae)

- Escort / partial-dest slot goals use `leader + (mateOffset - leaderOffset)` with **no** absolute facing rotation on stored offsets.

### Live leader anchor for MOVE escort

- While the leader is moving (`FORMATION_ESCORT_MOVE`, not jet/heli hold-idle), anchor escort slots on **`*leader->getPosition()`** (live pose), then `AI_formationEscortSlotPos` and airborne Z helpers.
- Do **not** prefer pathfinder goal or `m_requestedDestination` as the anchor during travel.
- Replace the always-true requested-dest check with a real “leader still going” activity check (`goalPosition`, `isMoving()`, non-idle move state, etc.) so escort is not cleared or kept incorrectly when the leader briefly reports idle but still has a path.

### Catch-up pace (user lock)

Along formation forward vs **live** slot (`along = (mate − slot) · forward`):

| Position | Speed |
| --- | --- |
| **Behind** live slot (`along < 0`) | **Full catch-up** — max locomotor speed; do not clamp to `leaderDesiredSpeed`; skip airborne group speed cap while catching up |
| **On / near** slot | Match leader pace (`leaderDesiredSpeed` / current locomotor speed) |
| **Ahead** of slot | Damp via `AI_formationEscortAheadSpeedFactor` (slow only when in front—someone catching from behind) |

### Primary formation pace (re-lock — MUST)

While a formed unit is the **move primary** (moving with `FormationID`, not formation-escorting) and living mates share that ID:

- Cap desired speed to **living formation pace** (min travel speed across living formation members — not `AIGroup::getSpeed()` of the selection alone).
- If any mate is **behind** their live slot relative to this primary, **damp the primary further** (wait for catch-up from behind). Primary must not stay at uncapped individual max while the pack lags.
- Apply for **ground and airborne**.
- Escort mates keep the catch-up table above (behind → full speed).

**Remediae (implemented, pending in-game verify):** `AI_refreshFormationMovePace` returns immediately for formation **escorts**; move primaries use `AI_formationLivingPace` + live-slot mate `along` via `AI_formationPrimaryWaitFactor`. `AIUpdate` calls refresh for any moving formed unit (ground + air). Helpers: `AI_formationLivingPaceFromSpeeds`, `AI_formationMateAlongRelativeSlot`, `AI_formationPrimaryWaitFactor`.

### Partial plain MOVE = whole formation march (re-lock — MUST)

Selecting one formed member and issuing a **plain move** (not attack-move, not guard) must order **every living** mate in that `FormationID` to parallel `aiMoveToPosition` destinations from `formationDestAtPrimaryClick` (primary-near-click anchor). **No** `FORMATION_ESCORT_MOVE` on unselected mates for plain MOVE — attack-move and guard still use escort on unselected mates (attack receivers not expanded).

**Remediae (GeneralsMD + Generals mirror, pending in-game verify):**

- `issueLivingFormationMembersAtPrimaryClick` — world scan like full formation issue, `formationDestAtPrimaryClick` per mate, skip `isEffectivelyDead`.
- `friend_moveFormationToPos` / selected partial issue helpers skip effectively dead.
- `Object::onDie`: `setFormationID(NO_FORMATION_ID)` + `clearFormationEscort()` so corpses leave formation crowd / blocker math.
- `OrderQueue::isStepOver` (GeneralsMD): skip `obj == NULL || isEffectivelyDead()` before `isWorking` (queue must not wait on dead).

### Stop-go on partial MOVE escort (re-lock — MUST)

Every `FORMATION_ESCORT_RETARGET_FRAMES` ticks, `privateMoveToPosition` for escort mates resets move state → visible stop-and-go while slots track the live leader.

**Remediae (GeneralsMD + Generals mirror where paths exist):**

- **Soft retarget** when already moving or waiting for path: `setGoalPositionClipped` + `pathfinder()->updateGoal` (no `setTemporaryState` / move onEnter speed reset).
- **Hard retarget** only when idle, first escort bind, or slot drift **>&nbsp;1 pathfind cell** from current goal (`AI_formationEscortNeedsHardRetarget`).
- When **slow-not-reverse** applies (slot behind unit forward and a mate is ahead along march): force soft path (no hard retarget), lateral soft goal (`formationEscortSoftSlotGoal`), pace floor **≥ 0.35** — slow forward, **no U-turn / no brake-to-zero** from this rule (`AI_formationSlotApproachShouldSlowNotReverse`).

**Stop-go remediae (re-lock — in-game still stop-go + all-throttle when formed):**

- While `isMoving() || isWaitingForPath()` on `FORMATION_ESCORT_MOVE`, **never** hard-retarget for live-slot drift — `needsHard = !effectivelyMoving` only (idle / first bind still hard). Soft path every escort tick: `setGoalPositionClipped` + `updateGoal` + `setDesiredSpeed`.
- Same-formation bumper `calculateMaxBlockedSpeed` `*= 0.55f` is **skipped** when both units are within formation slot slack of their goals (`AI_formationSkipCrowdThrottle` / `AI_formationWithinSlotSlack`). Keep 0.55 while reforming (off slot); `AI_formationNeedsMatePass` pass-through unchanged.

### Generals mirror

Same `AIUpdate` / `AIGroup` escort anchor, pace, primary-wait, **soft MOVE escort**, and **slow-not-reverse** helpers mirrored in the Generals tree (`updateFormationEscort`, object-free thresholds PI/8, 0.35, one-cell hard retarget). Generals has **no** stored `formationFacing` / travel-facing wiring in `friend_moveFormationToPos` (see formation-travel-facing README). **Remediae (travel facing):** plain formation moves again rotate offsets to travel direction immediately at order time (`AI_applyFormationFacingToID`); large-delta defer is no longer applied on auto travel facing (user-verified regression).

## Acceptance (manual)

Ground **and** airborne (jets + helicopters):

1. **Create Formation** on 3+ identical units (optionally after a facing drag).
2. Select **one** member → right-click move.
3. Selected unit reaches the click; the pack **holds relative spacing in transit** (mates live-escort the primary, not independent paths to a final destination).
4. If the primary starts to pull ahead, **primary slows** (formation pace / wait); mates go **full speed** until on their **live** slot; **only** the unit(s) ahead of slot slow.
5. On slot, pack marches at shared formation pace.
6. **(Re-lock)** Mates **roll smoothly** — no stop-go every few frames while escorting.
7. **(Re-lock)** If a mate’s slot is **behind** it and another unit is **ahead** on the march line, that mate **slows** (≥ ~0.35 pace) and does **not** spin opposite or hard-brake to chase the slot.

## Unit proof

Scoped `test_gameengine` filters:

- `formation_escort_*` (including catch-up: behind → full speed not leader-capped; on-slot → match leader; ahead → damp factor &lt; 1)
- `formation_escort_needs_hard_retarget_*` — drift within one cell → soft; beyond → hard; null goals → hard
- `formation_skip_crowd_throttle_*` — both on slot → skip 0.55; one off slot → false; null args → false
- `formation_slot_approach_slow_not_reverse_*` — behind slot + mate ahead → slow path; no mate or slot ahead → false
- `formation_primary_*` / `formation_living_pace_*`: living formation pace; primary damp when mate behind live slot; refresh no-op on null args (escort skip is source-level in `AI_refreshFormationMovePace`)
- `formation_dest_from_primary_*`
- `formation_world_slot`

## Related

- [Formation Alt-waypoint peel](../formation-alt-waypoint-peel/README.md) — 2nd+ Alt path-append must keep FormationID and append offset dests for every living mate.
- [Airborne formation inherits ground core](../airborne-formation-inherits-ground/README.md) — airborne MOVE escort uses the same catch-up/pace core; bank escort is an overlay, not a second system.
