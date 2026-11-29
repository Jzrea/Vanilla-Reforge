# RA3-inspired Orders and Stances — Implementation Contract

Target: Cursor Composer 2.5 | Existing C++ game project | Implement, test, integrate.

## 0. Agent directive

Implement the seven actions below end-to-end in the existing repository. Inspect the repository before editing. Treat this document as the behavior contract and `ra3-orders-reference-cpp.md` as illustrative C++17 logic, not a drop-in engine or extracted RA3 source. Preserve existing movement, targeting, pathfinding, formation, input, save/config and networking conventions. Do not create parallel command systems or hardcode a second set of bindings in the launcher. Do not stop after a plan or UI-only implementation.

1. Locate unit command dispatch, movement/steering, weapon targeting, damage/collision, formation controller, selection, input mapping, Game Settings, Custom Launcher Settings, serialization and tests.
2. Identify reusable components and capability flags. Add characterization tests for existing normal movement, attack-move and formations.
3. Implement shared order data, command validation, deterministic execution and the four stance policies.
4. Implement waypoint plotting/patrol, crush movement and reverse movement; wire existing UI and input.
5. Expose all seven actions in both settings surfaces using one registry and compatible persistence.
6. Run focused and regression tests; fix failures. Report changed files, actual tests/results and any unresolved gaps. Do not claim tests passed unless run.

## 1. Scope and invariants

- **Waypoint Planning & Patrol** is one configurable action. It toggles a persistent plotting mode; it is NOT hold-to-queue. Patrol is constructed within this mode, not a separate configurable order.
- **Aggressive Stance, Guard Stance, Hold Ground Stance, Hold Fire** are four mutually exclusive persistent unit combat policies. They are not movement orders and do not replace the explicit order queue.
- **Crush Move and Reverse Move** are explicit movement order types, not persistent stances. They can be queued by the plotting mode.
- Existing Move, Attack, Attack Move, Stop, special abilities and formations remain functional. Do not rename or repurpose them.
- All execution must use the authoritative existing simulation; UI submits intent, not damage/position updates. AI-issued orders use the same validator and execution path.
- Keep order intent, current execution, stance, temporary combat interruption, and UI plotting state separate.
- Use the engine's existing units, coordinates, IDs, tick rates, fixed-point/deterministic conventions and config format. Names and structs in the reference are illustrative.

## 2. Shared action registry and settings

| Stable conceptual action ID | Display label | Suggested default | Input behavior |
|---|---|---|---|
| `orders.waypoint_planning` | Waypoint Planning & Patrol | Ctrl+Z | Toggle persistent plotting mode |
| `orders.stance.aggressive` | Aggressive Stance | Alt+A | Apply stance to selection |
| `orders.stance.guard` | Guard Stance | Alt+S | Apply stance to selection |
| `orders.stance.hold_ground` | Hold Ground Stance | Alt+D | Apply stance to selection |
| `orders.stance.hold_fire` | Hold Fire | Alt+G | Apply stance to selection |
| `orders.crush_move` | Crush Move | G | Arm one-shot destination targeting |
| `orders.reverse_move` | Reverse Move | D | Arm one-shot destination targeting |

The suggested defaults are RA3-inspired; Ctrl+Z is chosen for plotting because the requested UX is persistent planning, not Alt-hold queueing. If Ctrl+Z or any other key conflicts with an existing action, preserve existing bindings and use the project's conflict-resolution flow. Reuse an existing equivalent action ID if present; migrate aliases rather than creating duplicates. G/D arm targeting, not a movement until a valid destination is chosen. Exact mouse button follows the project's existing command convention (RA3 normally uses RMB).

### Settings requirements

- Add an Orders section under the existing keybind/controls category in **Game Settings** and **Custom Launcher Settings**. Show all seven rows, with consistent labels, defaults, localization keys, input contexts and descriptions.
- Use one shared action descriptor registry and one compatible configuration schema for both applications. If separate binaries/languages, share the existing schema or generate/read the same manifest; never maintain hand-copied divergent lists.
- Support rebind, unbind if existing UX permits, reset individual/defaults, apply/save/cancel, and conflict display. Respect existing UX and settings precedence. Do not silently overwrite user bindings.
- Match full chords before bare keys; Alt+D is Hold Ground and must not also arm Reverse Move. Alt+G is Hold Fire and must not arm Crush Move. Ignore text entry/chat/modal contexts and auto-repeat for one-shot/toggle commands. Use game input focus and capture rules.
- Missing new keys in old configs receive defaults via migration; preserve unknown/unrelated settings. Respect explicit unbound values. Repeated migrations are idempotent. Malformed bindings use existing recovery behavior.
- Ensure a binding saved by Custom Launcher Settings is read by the game at startup. In-game changes persist using the same profile/precedence mechanism, and are reflected on reopening launcher settings. Do not require launcher restart of a running game unless existing architecture requires it; do not invent live cross-process sync.
- Wire existing command panel / context cursor if applicable. Disabled actions show capability reason; mixed selection operates on eligible units only and reports skipped units using existing feedback.

