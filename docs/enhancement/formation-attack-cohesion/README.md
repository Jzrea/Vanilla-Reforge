# Formation attack cohesion

Status: **done**  
Locked plan: `C:\Users\ZeroTwo\.cursor\plans\formation_attack_cohesion_97982478.plan.md`

## Objective

Partial Create Formation attacks: only selected units attack; out-of-range mates continuously escort with live offsets and turn speed damping. Full formation attacks close as a rigid shape the same way.

## Locked decisions (user)

- Full formation attack → close with relative offsets (continuous shape, not end stations alone).
- Single/partial unit attack → that unit attacks only (normal approach); other formation units **move with it** when out of range.
- Maintain formation shape **as they move**; on turns, flank/side units **slow down** so the block pivots together.

## MUST NOT

- Expand who receives the **attack** order the way move expands (mates must not get `aiAttackObject` from a partial order).
- One-shot end-only engagement stations as the sole mechanism.
- Peel-off via Create Formation on one member must keep working.

## Tasks

| ID | File | Depends |
| --- | --- | --- |
| escort-and-attack | [plans/breakdown/task-escort-and-attack.md](plans/breakdown/task-escort-and-attack.md) | none |
| mirror-generals | [plans/breakdown/task-mirror-generals.md](plans/breakdown/task-mirror-generals.md) | escort-and-attack |

## Acceptance-to-proof matrix

| Outcome | Success | Rejection | State preservation | Proof layer |
| --- | --- | --- | --- | --- |
| Offset slot from leader | Mate station = leaderPose + rotate(mateOff−leaderOff) | Wrong rotate / ignore facing | N/A | Unit (`test_gameengine`) |
| Ahead-of-slot damping | Factor &lt; 1 when ahead; ~1 on slot | Always 1 / no damping | N/A | Unit |
| Partial attack mates | Mates escort, do not attack | Mates get attack order | FormationID kept | Source review + unit helpers |
| Full attack shape | All attack + escort/offset close | Collapse to single path only | FormationID kept | Source review |
| In-range partial | No mate escort | Spurious mate moves | N/A | Source review |
