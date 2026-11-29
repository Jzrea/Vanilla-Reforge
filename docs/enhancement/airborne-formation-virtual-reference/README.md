# Airborne formation virtual reference

**Status:** implemented (GeneralsMD); in-game idle MOVE orbit verify recommended  
**Supersedes for idle MOVE orbit:** [jet-formation-joint-orbit-hold](../../bugfix/jet-formation-joint-orbit-hold/README.md) (per-member escort orbit hold → shared `FormationController` reference)  
**Behavior spec:** [airborne-unit-formation-reimplementation](../../references/airborne-unit-formation-reimplementation.md)  
**Math companion:** [ra3-aircraft-formation-reference-cpp](../../references/ra3-aircraft-formation-reference-cpp.md)

## Problem

Formed jets idle in MOVE escort each circled on independent `maintainPos` stations while a physical leader stalled or spun formation facing every frame. Mates diverged into parallel orbit loops with pace splits. Helicopter packs needed joint translation on MOVE without forced fixed-wing orbit geometry.

## Architecture

```mermaid
flowchart LR
  orders[Move / cycle / create]
  reg[FormationControllerRegistry]
  ctrl[FormationController]
  ref[FormationReference]
  slots[Published slot targets]
  loco[Per-unit locomotor goals]
  orders --> ctrl
  reg --> ctrl
  ctrl --> ref
  ref --> slots
  slots --> loco
```

- **Registry** (`FormationControllerRegistry`): one `FormationController` per `FormationID`, advanced once per tick in `AI::update` before entity AI.
- **Virtual reference**: sole trajectory authority for airborne full-formation MOVE coordination and idle orbit — not the physical lead object position.
- **State machine**: `Idle` → `Rendezvous` → `Departure` → `Cruise` / `Regroup` → `Arrival` (reimpl §8). Fixed-wing idle uses shared orbit; helis hover with layout `None` (ID 8).
- **Geometry**: layouts 0–7 + heli `None` via existing `AI_airborneFormationOffset` / spacing `S = 4 * PATHFIND_CELL_SIZE_F` (`AIGroup.cpp`). `None` stores captured **world** offsets on the controller, not geometric slots.
- **Module**: `GeneralsMD/Code/GameEngine/.../FormationController.{h,cpp}` + registry hook in `AI.cpp`. Orders/membership wired from `AIGroup.cpp`.

## Hard preserves (unchanged by this workstream)

| Surface | Rule |
| --- | --- |
| Ground / shared **guard** and **attack** | Stay on `updateFormationEscort` `FORMATION_ESCORT_ATTACK` / `FORMATION_ESCORT_GUARD` — not the airborne idle state machine |
| **Partial plain MOVE** | Expand to all living mates on the `FormationID`; no escort-only divergence |
| **Partial attack-move / guard** | Unselected mates keep attack/guard escort |
| **Selection change** | Does not clear `FormationID` or dissolve the pack |
| **Travel facing** | Plain moves still auto-face travel; hold-to-direct keeps player drag — see [formation-travel-facing](../formation-travel-facing/README.md) |

## Facing

- Plain formation moves (air and ground): travel facing from group center → destination before slot goals.
- Airborne **Cruise/Departure**: reference heading follows travel.
- Fixed-wing **Idle/Arrival**: orbit tangent from shared reference; no per-frame nose-sync into stored formation facing on orbit hold.
- Helicopters: hover at slots; `None` translates world offsets without auto-rotate on heading change.

## Debug overlays (reimpl §18)

Existing TEMP readback in `AIGroup.cpp` (`AI_debugDrawFormationSlot*`, orbit/group getters) now publishes from **FormationController** for controller-owned airborne packs (`AI::update` → `AI_debugDrawFormationSlotIcons`):

| Overlay | Meaning |
| --- | --- |
| Slot markers | Reference + local offset (or `None` world offset) — same sample all members |
| Orbit ring | Shared center, radius, direction, phase |
| Reference arrow | Virtual position, heading, velocity toward destination |
| Captions | Pack state, readiness, per-member pos/vel error (when enabled) |

Ground guard/attack partial packs may still use lead/escort implied-center helpers. Diagnostics are record-only; no sim side effects.

## Jet-orbit-hold remediae stack

`AI_formationJetOrbitHold*` helpers remain in `AIGroup.cpp` for **object-free unit tests** and non-controller code paths. **Authoritative idle MOVE orbit** for formed fixed-wing packs is the virtual controller, not per-mate escort `maintainPos` stations. See superseded note in the jet-orbit-hold bugfix README.

## Playable binary

After logic changes, rebuild **`generals`** so `GeneralsMD/Run/generals.exe` matches the test harness:

```text
.\build.bat Release generals
```

## Scoped verification

```text
.\build.bat Release test_gameengine
.\build64\Release\test_gameengine.exe formation_controller
.\build64\Release\test_gameengine.exe formation_travel_facing
.\build64\Release\test_gameengine.exe airborne_formation
.\build64\Release\test_gameengine.exe formation_escort
.\build64\Release\test_gameengine.exe formation_slot
```

## Related workstreams

- [formation-travel-facing](../formation-travel-facing/README.md)
- [formation-depart-facing](../formation-depart-facing/README.md) (ground pivot — not replaced)
- [formation-partial-move-escort](../../bugfix/formation-partial-move-escort/README.md)
- [jet-formation-joint-orbit-hold](../../bugfix/jet-formation-joint-orbit-hold/README.md) (historical escort orbit remediae)

## Out of scope

Combat targeting redesign; airfield ops; dissolving formation on selection; full-project test suite unless requested; commit/push (Order 67 only).