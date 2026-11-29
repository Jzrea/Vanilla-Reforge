# Formation waypoint + pack-progress

**Status:** implemented (scoped unit proof; manual in-game verify recommended)  
**Ship path:** feature  
**Locked plan:** `c:\Users\ZeroTwo\.cursor\plans\formation_waypoint_pace_880ef402.plan.md`

## Objective

Ground + airborne Create Formation travel uses **per-unit plotted waypoints** and **pack-progress pace** (ahead throttle / behind catch-up). Live-slot escort remains for **partial attack/guard** shape only. Full-formation attack skips escort so out-of-range units may peel.

## Rules

| Order | Behavior |
| --- | --- |
| MOVE / queued spine / guard **position** / attack-move to **point** | Plot offset dest/path per living member; pack-progress pace; **no** `FORMATION_ESCORT_MOVE` (exception: homogeneous jet/heli MOVE restores bank escort — see [airborne-formation-bank-escort-restore](../../bugfix/airborne-formation-bank-escort-restore/README.md)) |
| Partial attack (selection ⊂ living formation) | Selected attack only; other living mates `FORMATION_ESCORT_ATTACK`; never peel / dissolve |
| Full-formation attack | Every living member `issueAttackOnUnit`; **skip** `startFormationEscort` — OOR closes via normal attack AI |
| Partial/full Guard | Keep `FORMATION_ESCORT_GUARD` / offset stations; no OOR peel |
| Jet orbit / heli hover | Unchanged overlays |

Supersedes [formation-attack-cohesion](../formation-attack-cohesion/README.md) **full** “rigid offset close” only. Partial-attack keep-shape stays.

## Pack-progress

`AI_refreshFormationMovePace` uses remaining XY distance vs pack **median** (`AI_formationPackRemainXY`, `AI_formationPackMedianRemain`, `AI_formationPackProgressSpeedFactor`). Slack = `AI_formationSlotSlack()`. Behind → `FAST_AS_POSSIBLE`; ahead → damp (min 0.35); else living pace. Escorts skip refresh. Do not wire `AI_formationAssembleSpeedFactor`.

## Proof

Scoped `test_gameengine` filters: `formation_pack_progress_*`.

## Related

- [Formation Alt-waypoint peel](../../bugfix/formation-alt-waypoint-peel/README.md) — Alt path-append on partial selection must expand to living mates and keep FormationID (not peel on 2nd waypoint).
