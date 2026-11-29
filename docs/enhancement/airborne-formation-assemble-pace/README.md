# Airborne formation assemble pace

**Status:** done (unit proof green; manual in-game verify still recommended)  
**Ship path:** feature  
**Locked plan:** `c:\Users\ZeroTwo\.cursor\plans\airborne_form_assemble_3f471339.plan.md`

## Objective

Airborne Create Formation packs (jets and helicopters) **catch up then cruise** at full group pace; **same-type** packs **bank through turns** on live-slot escort with facing sync; **jets circle-hold in flight**; **helis hover-hold in formation slots**. Mixed jet+heli rigid bank/orbit/hover is out of scope (same-type only).

## Problem (from locked plan)

1. **Catch-up:** `AI_refreshFormationMovePace` only caps flight units to group speed — identical jets or helis all cruise full speed; leaders never wait; the shape only holds at the destination.
2. **Formation turns:** parallel path + world offsets let members turn independently, desync, then reassemble. Jets also hit `aiUpdateFormationArriveFacing` facePos pivots.
3. **Jet hold:** in-flight formed jets each `maintainCurrentPositionWings` on its own point; `updateFormationEscort` clears when the leader is idle with no path — pack breaks into independent orbits. Airfield / taxi / takeoff / landing / reload unchanged.
4. **Heli hover hold:** escort clears the same way; helis should **hover in formation slots**, not scatter and not jet-orbit.

## Dependency: heli mid-flight banking (already landed)

This stream **does not** re-implement or retune helicopter path banking.

- **GeneralsMD:** `moveTowardsPositionHelicopter` in `GeneralsMD/Code/GameEngine/Source/GameLogic/Object/Locomotor.cpp` banks toward the new goal while already moving; hover takeoff / near-still want stays **direct**.
- **Locked plan:** `c:\Users\ZeroTwo\.cursor\plans\heli_banking_curves_d4d32478.plan.md`
- **Formation work builds on top:** live-slot escort + facing sync for layout through banks; **do not port** heli loco banking to Generals vanilla.
- **Jets:** path banking from existing `flyJet` loco (unchanged here).

## Desired behavior

| Craft | Catch-up then full cruise | Bank through formation turns | Hold behavior |
| --- | --- | --- | --- |
| Jets (in flight) | Yes | Live slots + facing sync; no facePos pivot | **Circle** in formation — leader orbits; mates escort live slots |
| Jets (airfield) | N/A | N/A | Parked / taxi / takeoff / landing / reload unchanged |
| Helicopters (moving) | Yes | Live slots + facing sync + loco mid-flight bank | — |
| Helicopters (hovering) | — | — | **Hover in formation** — stationary live slots; yaw in place OK; **no orbit** |

### Hover vs orbit hold (locked split)

| | Jets (in flight, not airfield) | Helicopters (hovering) |
| --- | --- | --- |
| Leader idle | Keep formation escort; leader may **circle** (`maintainCurrentPositionWings`) | Keep formation escort; leader **hovers** at anchor |
| Mates | Escort **live slots** relative to leader; pack banks around hold as one shape | Escort **live slots**; station-keep / hover near slot (`FORMATION_ESCORT_GUARD` or MOVE with hover goals) |
| Escort clear | **Do not clear** while leader is formation jet in flight above terrain, not airfield states | **Do not clear** just because leader is idle / hovering |
| Wrong behavior | Independent per-jet orbits; escort cleared on idle leader | Scatter; jet-style circling |

## Approach summary (locked)

### A. Assemble throttle (jets + helis)

- Object-free `AI_formationAssembleSpeedFactor(matePos, slotPos, formationFacing)` in `AIGroup.cpp` / `AI.h`: ahead-of-slot damp like escort, **no** heading term; min `0.35`; null → `1.0`.
- Wire into `AI_refreshFormationMovePace`: `target = pace * factor` from implied-center live slot; keep overwrite rule so escort can stay slower (`desired > target` or `FAST_AS_POSSIBLE`). Refresh still runs while `isFormationEscorting()`.

### B. Formation bank turns (all jets **or** all helis)

- Leader follows formation path; mates `startFormationEscort(leader, FORMATION_ESCORT_MOVE)` instead of independent parallel paths.
- Sync `formationFacing` to leader orientation; rotate stored offsets so layout stays nose-aligned through the bank.
- **Jets only:** in `aiUpdateFormationArriveFacing`, formation jets (`minSpeed > 0`, `FormationID != NO_FORMATION_ID`) clear pending facing and succeed — **no** 4-cell `facePos`. Helis keep turn-in-place / hover arrive. Player facing-drag still uses apply-facing.

### C. Jet hold / circle (in flight only)

- In `updateFormationEscort`, when leader is `AI_IDLE` and kind is formation escort: **do not clear** if leader is formation jet **in flight** (air loco, above terrain, not airfield states). Clear on airfield / transitions as today.
- Leader anchor = leader live position; sync formation facing to leader heading.
- After Create Formation nudge or jet formation move arrives **while airborne**: ensure mates on (or restart) escort; no hold escort for grounded / taxiing jets.

