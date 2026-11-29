# Jet formation joint orbit hold

**Status:** **superseded for controller-owned idle MOVE orbit** by [airborne formation virtual reference](../../enhancement/airborne-formation-virtual-reference/README.md) (`FormationController` shared reference + slot publish). Escort-path `AI_formationJetOrbitHold*` helpers **remain** for object-free regression tests and legacy non-controller wiring; they are not the authoritative trajectory for formed fixed-wing idle MOVE after the virtual-reference reimpl. Historical remediae notes below are kept for context; in-game verify of the new controller path is tracked on the enhancement README.  
**Ship path:** hotfix (historical)  
**Locked plan:** `c:\Users\ZeroTwo\.cursor\plans\jet_orbit_remediae_f9640c0c.plan.md`

## Problem

Formed jets idle in the air each circle on their own position instead of one joint orbit pack. Slot-slack `holdStationNoRetarget` treats an idle circling jet leader as stationary. Escort ahead-damp / group cap can also throttle mates below jet minSpeed (stall feel).

After the first remediae (hold-station skip + minSpeed floor), in-game symptoms remained: mates stuck in independent `maintainPos` circles (slackers) and one jet racing at max loco speed while mates crawled (pace split).

## Fix

1. Skip `holdStationNoRetarget` during jet orbit hold; keep live-slot retarget.
2. Jet orbit-hold pace: floor at loco `getMinSpeed()`; skip ahead/turn damp and group speed cap on that path; catch-up only when behind slack.
3. **Remediae (idle hard-retarget):** When jet orbit hold and the mate is not effectively moving, always `privateMoveToPosition` (hard retarget) — do not take the soft-only path (`setGoalPositionClipped` + `updateGoal` without `AI_MOVE_TO`). Soft retarget while idle never enters `AI_MOVE_TO`, so the mate stays `AI_IDLE` and `maintainCurrentPositionWings` locks its own `m_maintainPos` → independent minSpeed circle (slacking). Predicate: `AI_formationJetOrbitHoldNeedsHardRetarget(jetOrbitHold, effectivelyMoving)` → true when `jetOrbitHold && !effectivelyMoving`. Already-moving mates keep soft retarget.
4. **Remediae (orbit cruise = minSpeed, not max):** Orbit-hold cruise speed must be the leader locomotor `getMinSpeed()` (same value the leader circle uses in `maintainCurrentPositionWings`), **not** `getCurLocomotorSpeed()` / uncapped desired (max for damage state). Using max as cruise makes on-slot mates race via `AI_formationJetOrbitHoldDesiredSpeed` while idle mates in own circles stay at minSpeed → one speeder, mates slacking. Catch-up unchanged: more than slack behind → `FAST_AS_POSSIBLE`.
5. **Remediae (idle gate — stale pathfinder goal):** In `updateFormationEscort`, idle `FORMATION_ESCORT_MOVE` used to set `leaderHoldMoveEscort` only when `!leaderStillGoing` (no pathfinder goal, not moving, not waiting). Idle circling jets often keep a stale pathfinder goal cell → `leaderStillGoing` stayed true → `leaderHoldMoveEscort` never set → `jetOrbitHold`, hard-retarget, and minSpeed cruise never ran. **Fix:** evaluate jet/heli hold **first** via `AI_formationIdleLeaderHoldMoveEscort`; only non-hold leaders still clear escort on `!leaderStillGoing`. Status remains in progress until in-game verify.
6. **Remediae (turn-circle peel + orbit radius limit):** On jet orbit hold, `updateFormationEscort` steers mates through the slot **turn-circle peel** (`AI_formationJetSlotSteerGoal` with inst/mate turn radius), then clamps the escort goal to the joint orbit envelope so mates do not drift into independent wide circles. Object-free helpers in `AIGroup.cpp` / `AI.h` (GeneralsMD):
   - `AI_formationJetOrbitHoldSteerTurnRadius(instTurnRadius, orbitRadiusLimit)` — `MIN(inst, limit)` when both positive; otherwise passthrough inst (no bogus cap).
   - `AI_formationJetOrbitHoldClampGoal(orbitCenter, orbitRadiusLimit, goalInOut)` — radial pull onto the limit circle when the goal is farther from center; inside circle unchanged; null / non-positive limit no-op.
   Escort path (non–orbit-hold jets): peel slot goal; clamp when wired. Status remains **in progress** until in-game verify.
