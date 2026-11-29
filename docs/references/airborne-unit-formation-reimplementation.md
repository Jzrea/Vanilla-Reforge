# Reimplement Airborne Unit Formation Behavior

**Target:** Cursor Composer 2.5  
**Language:** C++ (use the repository's existing C++ standard)  
**Companion reference:** [ra3-aircraft-formation-reference-cpp.md](./ra3-aircraft-formation-reference-cpp.md)

## 1. Objective

Reimplement the current Airborne Unit Formation Behavior using the existing C++ codebase and the mathematical and behavioral specification in the companion reference. The intended behavior is inspired by Red Alert 3 aircraft movement; it is not a claim about the proprietary game's internal algorithm.

- Aircraft wait for formation members before accelerating.
- Coordinate formation departure and dynamically adjust individual speeds to maintain geometry.
- Fixed-wing aircraft orbit in synchronized formation when idle.
- Transition smoothly between movement, regrouping, arrival, and idle.
- Helicopters hover and support captured position-based formations.

Treat this task as a reconstruction of current airborne formation behavior, not a sequence of patches to an incorrectly designed movement system. Execute the implementation and verification; do not stop at a plan.

## 2. Existing implementation analysis

Before modifying code, inspect:

- Airborne movement controllers, formation controllers and formation generators.
- Unit selection, group command handling, formation cycling, and serialization.
- Aircraft/helicopter classification and movement capabilities.
- Pathfinding cell dimensions and speed, acceleration, deceleration, and turning constraints.
- Existing idle/orbit behavior and simulation update order.
- Unit destruction, removal, and group membership handling.

Identify conflicting, duplicated, or obsolete formation logic. Reuse existing mathematical utilities, entity systems, movement interfaces, configuration structures, and simulation infrastructure wherever appropriate.

Do not introduce a competing movement controller. Preserve unrelated ground movement, combat, targeting, rendering, and command behavior.

## 3. Airborne unit classification

### Fixed-wing aircraft

- Maintain forward movement while airborne; cannot stop or hover.
- Orbit when idle and while waiting for formation members when necessary.
- Maintain formation geometry during synchronized orbiting.
- Compensate for different orbital radii during turns.
- Do not support `None` formation.

### Helicopters

- Can stop and hover, wait without orbiting, and maintain stationary slots.
- Can accelerate from a stationary state.
- Support all geometric formations and additionally `None`.
- Do not impose fixed-wing minimum speeds or mandatory orbiting.

Use existing unit capabilities and classifications rather than hardcoded unit-name checks.

## 4. Formation types

Preserve the following identifiers, cycling order, and geometry.

| ID | Formation | Slot geometry |
|---:|---|---|
| 0 | Finger-Four | Lead at (0, 0); left wingman (-S, -0.7S); right wingman (+S, -0.7S); outer right (+2S, -1.4S). Extra aircraft trail the lead. Three-ship formations use Vic geometry. |
| 1 | Vic | Lead plus two wingmen at (±S, -0.7S). Extra aircraft stagger wider and further back. |
| 2 | Trail | Single file: (0, -index × S). |
| 3 | Line Abreast | Side-by-side on the X axis. Four-ship uses fixed offsets -1.5W, -0.5W, +0.5W, +1.5W. Other counts are evenly spaced. |
| 4 | Echelon | Diagonal: (index × S, -0.7 × index × S). |
| 5 | Diamond | Vic plus a trailer at (0, -1.4S). Extra aircraft trail the lead. |
| 6 | Wedge | One-sided stack: (0.7S × index, -S × index). |
| 7 | Fluid Four | Combat spread: wingman left-rear, third aircraft abeam right, fourth aircraft further right-rear. Two-ship uses lead and left-rear wingman only. |
| 8 | None | Helicopter-exclusive arrangement derived from actual current unit positions. No predefined geometry. |

Preserve existing geometry for unspecified additional slots and Fluid Four spacing wherever available in the current implementation. Do not substitute conventional real-world layouts for explicitly defined game formations.

### Spacing

- `S = 4 * pathfindingCellSize`
- `W = 2.5 * S`

Calculate world-space distances using existing pathfinding cell dimensions; do not hardcode unrelated distances.

### Coordinate convention

Formation-local X is right (negative X is left); Y is forward (negative Y is behind). Transform local slots using the shared reference heading. Adapt the companion reference's equations to the engine's coordinate system and handedness; do not assume world Y is horizontal forward. The reference's left-positive convention must be converted consistently to this right-positive geometry convention.

## 5. Formation cycling

Fixed-wing:

```text
Finger-Four -> Vic -> Trail -> Line Abreast -> Echelon -> Diamond -> Wedge -> Fluid Four -> Finger-Four
```

Helicopters:

```text
Finger-Four -> Vic -> Trail -> Line Abreast -> Echelon -> Diamond -> Wedge -> Fluid Four -> None -> Finger-Four
```

Support reverse cycling if the current command system provides it.

### Mixed airborne selections

- Exclude `None` from a shared cycle if any fixed-wing aircraft participate.
- Preserve individual flight capabilities. If necessary, maintain separate movement-compatible subformations.
- Do not force helicopters to obey fixed-wing minimum flight speeds or allow fixed-wing aircraft to hover.

Preserve UI, command serialization, and saved formation identifier compatibility. If extending an existing enum, preserve numeric IDs 0–7; append `None` as 8.

## 6. Helicopter None formation

`None` is not independent movement, disabled group movement, random positioning, or convergence toward a single destination. The current spatial arrangement becomes the formation.

### Capture behavior

When switching to `None`:

1. Capture each helicopter's actual current world-space position.
2. Calculate the group anchor from those positions (centroid).
3. Calculate each unit's offset relative to the anchor.
4. Assign stable slots keyed by unit ID.
5. Preserve offsets for subsequent movement.

Conceptual C++:

```cpp
const Vec2 anchor = calculateCentroid(members);
for (const auto& member : members)
{
    FormationSlot slot;
    slot.unitId = member.id;
    slot.offset = member.position - anchor;
    formation.assignSlot(slot);
}
```

### Group movement

Translate the captured arrangement toward the destination:

```cpp
const Vec2 slotTarget = formationReference.position + capturedWorldOffset;
```

For instance, an irregular arrangement of four helicopters remains the same irregular arrangement after translating the anchor. Relative position vectors between members remain unchanged when tracking has settled.

### Required behavior

- Do not generate predefined slots, redistribute units, center individual helicopters around the destination, or reorder members by distance.
- Do not rotate captured world offsets merely because movement direction changes. Preserve the arrangement unless explicit formation rotation exists.
- Do not recapture positions every simulation tick, due to temporary collision avoidance, or merely because a new movement command arrives.
- When idle, hover at assigned positions.
- Capture offsets when entering `None`, creating a new `None` formation, or explicitly rebuilding its membership arrangement.
- When adding/removing members, preserve existing members' intended positions. If the anchor changes, rebase offsets without changing world-space targets.
- Switching to `None` while moving captures actual unit positions, not ideal slots from the previous formation. Do not reset actual velocities or headings.

## 7. Shared formation architecture

Use a shared virtual formation reference as the authoritative group movement source. It is not a physical aircraft.

```cpp
struct FormationReference
{
    Vec2 position;
    Vec2 velocity;
    double heading;
    double angularVelocity;
    double currentSpeed;
    double targetSpeed;
};
```

Integrate the structure with existing repository architecture.

The formation controller manages type, membership, stable slot assignments, shared reference trajectory, destination, group movement state, readiness, speed feasibility, orbit center/radius/direction/phase, and formation transition progress.

Individual airborne units are responsible for actual position/velocity, interception, heading and speed corrections, acceleration/deceleration, turning constraints, local collision avoidance, and movement execution.

A physical lead aircraft may occupy the lead slot but must not be the sole source of formation movement. Destroying/removing the lead must not invalidate the formation.

## 8. Formation movement state machine

Use an explicit state machine equivalent to the following (adapt names to existing conventions):

```cpp
enum class FormationState
{
    Idle,
    Rendezvous,
    Departure,
    Cruise,
    Regroup,
    Arrival
};
```

### Idle

Fixed-wing: maintain synchronized orbit around a shared reference, keep assigned relative slots, remain airborne, and continuously compensate for orbital velocity differences.

Helicopters: maintain stationary assigned slots, decelerate to zero on reaching them, and hover without unnecessary movement or oscillation.

### Rendezvous

Triggered by a move order for an unassembled formation, geometry changes, joining members, or significant formation deviation requiring recovery.

- Assembled fixed-wing aircraft continue orbiting at a feasible holding speed.
- Trailing aircraft intercept their moving slots predictively.
- Assembled helicopters hover or move at reduced speed while others catch up.
- Do not accelerate to full cruise speed while required members are still assembling.

### Departure

Triggered after readiness is established.

Fixed-wing: transition out of holding orbit, align the shared reference with destination, and gradually accelerate while maintaining formation geometry.

Helicopters: accelerate from hover or reduced speed and travel as a coordinated group.

Departure must be continuous; do not reset actual positions, headings, velocities, or orbital phases.

### Cruise

Move the reference toward destination, maintain stable slots, dynamically adjust individual speeds, respect the slowest compatible member's sustained flight capabilities, and reserve speed capacity for correction. Group cruise speed does not imply identical instantaneous member speeds.

### Regroup

Triggered when formation error exceeds the recovery threshold. Reduce reference speed where feasible, allow displaced members to recover assigned slots, preserve ownership, and resume coordinated movement after recovery. Use hysteresis to prevent rapid Cruise/Regroup oscillation.

### Arrival

Fixed-wing: reduce speed before arrival, transition into a feasible orbit around destination, maintain geometry during orbit capture, never stop at the destination.

Helicopters: decelerate toward final slots and settle into stationary hovering without collapsing formation.

## 9. Fixed-wing synchronized orbit behavior

Implement a single shared orbital trajectory for the entire formation. Do not assign independent timers or unrelated centers to individual members.

```text
referencePosition = orbitCenter + orbitRadius * radialDirection
referenceAngularVelocity = signedOrbitSpeed / orbitRadius
```

Reference heading is tangent to the orbit. Advance orbital phase once per simulation update. All aircraft derive target positions and velocities from the same reference sample.

### Slot transformation and velocity

```cpp
const Vec2 worldOffset = rotateLocalOffset(slotOffset, reference.heading);
const Vec2 slotPosition = reference.position + worldOffset;
const Vec2 rotationalVelocity = rotate90(worldOffset) * reference.angularVelocity;
const Vec2 slotVelocity = reference.velocity + rotationalVelocity;
```

Adapt signs to the actual coordinate convention. Derive individual ideal speed and heading from slot velocity, not directly from reference heading/speed.

### Inner and outer aircraft compensation

Outside aircraft generally require higher linear speeds and inside aircraft lower speeds. Longitudinal offsets also contribute to the orbit radius and velocity. Do not approximate compensation solely using lateral wingman offsets. All members share the same angular progression.

### Orbit feasibility

Before selecting radius and angular speed, verify every slot is compatible with its unit's minimum forward speed, maximum sustained speed, maximum turning rate, minimum turning radius, and available acceleration/deceleration during transitions.

If infeasible:

1. Increase orbit radius where possible.
2. Adjust angular speed.
3. Select a feasible holding speed with interception headroom.
4. Apply an explicitly supported formation adaptation or regroup fallback if necessary.

Do not silently command impossible speeds or turns. Refer to the companion C++ document for full slot-radius equations, feasibility intervals, and guidance math.

## 10. Formation readiness and waiting behavior

Use actual simulation state, not commanded or ideal state. A member is ready only when position and velocity errors relative to its assigned moving slot are within tolerances, heading error is within tolerance where meaningful, and the member is operational and participating.

```cpp
const bool formationReady = !members.empty() && std::all_of(
    members.begin(), members.end(),
    [&](const auto& member) { return isMemberReady(member); });
```

Evaluate active participating members only; exclude destroyed, removed, or explicitly detached units. Require continuous readiness for a configurable stabilization duration. Use separate entry/exit thresholds. For hovering helicopters, do not calculate heading readiness from a zero-length velocity vector.

If three aircraft are assembled and a fourth is catching up, the three maintain their shared holding formation while the fourth intercepts its assigned moving slot. Reference remains at a feasible holding speed until readiness is satisfied. Use a configurable timeout with an explicit recovery policy for unreachable members. Do not silently treat missing members as ready.

## 11. Predictive slot interception

Pursue future moving slots rather than blindly chasing instantaneous positions. Predict future slot position using current unit position/velocity, available interception speed, reference trajectory and angular velocity, and estimated interception time.

For straight movement, constant-velocity prediction may suffice. For turning/orbiting references, sample the future reference trajectory and solve the slot at that time. Use bounded prediction horizons. Prioritize interception far from a slot; smoothly transition to precise position/velocity tracking near it. Avoid permanent pursuit oscillation.

## 12. Individual aircraft guidance

Use slot velocity feedforward plus positional error feedback:

```cpp
const Vec2 positionError = slot.position - aircraft.position;
const Vec2 desiredVelocity = slot.velocity + positionError * positionCorrectionGain;
```

Convert to target speed and heading appropriate to the unit's movement model. Apply speed, acceleration, deceleration, and turn constraints, collision avoidance, and numerical stability checks. Fixed-wing aircraft respect minimum forward speed; helicopters support zero speed. Preserve independent helicopter movement direction/body heading if already supported.

Do not directly assign actual position to slot position or actual heading to desired heading when physical constraints apply.

## 13. Formation speed management

Distinguish individual maximum speed, minimum flight speed, holding speed, group cruise speed, catch-up speed, and individual slot target speed.

Group cruise speed reserves correction capacity so aircraft behind can accelerate and aircraft ahead can decelerate. During turns account for rotational slot velocities. Do not merely clamp each unit while the reference continues demanding an infeasible trajectory. Adapt the reference to member capabilities.

## 14. Formation switching

Changing formation must not reset the movement system:

1. Preserve actual positions and velocities.
2. Preserve movement destination.
3. Preserve the shared reference trajectory where feasible.
4. Generate new formation geometry.
5. Calculate deterministic, stable slot assignments.
6. Transition units gradually toward new slots.
7. Reduce reference speed or enter Rendezvous/Regroup when necessary.
8. Resume coordinated movement once the new geometry stabilizes.

While idle, fixed-wing aircraft transition while orbiting; helicopters reposition and hover. During cruise, preserve trajectory continuity and do not restart movement from the original command position. Entering `None` captures actual helicopter positions without first assembling another geometry. Leaving `None` generates new geometric slots and transitions smoothly. Avoid unnecessary slot swapping.

## 15. Membership changes

Handle destruction, removal from formation, new members, independent orders, lead-slot occupant removal, splitting/merging, and changing speed capabilities without invalidating the entire formation.

Maintain stable unit IDs and slot ownership. Rebuild geometry only when required. Apply count-specific rules (including Finger-Four three-ship Vic fallback). Temporary positional deviations must not trigger membership rebuilding. Do not interpret selection changes alone as formation removal unless that is already the command system's intended behavior.

## 16. Collision avoidance

Use secondary correction, not primary formation guidance. Preserve slot ownership, prevent/reduce overlap, allow temporary deviation, return to slots afterward, avoid permanent drift and oscillatory avoidance, and respect flight constraints. Do not use Boids separation/alignment/cohesion as primary formation control.

## 17. Simulation update order

Use a deterministic update order equivalent to:

```text
1. Process pending movement and formation commands.
2. Update formation membership.
3. Snapshot current unit states.
4. Evaluate readiness and state transitions.
5. Resolve reference speed and trajectory feasibility.
6. Advance the shared reference once.
7. Calculate all slot positions and velocities.
8. Calculate individual aircraft guidance.
9. Apply collision avoidance.
10. Apply individual flight constraints.
11. Execute aircraft movement.
12. Publish formation diagnostics.
```

Use the same reference sample for all members. Do not allow entity iteration order to change results. Use time-based movement and corrections. Do not advance the formation reference separately inside member updates.

## 18. Debug visualization and telemetry

Reuse existing debug infrastructure or add optional formation diagnostics for:

- Anchor, virtual reference position, heading, and velocity.
- Orbit center and radius.
- Individual slot positions and velocities.
- Predicted interception targets and actual aircraft positions.
- Position/velocity errors and individual readiness states.
- Formation state, reference speed, and individual target speeds.
- Active movement constraints, rendezvous timeout, and orbit feasibility failures.

Diagnostics must not alter simulation behavior. Make it possible to distinguish geometry/math failures from individual steering failures.

## 19. Prohibited implementations

Do not use:

- Independent aircraft orbits or phase accumulation.
- Physical lead aircraft as sole authoritative movement reference.
- Identical aircraft speeds throughout synchronized turns.
- Instantaneous repositioning, heading changes, or acceleration.
- Fixed-wing hovering or fixed-wing `None`.
- `None` as disabled group movement or continuously recaptured offsets.
- Slot reassignment each tick.
- Departure before readiness without an explicit timeout recovery policy.
- Multiple controllers writing movement for the same unit.
- Unnecessary changes to unrelated systems.
- Hardcoded frame-dependent increments.

Do not retain obsolete formation logic as a competing fallback implementation.

## 20. Acceptance tests

Use existing testing infrastructure and add deterministic simulation tests wherever possible. Validate simulated behavior, not merely compilation.

| Test | Expected behavior |
|---|---|
| Fixed-wing idle | Continuously orbits without stopping. |
| Helicopter idle | Maintains stationary hovering slots. |
| Synchronized orbit | Relative geometry remains bounded across multiple revolutions. |
| Clockwise orbit | Correct positions, headings, velocity compensation. |
| Counterclockwise orbit | Correct mirrored compensation. |
| Inner aircraft | Uses correct lower speed where applicable. |
| Outer aircraft | Uses correct higher speed where applicable. |
| Longitudinal offset | Contributes correctly to slot radius and velocity. |
| Delayed member | Group waits while member intercepts its slot. |
| Coordinated departure | Accelerates after readiness stabilizes. |
| Interception | Trailing member eventually reaches moving slot. |
| Formation cruise | Stable geometry with bounded positional error. |
| Arrival | Fixed-wing transitions smoothly into orbit. |
| Helicopter arrival | Decelerates and hovers at final slots. |
| Formation cycling | Eight geometric modes in correct order. |
| Fixed-wing cycling | None skipped in both supported cycling directions. |
| Helicopter cycling | None available after Fluid Four. |
| Mixed selection | None unavailable when fixed-wing participates. |
| None capture | Actual helicopter positions define stable offsets. |
| None movement | Relative arrangement preserved during translation. |
| None direction change | World offsets not automatically rotated. |
| None repeated orders | Orders do not recapture or distort offsets. |
| None membership change | Existing member targets remain continuous. |
| Finger-Four three-ship | Uses Vic geometry. |
| Line Abreast four-ship | Uses explicitly defined W-based offsets. |
| Fluid Four two-ship | Lead and left-rear wingman only. |
| Formation spacing | S equals four pathfinding cells. |
| Formation switching | Repositions without teleportation or movement resets. |
| Lead destruction | Reference remains valid. |
| Member destruction | Group does not indefinitely wait for destroyed members. |
| Regrouping | Displaced members recover assigned slots. |
| Infeasible orbit | Reference adjusts trajectory or applies explicit fallback. |
| Interrupted movement | New orders preserve movement continuity. |
| Collision recovery | Members return to slots after avoidance. |
| Long-duration simulation | No unacceptable accumulated orbital drift. |
| Update order | Different entity iteration orders produce equivalent results. |
| Variable timestep | Stable within supported timestep bounds. |

Also verify relevant acceptance tests defined in the companion C++ reference.

## 21. Implementation execution

Execute incrementally:

1. Inspect current implementation and identify integration points.
2. Identify obsolete/conflicting movement logic.
3. Preserve formation IDs and geometry.
4. Implement helicopter-exclusive `None`.
5. Establish shared formation reference ownership.
6. Implement stable slot assignment and slot velocity mathematics.
7. Implement individual guidance.
8. Implement synchronized fixed-wing idle orbiting.
9. Implement helicopter stationary formation behavior.
10. Implement rendezvous and readiness synchronization.
11. Implement coordinated departure and cruise.
12. Implement regrouping and arrival.
13. Integrate switching and membership changes.
14. Integrate avoidance and diagnostics.
15. Execute acceptance tests.
16. Remove replaced obsolete behavior.
17. Run regression tests for unaffected systems.

Run relevant tests after each stage; resolve failures before dependent stages. Execute code changes and verification rather than stopping at an implementation plan.

## 22. Specification precedence

Resolve conflicts in this order:

1. Explicit gameplay behavior and geometry in this instruction.
2. Mathematical correctness in the companion C++ reference (adapt coordinate conventions consistently).
3. Existing repository architecture and interfaces.
4. Existing implementation details that do not conflict with required behavior.
5. Configurable defaults for unspecified parameters.

Replace contradictory movement behavior instead of preserving it solely for compatibility. For unspecified geometry, inspect and preserve existing values before introducing new ones. Report any missing prerequisites or unresolved ambiguity rather than concealing them.

## 23. Completion report

Provide a summary of previous implementation problems; files added/modified/removed; resulting architecture and state transitions; fixed-wing/helicopter differences; `None` behavior; mathematical and coordinate decisions; obsolete logic removed; acceptance and regression test results; and remaining limitations or unresolved issues.

The final implementation must behave as a coordinated airborne formation with physically constrained individual members, not as independent aircraft coincidentally moving toward the same destination.

## Design assumptions to verify against repository

- `None` uses ID 8 to preserve IDs 0–7.
- `None` captures world-space offsets once, preserving orientation during translation; explicit rotation may be supported separately.
- Mixed selections exclude `None`; separate compatible subformations may be required.
- Helicopters hover while waiting; fixed-wing aircraft hold in orbit.
- Unspecified extended geometries and Fluid Four dimensions must be recovered from existing code.
- This specification has not been validated against the actual project repository. Adapt class names and APIs to the existing architecture and verify tests there.
