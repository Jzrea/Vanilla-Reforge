# Task: hold-behaviors

**Status:** done  
**Depends:** air-bank-escort  
**Owned files:**
- `GeneralsMD/Code/GameEngine/Source/GameLogic/Object/Update/AIUpdate.cpp`
- `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp` (only if start/restart escort after arrive/nudge)
- `GeneralsMD/Code/GameEngine/Include/GameLogic/AI.h` (predicates if extracted)
- `GeneralsMD/Code/Tests/test_gameengine.cpp` (predicates)

## Objective

Jets in flight: keep formation escort while leader idle/circling; mates track live leader slots (orbit pack). Helis: keep escort while hovering; hover in slots (stationary; no orbit).

## MUST MATCH

- Jet hold: do not clear escort when leader `AI_IDLE` if formation jet **in flight** (not airfield/taxi/landing/reload/grounded); leader anchor = live position; sync facing.
- After airborne jet create/arrive: restart mate escort to leader.
- Heli hover: do not clear escort when formed heli leader idle/hovering; mates station-keep at live slots (guard/hover goals near slot); no jet-style circling.
- After heli create/arrive: keep/restart mate escort so pack hovers in shape.

## MUST NOT

- Do not apply jet orbit to helis.
- Do not change airfield pad behavior for jets.
- Do not retune loco CirclingRadius / hover banking.
- Do not mirror Generals here.

## Steps

1. Extend `updateFormationEscort` idle-clear gate for in-flight jets and hovering helis separately.
2. Wire post-arrive / create-nudge escort restart for both.
3. Extract object-free predicates if useful; add unit tests.
4. Handoff LOCK/PROOF.

## Proof

Unit predicates + source review of escort idle path.