7. **Remediae (hard pack orbit + pack helpers):** Jet orbit hold uses one joint pack envelope per formation, not per-slot peel + mate-min-turn inflate on the escort path.
   - **Stable formation facing:** While `leaderHoldMoveEscort && AI_formationJetLeaderKeepsMoveEscort`, skip nose sync (`formationFacing = leader orientation` + `AI_syncFormationFacingToHeading`) so stored formation offsets stay stable on the circle instead of spinning every frame.
   - **Pack radius:** `AI_formationJetOrbitHoldRadiusLimit(leaderOrbitRadius, mateMinTurnRadius, formationExtent)` → `MAX(0, leaderOrbitRadius) + formationExtent` (`mateMinTurnRadius` ignored; no mate-min-turn inflate). `formationExtent = AI_airborneFormationSpacing() * 2` in escort wiring.
   - **Pack goal math:** `AI_formationJetOrbitHoldPackGoal` (angle from mate to center, advanced −π/8 like wings maintain) on shared radius; steer turn capped via `AI_formationJetOrbitHoldSteerTurnRadius`; `AI_formationJetOrbitHoldClampGoal` pulls far goals onto the leader envelope. Per-mate parallel orbit centers (`AI_formationJetOrbitHoldParallelCenter`) were wired here initially; **escort maintain no longer uses them** — see remediae #8.
   Status remains **in progress** until in-game verify.
8. **Remediae (shared center / same circle):** All mates share the leader’s orbit center and radius on jet orbit hold — one joint circle, not independent `maintainPos` loops per jet. Superseded by remediae #9 (no `privateIdle` maintain drop).
   - **ParallelCenter:** `AI_formationJetOrbitHoldParallelCenter` remains an object-free helper in `AIGroup.cpp` / `AI.h` for unit tests only; **not** used in `updateFormationEscort`.
   **Ship path:** hotfix. Status remains **in progress** until in-game verify.
9. **Remediae (continuous shared-orbit angular stations):** Jet orbit hold mates never drop to `privateIdle` + `setMaintainPos` + skip retarget. `maintainCurrentPositionWings` holds center+radius only — **no phase** — so idle maintain let mates freely orbit off formation.
   - **Helpers:** `AI_formationJetOrbitHoldSharedStation` (leader angle + formation lateral → angular station on `R_shared`); `AI_formationJetOrbitHoldStationGoal` (escort goal at `stationAngle − π/8` on shared circle).
   - **Escort (every tick):** resolve leader `orbitCenter` + `R_shared`; SharedStation → station angle; StationGoal → escort; `SteerTurnRadius` + `ClampGoal`; always hard/soft retarget (never `skipJetOrbitRetarget` for idle maintain). `AI_formationJetOrbitHoldNeedsHardRetarget` unchanged.
   - **PackGoal:** retained for unit tests; escort wiring uses StationGoal.
   **Ship path:** hotfix. Status remains **in progress** until in-game verify.

## Tasks

| ID | File | Depends |
| --- | --- | --- |
| md-core | [plans/breakdown/task-md-core.md](plans/breakdown/task-md-core.md) | none |
| mirror-generals | [plans/breakdown/task-mirror-generals.md](plans/breakdown/task-mirror-generals.md) | md-core |
| docs-tests | [plans/breakdown/task-docs-tests.md](plans/breakdown/task-docs-tests.md) | md-core |