## 3. State model

Per unit: `stance`, explicit order queue, current execution state, guard anchor, optional autonomous engagement, movement capabilities. Per route/group: immutable route ID/version, ordered nodes, loop start index (optional), member ownership and each member's progress. Per local input controller: plotting session and armed targeting action. Never store UI mode in a unit stance or network simulation component.

An explicit order has a stable ID, type, validated world position or entity target, optional route/formation references, and execution status. Use existing handles with generation checks, not raw entity pointers persisted across frames.

- Stance persists until changed or unit lifecycle ends. Default Guard for new eligible combat units unless a deliberate existing scenario/unit default overrides it.
- Noncombat units may accept movement and patrol without acquiring targets. Do not manufacture weapons or capabilities.
- New immediate explicit orders replace previous explicit queue and temporary autonomy; queued orders append only in queue/plot contexts. Stop cancels route ownership, queue, active target/movement and autonomous chase; keep stance, establish current position as anchor, and allow ordinary subsequent acquisition.
- A stance change cancels only incompatible autonomous behavior and revalidates weapon permissions; it does not delete or restart a player route, explicit attack, or formation movement.
- An order invalidated by destruction, transformation or impossible path must terminate/retry using bounded engine policies, not stall forever or teleport.

## 4. Waypoint Planning & Patrol

### 4.1 Plotting UX (required, deliberately not RA3 Alt-hold)

- With eligible selected units, activate Waypoint Planning & Patrol once to enter `Plotting` mode. Snapshot selected controllable IDs; display visible mode indicator and route preview. Releasing the key does nothing. No movement occurs merely from drafting.
- Each normal world command click appends a validated Move or explicit Attack node (according to existing context resolver). Existing Attack Move targeting can add Attack Move nodes. Armed Reverse/Crush targeting adds its specific movement node. Keep the same plotting session after each valid append.
- Draw ordered numbered markers, segments and direction arrows. Attack nodes use entity indicators. Preview actual route intent, not a claim of exact pathfinder geometry. Clearly distinguish draft from committed route and invalid destinations.
- Recommended UI affordances: click the action again or use an existing Confirm control to commit an open sequence; Escape cancels the draft without touching previous orders; Undo/Backspace while plotting removes last draft node only if not conflicting with existing controls. These are proposed integration defaults, not additional mandatory settings rows.
- Selection replacement or input loss/modal: cancel uncommitted draft cleanly (focus loss may suspend instead if existing UX guarantees safe recovery). Do not silently apply a route to a different selection. Existing orders continue while drafting; no global pause.
- Commit submits one authoritative route command for the captured eligible selection, replacing prior orders. Reject empty/invalid drafts with feedback and no mutation. Revalidate targets, ownership and capabilities at commit. Preserve stable per-unit formation slots, where supported.

### 4.2 Patrol creation inside plotting

- Plot an open route A → B → C. Click the existing A marker to close the route, yielding A → B → C → A indefinitely. Detect using screen-space hit test on the actual marker (not raw world-coordinate equality). Closing a later marker is permitted as an optional prefix+loop: A → B → C → D → B repeats B/C/D after A. Minimum two distinct navigable movement nodes in loop; no zero-length self-loop.
- Only valid position-based movement nodes can form a repeating patrol loop. Explicit entity attack nodes can be in a one-time prefix but not a loop; use Attack Move for repeatable combat traversal. Reject unsupported closure with clear feedback; leave draft editable. Optional reverse/crush loop segments must be capability-valid and use their specific movement semantics.
- Closure marks the loop and immediately commits it (chosen default); action exits plotting. Render the closing edge and patrol icon on selected committed route. No separate Patrol hotkey, hold gesture, or automatic bounce-back on an open route.
- Open sequence executes once, then goes idle at its final successful location. Closed sequence repeats until Stop, replacement command, death or other existing explicit cancellation. Deselecting units, switching stance, camera motion or UI reload does not cancel an accepted patrol.
- Implement index advancement once per simulation step on arrival/terminal completion. Last node advances to loop start for patrol, not to prefix. Avoid duplicate closure node and unbounded queue growth.
- Arrival uses existing locomotor reach tolerances (aircraft/ships differ). A route does not finish on mere proximity if the formation or aircraft controller requires capture/orbit transition. Reuse existing group order/arrival semantics and bounded laggard handling; do not force all units to wait forever for a blocked member.
- A temporarily blocked leg invokes existing path replanning/backoff. On permanent failure use existing skip/abort policy; for patrol, prevent endless failed-leg spin (e.g. after all nodes fail in a cycle, stop and notify). Entity targets that die before their one-time attack leg are skipped safely.

