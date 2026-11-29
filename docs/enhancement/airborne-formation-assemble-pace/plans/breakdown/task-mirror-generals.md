# Task: mirror-generals

**Status:** done  
**Depends:** hold-behaviors  
**Owned files:**
- `Generals/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp`
- `Generals/Code/GameEngine/Include/GameLogic/AI.h`
- `Generals/Code/GameEngine/Source/GameLogic/Object/Update/AIUpdate.cpp`
- `Generals/Code/GameEngine/Source/GameLogic/AI/AIStates.cpp` (if arrive-facing mirrored)

## Objective

Mirror GeneralsMD formation assemble / bank escort / hold / arrive-facing changes into Generals. Do **not** port heli mid-flight loco banking.

## MUST MATCH

- Mirror assemble factor + refresh, bank escort wiring, jet hold, heli hover hold, jet arrive-facing skip as present in GeneralsMD after prior tasks.

## MUST NOT

- Do not port `moveTowardsPositionHelicopter` mid-flight banking to Generals.
- Do not invent Generals-only behavior.

## Steps

1. Diff GeneralsMD touched files vs Generals counterparts.
2. Port formation/AI changes only.
3. Handoff LOCK/PROOF listing mirrored symbols.

## Proof

Source parity review of listed symbols.