## Remediae (hold-station + jet orbit pace + idle hard-retarget)

- **Hold-station skip:** Slot-slack `holdStationNoRetarget` (idle leader, mate within slack, no soft retarget) must **not** apply when the leader is in **jet orbit hold** (`leaderHoldMoveEscort && AI_formationJetLeaderKeepsMoveEscort`). Mates keep live-slot retarget on the circle so the pack stays joint, not per-jet station idling.
- **Idle soft gap → hard retarget:** `slowNotReverse` used to force soft-only while idle (`needsHard = FALSE`). Jet orbit hold overrides: idle mates always hard-retarget live slots via `AI_formationJetOrbitHoldNeedsHardRetarget`.
- **Jet orbit-hold pace:** On `FORMATION_ESCORT_MOVE` with jet orbit hold, `cruiseSpeed` for `AI_formationJetOrbitHoldDesiredSpeed` is leader **`getMinSpeed()`**, not leader max / `getCurLocomotorSpeed()`. Desired speed: more than slack behind → `FAST_AS_POSSIBLE`; on/near slot → `MAX(cruise, mateMinSpeed)` (= shared minSpeed when cruise is minSpeed).
- **Turn-circle peel (non–orbit-hold jets):** Inst turn radius from speed/yaw when wider than mate min turn; `AI_formationJetSlotSteerGoal` peel on escort goal.
- **Hard pack orbit + pack helpers:** Stable formation facing (skip nose sync on jet orbit hold). `AI_formationJetOrbitHoldRadiusLimit` = leader + extent only. Pack goal + steer cap + clamp on shared leader center/radius (remediae #8).
- **Shared center / same circle (remediae #8–#9):** One shared `orbitCenter` + `R_shared = leaderOrbitRadius`. Continuous angular stations via `AI_formationJetOrbitHoldSharedStation` + `AI_formationJetOrbitHoldStationGoal` every escort tick — no `privateIdle` phase drop. ParallelCenter helper retained but not escort wiring.

Object-free predicates: `AI_formationEscortHoldStationAllowed`, `AI_formationIdleLeaderHoldMoveEscort`, `AI_formationJetOrbitHoldNeedsHardRetarget`, `AI_formationJetOrbitHoldDesiredSpeed`, `AI_formationJetOrbitHoldRadiusLimit`, `AI_formationJetOrbitHoldParallelCenter` (helper-only tests), `AI_formationJetOrbitHoldSharedStation`, `AI_formationJetOrbitHoldStationGoal`, `AI_formationJetOrbitHoldPackGoal`, `AI_formationJetOrbitHoldClampGoal`, `AI_formationJetOrbitHoldSteerTurnRadius`, plus `AI_formationJetSlotSteerGoal` (peel) in `AIGroup.cpp` / `AI.h` (GeneralsMD). Scoped `test_gameengine` filters: `formation_escort_hold_station_*`, `formation_idle_leader_hold_move_escort_*`, `formation_jet_orbit_hold_needs_hard_retarget_*`, `formation_jet_orbit_hold_desired_speed_*`, `formation_jet_orbit_hold_radius_limit_*`, `formation_jet_orbit_hold_parallel_center_*` (helper-only), `formation_jet_orbit_hold_shared_station_*`, `formation_jet_orbit_hold_station_goal_*`, `formation_jet_orbit_hold_pack_goal_*`, `formation_jet_orbit_hold_pack_goal_shared_leader_center_*`, `formation_jet_orbit_hold_clamp_goal_*`, `formation_jet_orbit_hold_steer_turn_radius_*`, `formation_jet_slot_steer_*`.

## Related

- [Airborne formation inherits ground core](../airborne-formation-inherits-ground/README.md) — jet orbit-hold pace is the allowed override on shared MOVE escort; group-speed cap removed off that path.

## Out of scope

Heli hover redesign; airfield ops; CirclingRadius / MinSpeed INI; flyJet retune; commit/push.