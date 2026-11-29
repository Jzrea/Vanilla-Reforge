# Formation Alt-waypoint peel

**Status:** remediae implemented (pending in-game verify)  
**Ship path:** hotfix  
**Locked plan:** `c:\Users\ZeroTwo\.cursor\plans\formation_waypoint_peel_fix_3b94dae2.plan.md`

## Problem

After **Create Formation**, selecting **one** member and Alt+clicking a move path:

1. **1st** Alt+click (idle) → plain `MSG_DO_MOVETO` → living pack marches; `FormationID` kept.
2. **2nd+** Alt+click (already walking) → `OrderQueue_extendWalk` → `MSG_ADD_WAYPOINT` → `groupMoveToPosition(..., addWaypoint=true)`.
3. Partial-formation expand was gated on `!addWaypoint`, so it never ran.
4. Single selection: `getMinMaxAndCenter` forces `isFormation=false` when `count < 2` → `keepFormation=false` → `setFormationID(NO_FORMATION_ID)` — selected unit **leaves** the formation.

Ground and airborne share this path.

## Fix

- `issueLivingFormationMembersWaypointAppend` — world scan like `issueLivingFormationMembersAtPrimaryClick`; `formationDestAtPrimaryClick` per living mate; `aiFollowPathAppend`; never clear `FormationID`.
- `groupMoveToPosition`: when `CMD_FROM_PLAYER && addWaypoint` and `buildPlayerFormationContext` succeeds (partial **or** full), pick primary near click → append helper → return.
- Belt: on the legacy append loop, do not clear `FormationID` when `addWaypoint` and the unit still carries one (covers single-select when `count < 2`).

Mirrored in Generals + GeneralsMD `AIGroup.cpp`.

## Acceptance (manual)

Ground tanks + airborne jets/helis:

1. Create Formation on 3+ identical units.
2. Select **one** → Alt+click point A (pack marches).
3. Alt+click point B while moving → pack gets offset append; selected unit **stays** formed; spacing held.
4. Full-formation select + Alt waypoint spine still keeps shape and IDs.
5. Create Formation peel-off on one member still works.

## Related

- [Formation partial move escort](../formation-partial-move-escort/README.md) — plain partial MOVE = whole living pack.
- [Formation waypoint + pack-progress](../../enhancement/formation-waypoint-pace/README.md) — plotted offset travel + pack-progress pace.