### 4.3 Combat while moving on a route

- Move nodes retain normal movement semantics; a stance does not silently convert every Move into Attack Move. Units may fire while moving only if existing weapon/locomotor permits it and stance allows it.
- Attack Move nodes intentionally pause for legal engagements and then resume the exact node/progress. Stance still governs autonomous fire/chase: Hold Fire does not autonomously attack; Hold Ground can fire in range without off-route pursuit. Guard uses temporary anchor/resume behavior; Aggressive can pursue within engine limits, then resume route on loss/termination.
- Explicit Attack nodes execute a player-directed attack, even under Hold Fire or Hold Ground (subject to capability and legality); once complete, continue route. Never treat a queued Attack node as permission to auto-attack unrelated units.
- Route loop state remains intact during temporary engagements. After interruption, resume current leg, not restart from node zero or advance before arriving.

## 5. Combat policy matrix

| Behavior (autonomous) | Aggressive | Guard | Hold Ground | Hold Fire |
|---|---|---|---|---|
| Scan/acquire legal hostile targets | Yes | Yes | In weapon reach only | No |
| Attack hostile mobile units | Yes | Yes | In reach | No |
| Consider hostile structures | Yes | Existing guard/threat rules | In reach, legal | No |
| Approach to firing range while idle | Yes | Yes, within guard policy | No | No |
| Pursue retreating target | Yes, while legal | Limited; disengage/return | No | No |
| Return to guard anchor after engagement | No (unless explicit route resumes) | Yes | No autonomous displacement | No autonomous displacement |
| Automatic retaliation | Yes, if legal | Yes, if legal | In reach | No |
| Explicit move/attack allowed | Yes | Yes | Yes | Yes |

All target choices use existing visibility, fog, ownership/diplomacy, target masks, range, line of fire, weapon cooldown, ammunition, status effects and engine target scoring. No omniscient acquisition. Distinguish sight/acquisition from actual weapon reach. Preserve current target if legal unless existing priority/hysteresis chooses a better one. Use deterministic target selection and tie-breaking. Do not introduce a scan across all entities every tick; use existing spatial queries and target cache cadence.

## 6. Aggressive Stance

- Idle: acquire visible legal hostile units/structures, move into attack range if needed, fire, pursue while target remains legal; reacquire after death/loss.
- No automatic return to the initial position after autonomous idle combat. The unit may remain where combat ended, then acquire another target.
- Terminate chase for death, invalid relation, lost visibility according to existing memory rules, unreachable target or existing leash/safety constraints. Do not invent global omniscient chasing.
- If interrupted explicit Attack Move/patrol leg exists, return to that leg's execution context when engagement ends. An ordinary move/reverse/crush is not interrupted by stance-driven pursuit.

## 7. Guard Stance (default)

- Idle: acquire eligible hostile targets within the engine's detection/guard policy. Before autonomous movement, retain a stable guard anchor (last completed commanded position, current position when entering idle/Guard, or an existing assigned formation slot).
- Move to a legal firing location if needed and engage. Limit chase by guard policy and anchor; do not overwrite anchor every tick or every time the target moves.
- When target is destroyed, retreats out of permitted area, becomes illegal/unreachable or engagement otherwise terminates, return to the anchor through normal pathfinding. Optionally reacquire legal threats en route using existing guard behavior without shifting the anchor or oscillating indefinitely.
- If a new explicit command is issued, cancel old anchor return and update anchor only on completion/new idle. During Attack Move or patrol, resume the interrupted leg rather than detouring to a stale idle anchor.
- Guard radius/leash/return thresholds should reuse unit data; if absent, introduce named tunables tied to sight/weapon ranges. Exact numbers are engine-specific, not verified RA3 constants.