### D. Helicopter hover hold

- In `updateFormationEscort`, formed heli leader idle / hovering: **do not clear** escort; mates on live slots relative to leader.
- Prefer guard / hold station keeping near slot, then hover — not continuous orbit.
- After Create Formation nudge or heli move arrives: keep or restart mate escort. Hover-from-still loco want remains direct; banking mid-flight-only.

### E. Mirror, proof, docs

- Mirror GeneralsMD AI changes into Generals (`AIGroup`, `AI.h`, `AIUpdate`, `AIStates` as touched); **no** heli loco banking port to Generals.
- Unit tests: assemble factor ahead / on-slot / behind / null; object-free jet hold-keeps-escort / heli hover-keeps-escort predicates if extracted.
- This README; orchestrator marks done after fidelity pass.

## Tasks

| ID | File | Depends |
| --- | --- | --- |
| assemble-pace | [plans/breakdown/task-assemble-pace.md](plans/breakdown/task-assemble-pace.md) | none |
| air-bank-escort | [plans/breakdown/task-air-bank-escort.md](plans/breakdown/task-air-bank-escort.md) | assemble-pace |
| hold-behaviors | [plans/breakdown/task-hold-behaviors.md](plans/breakdown/task-hold-behaviors.md) | air-bank-escort |
| mirror-generals | [plans/breakdown/task-mirror-generals.md](plans/breakdown/task-mirror-generals.md) | hold-behaviors |
| docs | [plans/breakdown/task-docs.md](plans/breakdown/task-docs.md) | assemble-pace |

## Acceptance-to-proof matrix

| # | Outcome | Success (manual / in-game) | Rejection | State preservation | Proof layer |
| --- | --- | --- | --- | --- | --- |
| 1 | Jet catch-up then cruise | 3+ jets Create Formation → leaders slow until slots fill → full cruise | Always full speed; leader never waits | FormationID kept through move | Manual + `AI_formationAssembleSpeedFactor` unit tests |
| 2 | Heli catch-up then cruise | Same with 3+ helis; no jet-only assemble gate | Helis excluded from assemble damp | FormationID kept | Manual + same unit tests |
| 3 | Jet bank together on turn | Formed jets bank together; layout holds; **no** facePos pivot then reform | Independent turns; facePos sharp pivot | Escort + facing sync through turn | Manual + source review (`friend_moveFormationToPos`, escort, `aiUpdateFormationArriveFacing` skip) |
| 4 | Heli bank together while moving | Formed helis redirect / turn: bank via loco + live slots; layout holds | Parallel paths; layout breaks | Escort + facing sync | Manual + dependency on landed heli loco bank |
| 5 | Jet in-flight hold | Formed jets already flying arrive / hold: **circle in formation** | Independent orbits; escort cleared on idle leader | Escort kept in flight only | Manual + jet hold-keeps-escort predicate (unit if extracted) |
| 6 | Heli hover hold | Formed helis arrive / idle: **hover in slots**; no scatter; **no** jet-orbit | Escort cleared; mates orbit or drift | Escort kept while hovering | Manual + heli hover-keeps-escort predicate (unit if extracted) |
| 7 | Heli leave hover into move | New order from hover: direct want from still, then bank once moving | Broken leave-hover path | Loco unchanged from heli banking plan | Manual (pairs with heli banking acceptance) |

### Manual acceptance (locked plan checklist)

1. 3+ jets Create Formation → leaders slow until slots fill → full cruise.
2. Same with 3+ helicopters → catch-up then cruise.
3. Formed jets turn: bank together, keep layout; no facePos pivot then reform.
4. Formed helis already moving turn / redirect: bank together; keep layout.
5. Formed jets **already in flight** arrive / hold: circle in formation; airfield states unchanged.
6. Formed helis arrive / hover with no new order: hover in formation slots; do not scatter; do not jet-orbit.
7. Hovering formed helis ordered a new move: direct-want leave, then bank once already moving.

## Related

- [Airborne formation inherits ground core](../../bugfix/airborne-formation-inherits-ground/README.md) — bank escort + living pace policy; escort group-cap removed so catch-up matches ground core.

## Out of scope

- Re-implementing or retuning heli mid-flight loco banking (see dependency).
- Ground formation crawl / overtake.
- Airfield / runway behavior (parking, taxi, takeoff, landing, reload, dead-airfield circle).
- Changing jet/heli locomotor templates, `flyJet` bank ease, CirclingRadius INI, or `spreadAirborneGoals` non-formation packing.
- Mixed jet+heli rigid bank/orbit/hover formation.
- Porting heli loco banking to Generals vanilla.
- Full-project test suites beyond scoped `test_gameengine` filters.

## CHANGELOG

No entry until feature ships player-facing behavior; related shipped note: helicopter path banking while already flying (see `CHANGELOG.md` heli banking entry).