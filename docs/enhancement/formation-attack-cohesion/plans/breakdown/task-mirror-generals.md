# Task: mirror Generals

Status: **done**  
Role: Backend Builder (C++)  
Depends: escort-and-attack  
Parallel: no

## Objective

Mirror the GeneralsMD formation-attack escort + `groupAttackObjectPrivate` branching into the Generals tree for FormationID parity.

## Locked plan path

`C:\Users\ZeroTwo\.cursor\plans\formation_attack_cohesion_97982478.plan.md` — "Implementation (GeneralsMD; mirror Generals)"

## MUST MATCH

- Same partial vs full attack behavior and continuous escort semantics as GeneralsMD.
- Same clear conditions for escort.

## MUST NOT

- Redesign escort differently from GeneralsMD.
- Commit/push.
- Mark docs done.

## Owned files

- `Generals/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp`
- `Generals/Code/GameEngine/Include/GameLogic/AI.h`
- `Generals/Code/GameEngine/Include/GameLogic/Module/AIUpdate.h` (if present / needed)
- `Generals/Code/GameEngine/Source/GameLogic/Object/Update/AIUpdate.cpp`
- `Generals/Code/GameEngine/Source/GameLogic/AI/AIStates.cpp` only if required for parity

## Ordered steps

1. Diff GeneralsMD escort + attack-branch changes; port equivalents into Generals.
2. Preserve Generals API differences (no GeneralsMD-only facing APIs required unless already present).
3. Leave tests in GeneralsMD only unless Generals has an equivalent harness already linking the same helpers.

## Handoff

List mirrored symbols and any Generals gaps that blocked full parity.