## 8. Hold Ground Stance

- Stay at assigned/current location when idle; acquire and fire only on legal targets reachable from current position. No automatic movement to obtain firing angle/range, chase, or return-to-old-anchor action.
- Existing turret/body aiming can continue when supported; do not translate unit just to aim. Explicit Move, Attack, Attack Move traversal, Crush, Reverse and route following still work. After explicit movement ends, hold the new position.
- Attack Move may pause to engage in-range threats, but autonomous target pursuit must not pull the unit off route. Explicit Attack may approach its selected target according to normal command rules.
- Fixed-wing aircraft cannot physically freeze in the air: maintain existing minimum-speed loiter/orbit or landing policy around assigned location; helicopters use existing hover controller. Do not override locomotor invariants. This is an adaptation requirement, not a claim about exact RA3 aircraft behavior.

## 9. Hold Fire

- Suppress autonomous target acquisition, autonomous weapon fire, retaliation and chase, including while being attacked. Clear previously selected autonomous target and pending autonomous shot intents on stance change; do not undo already spawned projectiles or damage.
- Explicit player Attack/Force Attack may fire at the commanded legal target until that explicit order ends, then restore silence. An ordinary Move, patrol or Attack Move does not itself authorize automatic fire under Hold Fire. Explicit special abilities retain existing authorization semantics.
- Gate fire at the actual weapon authorization path as well as acquisition; do not allow a stale target, callback or secondary weapon to bypass it. Passive non-weapon effects and unavoidable physical crush contact follow existing mechanics.
- Do not make the unit invulnerable, disable locomotion, or erase pending commands. Switching to another stance allows acquisition again on normal scheduler cadence.

## 10. Crush Move

### Intent and eligibility

A force-movement order to a world position, allowing a capable vehicle to traverse eligible crushable hostile units instead of avoiding them as ordinary dynamic obstacles. It is not Attack Move, not an attack command targeting an entity, and not a persistent stance.

- Accept only units with existing crush capability for the current locomotor/form. Validate passable destination and terrain. Clicking an enemy in targeting mode resolves a destination at its world position; do not change it to a tracking attack.
- Use existing crush class/weight vs target crushability rules, allegiance restrictions, state, layer/elevation and immunity. Do not assume all vehicles crush all infantry. No crush through buildings, terrain, allied units or incompatible targets unless an explicit existing game rule allows it.
- Mixed selection: execute only eligible units; skipped units retain their existing orders. Never silently issue normal Move to ineligible units.

### Path and collision

1. Ask normal pathfinder for route with an order-specific traversability/avoidance policy: eligible crushable hostiles may be traversed; terrain, hard obstacles and noncrushables remain blocking.
2. Use same policy in local avoidance/steering so the pathfinder does not allow contact while avoidance prevents it. Preserve separation from friendly units and other hard blockers.
3. Move toward selected destination without autonomous off-route pursuit. Allow existing weapon behavior if permitted by stance and locomotor.
4. On actual swept collision/authoritative overlap with eligible hostile target, invoke existing crush damage/destruction resolution once per valid contact. No damage merely because a target was clicked or intersects a planned segment. Use existing collision system and deterministic tick order to prevent duplicate kills/tunneling.
5. Replan if obstacles change; finish on normal arrival, replacement, cancellation or bounded failure. Restore ordinary navigation policy immediately on exit. Ordinary movement retains whatever incidental crushing rules already exist.

Crush Move does not override Hold Fire weapon restrictions, but explicitly authorized physical crushing still works. It does not turn on Aggressive stance.

## 11. Reverse Move

