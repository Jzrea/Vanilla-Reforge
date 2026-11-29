# Task: mirror-docs

**Role:** Builder  
**Depends:** md-core  
**Owned files:**
- `Generals/Code/GameEngine/Source/GameLogic/Object/Update/AIUpdate.cpp`
- `Generals/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp` (comments / helper if present)
- `Generals/Code/GameEngine/Include/GameLogic/AI.h` (if helper mirrored)
- `docs/bugfix/airborne-formation-inherits-ground/README.md`
- Cross-links in related formation READMEs if touched lightly

## MUST MATCH

- "Mirror Generals — Same `AIUpdate` / `AIGroup` / `AI.h` remediae where the fork exists."
- "Short workstream under `docs/bugfix/airborne-formation-inherits-ground/` stating inheritance model, kept overlays, remediae of pace/cap conflict"

## MUST NOT

- Port ground depart-facing into Generals beyond existing parity; remove bank escort; commit/push.

## Ordered steps

1. Mirror GeneralsMD pace/cap remediae into Generals `updateFormationEscort`.
2. Mirror bank-escort specialization comments if MD added them.
3. Expand workstream README with inheritance model, overlays, remediae note; cross-link partial-move escort + airborne assemble + jet orbit READMEs.

## Proof

Diff parity note GeneralsMD↔Generals; README updated; handoff.