- One-shot move to chosen destination for units with reverse-capable locomotor (normally relevant ground vehicles; other classes only when supported by their data). Reject unsupported units; no silent forward fallback.
- Preserve hull-forward axis toward the opposite of actual travel tangent. For desired backward velocity `v`, target hull heading is `heading(-v)` in the project's coordinate convention. Use shortest-arc turn, existing turn-rate/acceleration and reverse-speed caps. At sharp bends, steer along path and align safely; do not drive sideways or snap hull rotation.
- Initial turn may be needed if destination is not behind the unit. Do not implement a normal forward movement followed by a cosmetic rotation. Use signed reverse throttle or existing reverse locomotor mode. Turret aiming stays independent if existing unit supports it.
- Frontal/rear armor checks use actual hull orientation, not path direction or order label. Reuse existing directional damage; no extra armor multiplier or immunity just because reverse was selected.
- Normal hard-obstacle avoidance, path replanning, collision and formation separation remain enabled. Existing firing while moving is allowed only when stance and weapon rules permit it; no autonomous chase overrides retreat.
- On completion/cancel/replacement or transformation, restore normal movement mode. Keep actual final hull facing (unless another explicit order/formation requires alignment). Do not rotate automatically toward the destination on arrival.
- Reuse per-unit reverse speeds and group movement limits. For a reverse formation, group path tangent represents velocity, not hull facing; preserve intended slot geometry and consistent orientation without mirroring slots unexpectedly. Unsupported members are skipped with feedback.

## 12. Explicit intent and precedence

Process player commands through existing simulation ordering, then arbitrate:

1. Existing death/stun/transport/script/ability restrictions and authoritative validation.
2. Active explicit command, including route leg and explicit attack authority.
3. Autonomous stance engagement when idle or when current explicit order allows interruption (e.g. Attack Move).
4. Guard anchor return/idle behavior when no higher-priority intent is active.
5. Existing locomotor and weapon controllers translate the chosen intent into movement/firing.

Do not implement stance as an independent controller issuing Move every tick. A single locomotor owner at a time. An explicit command replaces autonomous intent immediately, while a change of stance alone does not replace explicit movement. Attack target authorization distinguishes explicit target from autonomous target and is checked for every weapon fire event.

## 13. Formation and airborne compatibility

- Route commands use the existing group/formation pipeline, not separate per-unit direct movement competing with formation ownership. Keep one reference trajectory and one active formation owner per aircraft.
- Preserve existing airborne formation slots, helicopter-only None mode, fixed-wing synchronized orbit, rendezvous, forward-flight constraints, and destination orbit capture. Never snap or stop fixed-wing aircraft midair. Patrol may transition between legs using the existing flight controller rather than capturing final orbit at every intermediate node if the engine supports fly-through waypoints.
- Preserve stable slots during autonomous combat where supported; otherwise use existing detachment/regroup policy. Keep route ownership and resume progress after engagement.
- Crush/Reverse must filter capabilities, not assume all air/naval/ground units support them. No modifications to formation geometry or unrelated flight dynamics.

## 14. Persistence, authority, performance

- Serialize gameplay stance, queue, route IDs/nodes/loop index, member progress, guard anchors and necessary temporary combat/resume context using existing versioned save/replay/network schema. Never serialize raw pointers. UI drafts are local transient state, not simulation commands.
- Validate ownership, target legality, coordinate bounds, supported commands and route limits on authoritative receiver. Bound route node count using existing limits or named configurable limit. Deterministic ordering for unit selection, target resolution, path/collision events and simultaneous commands. Preserve order replay and save/load behavior.
- Use existing spatial index, target query intervals, nav cache, and command batching. Avoid per-tick allocations, full-map scans, path recalculation without meaningful invalidation, and unbounded queue expansion on patrol.
- Keep gameplay state separate from local keybinding settings. Settings are not replay/simulation input; resulting validated commands are.

## 15. Acceptance tests (minimum)

Implement in the repository's existing test framework. Use mocks/fakes for target queries, locomotion and settings; add integration tests where existing harness supports them.

| ID | Scenario | Expected result |
|---|---|---|
| W01 | Enter plotting, release key, append A/B/C | Mode remains active; no draft movement |
| W02 | Commit open route | A/B/C execute in order once |
| W03 | Click A marker after A/B/C | Close route, repeat A/B/C indefinitely without queue growth |
| W04 | A/B/C/D then close B | A once; B/C/D repeat |
| W05 | Close self or invalid loop | Rejected; draft editable |
| W06 | Cancel draft | Prior orders unchanged |
| W07 | Change selection during draft | No accidental submission to new units |
| W08 | Attack Move engagement on route | Resume same leg after engagement |
| W09 | Dead explicit attack target in prefix | Skip safely; continue route |
| W10 | Stop/replacement during patrol | Route ends and no stale movement resumes |
| W11 | Permanent blocked loop | Bounded retries; no infinite tick loop |
| W12 | Queue reverse/crush leg | Specific order type retained |
| W13 | Deselect committed patrol | Patrol continues |
| S01 | New combat unit | Guard default unless existing override |
| S02 | Aggressive sees hostile structure | Approach/fire when legal |
| S03 | Aggressive enemy retreats then dies | Pursue; no idle anchor return |
| S04 | Guard engages and target dies | Return to original anchor |
| S05 | Guard target exceeds leash | Disengage and return |
| S06 | Guard changes target mid-chase | Anchor remains stable |
| S07 | Hold Ground sees target out of range | No autonomous translation |
| S08 | Hold Ground target in range | Fires legally |
| S09 | Hold Ground explicit move/attack | Executes; holds new idle position |
| S10 | Hold Fire receives damage | No autonomous retaliation |
| S11 | Switch to Hold Fire mid-engagement | Stale auto shots blocked; explicit queue retained |
| S12 | Hold Fire explicit attack | Only commanded target may be attacked; silence afterward |
| S13 | Hold Fire Attack Move | Traverses without automatic firing |
| S14 | Change stance during active route | Route/progress preserved |
| S15 | Fogged/friendly/illegal target | No unauthorized auto acquisition/fire |
| S16 | Aggressive while reverse-moving | No autonomous pursuit interrupts retreat |
| C01 | Eligible crusher contacts crushable hostile | Authoritative crush resolved once |
| C02 | Target is noncrushable/friendly/building | Normal blocking rules preserved |
| C03 | Target moves out of path | No phantom crush |
| C04 | Mixed eligible/ineligible selection | Only eligible units accept command |
| C05 | Finish/cancel Crush Move | Normal navigation restored |
| C06 | Hold Fire + Crush Move | Contact crush works; no auto weapon shots |
| R01 | Reverse capable vehicle, destination behind | Backward translation, front facing away from travel |
| R02 | Destination initially ahead | Turn then reverse; no forward substitute |
| R03 | Curved path | Correct reverse tangent steering; speed cap enforced |
| R04 | Directional armor hit | Uses actual hull orientation |
| R05 | Reverse canceled/replaced | Reverse mode cleared |
| R06 | Unsupported unit | Rejected; prior command retained |
| F01 | Mixed formation on route | Existing formation owner and stable slots maintained |
| F02 | Fixed-wing Hold Ground | Legal loiter/flight; no midair stop |
| F03 | Helicopter None formation | Existing independent position semantics preserved |
| F04 | Formation reverse | Slot geometry retained; consistent hull orientation |
| K01 | Both settings surfaces | All seven rows share action IDs/defaults |
| K02 | Rebind launcher, start game | New binding works in game |
| K03 | Rebind game, reopen launcher | Persisted binding visible |
| K04 | Old config / explicitly unbound | Safe default migration; unbound retained |
| K05 | Alt+D / Alt+G | No bare D/G targeting action also triggered |
| K06 | Chat/focus/repeat | No unintended orders or duplicate toggles |
| K07 | Conflict/reset/cancel | Existing UX respected; no unrelated data loss |
| N01 | Save/load or replay mid-patrol | Stance, route, progress and anchor recovered |
| N02 | Unauthorized or invalid route command | Reject without state mutation |
| N03 | Same deterministic command stream | Equivalent simulation outcomes where engine supports determinism |

## 16. Definition of done

- All seven actions work through actual game input and authoritative command execution, not placeholder buttons.
- Plotting is persistent and integrates patrol closure; no hold modifier required.
- Stances are mutually exclusive; explicit queue and autonomous policy remain separate.
- Both settings surfaces expose, rebind and persist the same actions.
- Existing movement, attack, formation, aircraft and input behavior is regression-tested.
- No duplicate controller, parallel registry or unsupported claim of exact RA3 internals.

## 17. Provenance and design choices

Reference: RA3 PC game manual (controls and stance descriptions): https://manuals.plus/m/98c89e4b3f44f2c8a4cb0ad465aeb4fbe7d795fe8bd2b803b01dfad389b2f3b4

Reference: official strategy guide mirror (planning, closed patrol, reverse and crush movement): https://id.scribd.com/document/813063752/Command-and-Conquer-Red-Alert-3-Official-Game-Guide

This specification is an RA3-inspired implementation contract, not reverse-engineered engine code. Persistent toggle/commit/cancel UX, prefix loops, explicit attack override, mixed selection policy, detailed route/stance precedence, tuning, settings migration and airborne adaptations are proposed engineering choices. Exact original engine constants, target priorities, collision internals and current repository APIs were not available. Prefer existing project semantics where not contradictory to this contract; document deviations explicitly.
