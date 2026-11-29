# Aircraft Formation, Rendezvous, Cruise and Idle Loitering

## Implementation reference for Cursor Composer 2.5 — C++17

### 0. Scope and instructions to the coding agent

Implement an aircraft movement system inspired by the observed behavior of Command & Conquer: Red Alert 3 (RA3): aircraft gather into a formation, wait for slower or distant members, accelerate together toward a destination, and remain in a coordinated orbit while idle. Aircraft must continue flying rather than hovering, stopping, or independently circling in place.

This document specifies a proposed simulation architecture, not reverse-engineered RA3 source code or verified internal game constants. Treat all example values as tunable. The specification concerns movement and coordination, not combat, targeting, ammunition, landing, or refueling.

Before editing code:

1. Inspect the existing movement system, entity/component architecture, group orders, pathfinding, update loop, coordinate conventions, collision avoidance, and rendering.
2. Reuse existing abstractions and math utilities. Use the C++ examples as implementation guidance and adapt them to the repository's engine, C++ standard, and existing types; do not introduce a new framework or replace unrelated movement logic.
3. Identify the current source of truth for position, heading, velocity, orders, and formation membership. Do not create competing position writers.
4. Implement a shared formation controller and an individual fixed-wing flight controller. Keep the mathematical guidance independent of visual effects.
5. Write deterministic tests for the state machine, geometry, feasibility bounds, and movement before or alongside integration. Verify the behavior through simulation/debug rendering, not only compilation.
6. Preserve existing non-aircraft behavior and existing public interfaces wherever practical. If a requirement conflicts with engine constraints, report the conflict and implement the smallest justified adaptation.

The model below uses a 2D horizontal plane with constant altitude. For a 3D engine, map the plane to the engine's horizontal axes and retain the existing altitude controller. All angles are radians unless explicitly labeled degrees. Use a fixed simulation timestep or the existing deterministic physics tick.

---

## 1. Required gameplay behavior

### Idle aircraft

- Aircraft with no active movement order remain in flight and orbit a stable world-space holding center.
- A formation shares one orbit center, direction, phase, and angular speed. Aircraft do NOT run independent orbit timers or independently choose their orbit centers.
- The formation retains its selected shape and stable slot assignments while circling.
- Inner aircraft slow down and outer aircraft speed up as necessary; they do not all use the same linear speed during turns.
- The visual result should be a coherent group continuously moving around the holding point, not a collection of individual aircraft wandering near the same point.

### A move order is issued

- The formation enters a rendezvous/gathering state rather than immediately flying away at full speed.
- Aircraft already assembled remain at a reduced, feasible holding speed and continue following their moving formation slots.
- Distant or trailing aircraft fly faster to intercept their assigned moving slots.
- No assembled member independently commits to the destination before the group is ready or an explicit timeout policy resolves an unavailable member.
- Once the group is ready, depart as one formation, align toward the destination using a feasible turn, and smoothly accelerate to group cruise speed.

### En route

- The formation travels as one coordinated moving reference.
- Each aircraft tracks its assigned slot using position and velocity feedback, within its own speed, acceleration, and turn limits.
- Group cruise speed must be limited by the slowest participating aircraft, with correction headroom so a lagging aircraft can recover.
- Temporary formation error is corrected locally; sustained or large error may trigger a shared regroup state. Avoid oscillating between cruise and regroup.

### At destination

- Transition into a stable orbit centered on the destination (or the existing engine's resolved holding point near it).
- Decelerate and capture the orbit through a continuous, flyable path. Do not require the group to fly through the center before beginning to circle.
- Keep the formation and membership unless a separate order explicitly changes them.
- A stop/cancel movement order means enter a safe holding pattern near the current formation position, not zero the aircraft velocity.

---

## 2. Architecture and ownership

Use the **virtual structure / virtual leader formation model**, not a physical leader-follower chain or Boids as the primary controller.

```text
Player/AI group orders
         |
         v
Formation Controller
  membership, slot assignments, state machine, readiness, destination
         |
         v
Virtual Leader / Reference Trajectory
  position, heading, velocity, speed, angular rate, path, orbit phase
         |
         v
Formation Slot Solver
  local offsets -> world-space position, velocity, tangent, required speed
         |
         v
Individual Aircraft Flight Controllers
  slot interception, speed/heading correction, flight constraints, avoidance
         |
         v
Existing movement/physics integration
```

The virtual leader is a non-rendered, non-physical reference point. It may coincide with a front aircraft's nominal slot, but it must not depend on that aircraft being alive, selected, or perfectly positioned. Individual aircraft never directly move the virtual leader each tick. Otherwise an aircraft falling behind can pull the entire structure into an unstable feedback loop.

A formation can contain one aircraft. A one-member formation uses the same logic with a zero offset. Aircraft not participating in group flight may use the same controller with a singleton formation.

### Suggested C++ data model (adapt to the project)

Examples use C++17, `double` for simulation math, and engine-independent value types. Reuse the engine's existing vector, entity ID, and math utilities instead of duplicating them. The following snippets share these conventions; repository-specific hooks such as `isReady` and `requestTransition` are integration points, not complete standalone functions. `Vec2` is a horizontal-plane vector, not the full 3D aircraft transform.

```cpp
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <unordered_map>
#include <vector>

using SlotId = std::uint32_t;
constexpr double Pi = 3.14159265358979323846;
constexpr double Epsilon = 1e-8;

// Minimal reference math; prefer the repository's vector type.
struct Vec2 {
    double x = 0.0;
    double y = 0.0;

    Vec2 operator+(const Vec2& rhs) const { return {x + rhs.x, y + rhs.y}; }
    Vec2 operator-(const Vec2& rhs) const { return {x - rhs.x, y - rhs.y}; }
    Vec2 operator*(double k) const { return {x * k, y * k}; }
    double length() const { return std::hypot(x, y); }
    double angle() const { return std::atan2(y, x); }
};

inline double degToRad(double degrees) { return degrees * Pi / 180.0; }
inline double wrapAngle(double angle) { return std::remainder(angle, 2.0 * Pi); }
inline Vec2 forward(double heading) { return {std::cos(heading), std::sin(heading)}; }
inline Vec2 left(double heading) { return {-std::sin(heading), std::cos(heading)}; }
inline Vec2 rotate90(const Vec2& v) { return {-v.y, v.x}; }

inline Vec2 clampMagnitude(const Vec2& v, double limit) {
    limit = std::max(0.0, limit);
    const double magnitude = v.length();
    return magnitude > limit && magnitude > 0.0 ? v * (limit / magnitude) : v;
}

enum class FlightState {
    Loiter, Rendezvous, Departure, Cruise, Regroup, Arrival
};

enum class OrbitDirection : int {
    Clockwise = -1,
    CounterClockwise = 1
};

struct FormationSlot {
    SlotId id;
    double forward;
    double left;
};

struct ReferencePose {
    Vec2 position;
    double heading;
    Vec2 velocity;
    double speed;
    double angularVelocity;
};

struct Orbit {
    Vec2 center;
    double radius;
    double phase;
    OrbitDirection direction;
};

struct SlotTarget {
    Vec2 position;
    Vec2 velocity;
    double heading;
    double speed;
};

struct AircraftLimits {
    double minSpeed;
    double maxSpeed;
    double maxAcceleration;
    double maxDeceleration;
    double maxTurnRate;
};

struct AircraftSnapshot {
    SlotId slotId;
    Vec2 position;
    Vec2 velocity;
    double heading;
    double speed;
    AircraftLimits limits;
};

struct FlightCommand {
    double desiredHeading;
    double desiredSpeed;
};
```

The formation stores its member IDs, stable aircraft-to-slot mapping, current state, pending destination, orbit, virtual reference, readiness timers, state entry time, and regroup cooldown. Each aircraft stores its own actual flight pose, speed, heading, limits, assigned slot ID, and readiness status. Use existing ECS/components/classes where applicable.

---

## 3. Formation state machine

```text
LOITER -- move order --> RENDEZVOUS
RENDEZVOUS -- all active members ready --> DEPARTURE
DEPARTURE -- departure path aligned and cruise speed reached --> CRUISE
CRUISE -- sustained formation error --> REGROUP
REGROUP -- active members ready --> DEPARTURE
CRUISE -- arrival approach begins --> ARRIVAL
ARRIVAL -- orbit captured --> LOITER
```

Arrival may also begin directly from DEPARTURE if the destination is nearby. A new move order from any state supersedes the previous destination and re-evaluates readiness and path feasibility. A stop order from any state starts holding-pattern capture. An interrupted transition must start from the current reference pose and velocity, not snap to an initial pose.

| State | Shared reference behavior | Aircraft behavior | Exit condition |
|---|---|---|---|
| LOITER | Follow a continuous circular orbit | Track rotating slots at their individual tangent velocities | New order; geometry becomes infeasible |
| RENDEZVOUS | Hold at reduced feasible speed, usually continue the current orbit or capture a holding orbit | Ready aircraft maintain slots; distant aircraft intercept them | All active aircraft ready for a sustained interval, or explicit timeout resolution |
| DEPARTURE | Follow a continuous exit/intercept path; ramp speed toward cruise | Track moving slots, preserve correction headroom | Route aligned and near cruise speed, or arrival approach begins |
| CRUISE | Follow route at feasible group cruise speed | Track slots with feedforward plus error correction | Arrival approach; sustained formation error; new order |
| REGROUP | Reduce reference speed or enter a feasible orbit when necessary | Recover assigned slots | Readiness sustained; timeout policy |
| ARRIVAL | Decelerate, capture destination orbit | Track slots along entry path | Reference orbit captured, then continue loitering |

State transitions are decided centrally once per simulation tick. Aircraft must not independently set the formation state. A readiness failure during a turn should not trigger regroup immediately. During LOITER, normal slot tracking is sufficient for small errors; persistent large errors can trigger a local holding/recovery policy without needing a destination.

---

## 4. Coordinate conventions and slot transformation

Use the following mathematical convention; adapt signs once if the engine uses clockwise-positive headings, inverted screen Y, or XZ coordinates.

- World horizontal plane: `(x, y)`.
- Heading `psi = 0` points along positive X.
- Positive heading rotates counterclockwise.
- Local slot offset `(f, l)` uses forward distance `f` and left distance `l`.
- Formation heading is the direction of the virtual leader's velocity.

```text
F(psi) = (cos(psi), sin(psi))
L(psi) = (-sin(psi), cos(psi))
r_i    = f_i * F + l_i * L
P_i    = P_ref + r_i
```

Example five-aircraft V/wedge (units are world units):

```text
                  0 (  0,   0)

          1 (-30,+30)   2 (-30,-30)

     3 (-60,+60)             4 (-60,-60)

              Forward direction ^
```

The notation in parentheses is `(forward, left)`, not world XY.

Keep slot IDs and aircraft assignment stable throughout orbiting, turns, and cruise. Do not sort aircraft by current world X/Y, nearest slot, or distance to leader every frame. That creates swapping, crossing paths, and jitter. Assign/reassign on formation creation, explicit shape changes, membership changes, or a deliberate recovery operation. If minimizing assignment cost, do it at those discrete moments and include crossing/heading costs if available.

If the shape needs to change, interpolate offsets over time. For the core implementation, fixed offsets are sufficient; do not continuously resize a formation to conceal guidance errors.

---

## 5. Shared circular loiter trajectory

For orbit center `C`, radius `R > 0`, direction `s ∈ {+1,-1}`, positive reference speed `v`, and fixed timestep `dt`:

```text
omega = s * v / R
phase = wrapAngle(phase + omega * dt)
P_ref = C + R * (cos(phase), sin(phase))
psi   = wrapAngle(phase + s * PI/2)
V_ref = v * F(psi)
```

Use one shared phase accumulator for the entire formation. `omega` is the signed angular velocity of the reference heading as well as its orbit phase during circular flight. The pose must remain continuous when entering the orbit; do not simply set phase to zero or teleport the reference onto a circle.

Given a current position `P`, heading forward unit vector `F`, and desired radius `R`, a circle that is tangent to the current heading can be initialized with:

```text
C = P + s * R * L(psi)
phase = atan2(P.y - C.y, P.x - C.x)
```

This construction is useful for stop orders or holding near the current position. For a commanded destination orbit whose center is fixed, use a capture/entry path instead; arbitrary current poses will not already lie on the desired circle.

The virtual structure rotates with the reference. Aircraft follow offset slots, not a single circle with independently chosen phases. Never implement idle as `speed = 0` or `lookAt(orbitCenter)`; aircraft must fly tangentially around the center.

---

## 6. Moving slot velocity (mandatory for stable turning)

Position tracking alone produces lag and formation distortion. The target velocity must include the velocity induced by rotation of the formation.

Let `J(x, y) = (-y, x)` be the 90-degree counterclockwise rotation operator.

```text
P_i = P_ref + r_i
V_i = V_ref + omega * J(r_i)
slotSpeed_i   = length(V_i)
slotHeading_i = atan2(V_i.y, V_i.x)
```

Equivalent in the reference's local frame:

```text
slotForwardVelocity = v - omega * l_i
slotLeftVelocity    = omega * f_i
V_i = slotForwardVelocity * F + slotLeftVelocity * L
```

### C++ reference implementation of orbit and slot sampling

These pure sampling functions assume valid positive radius/speed and a feasible formation. Use the same functions for actual reference advancement and predicted rendezvous targets. `sampleOrbit` takes a phase offset in seconds at constant speed; if speed varies, sample the planned trajectory or integrate the angular rate instead.

```cpp
ReferencePose sampleOrbit(const Orbit& orbit, double speed, double lookahead = 0.0)
{
    const double sign = static_cast<int>(orbit.direction);
    const double omega = sign * speed / orbit.radius;
    const double phase = wrapAngle(orbit.phase + omega * lookahead);
    const double heading = wrapAngle(phase + sign * Pi / 2.0);
    return {
        orbit.center + forward(phase) * orbit.radius,
        heading,
        forward(heading) * speed,
        speed,
        omega
    };
}

SlotTarget solveSlot(const ReferencePose& ref, const FormationSlot& slot)
{
    const Vec2 offset = forward(ref.heading) * slot.forward
                      + left(ref.heading) * slot.left;
    const Vec2 velocity = ref.velocity + rotate90(offset) * ref.angularVelocity;
    const double speed = velocity.length();
    return {
        ref.position + offset,
        velocity,
        speed > Epsilon ? velocity.angle() : ref.heading,
        speed
    };
}

// Advance the shared phase once per fixed tick, never once per aircraft.
void advanceOrbit(Orbit& orbit, double speed, double dt)
{
    const double omega = static_cast<int>(orbit.direction) * speed / orbit.radius;
    orbit.phase = wrapAngle(orbit.phase + omega * dt);
}
```

This equation applies during circular loitering, arbitrary reference turns, departure, and arrival. On a straight path `omega = 0`, so all fixed slots have the same nominal velocity.

For an orbit, the exact radius of each fixed slot is:

```text
R_i = sqrt((R - s * l_i)^2 + f_i^2)
slotSpeed_i = abs(omega) * R_i
```

For counterclockwise flight, positive left offsets are on the inside. For clockwise flight, negative left offsets are on the inside. A fore/aft offset also changes a slot's exact orbit radius and tangent heading. Do not approximate every slot by `R ± lateralOffset` for a wedge formation.

**Numerical example:** `R = 150`, `v = 60`, counterclockwise orbit, `omega = 0.4 rad/s`:

| Slot `(f,l)` | Exact slot radius | Required speed |
|---|---:|---:|
| `(0,0)` | 150 | 60 |
| `(0,+30)` inner | 120 | 48 |
| `(0,-30)` outer | 180 | 72 |
| `(-60,+30)` rear-inner | 134.16 | 53.67 |

All aircraft share the same angular progression, not the same linear speed. With fore/aft offsets, their exact tangent headings also differ slightly. A physical fixed-wing system cannot maintain perfectly rigid slot geometry and identical aircraft headings through a turn at the same time. Prioritize coherent slot geometry and tangent flight; apply optional cosmetic heading smoothing only within physical/visual tolerances.

If offsets are animated in local space, add `rotate(offsetDerivative, psi)` to `V_i`; do not omit it during shape transitions.

---

## 7. Feasibility: radius, speed, curvature, correction headroom

A formation can only maintain an exact orbit if every slot is flyable by its assigned aircraft. Solve the shared reference limits before generating movement targets.

For a fixed radius and shape, each aircraft imposes a feasible absolute angular-speed interval:

```text
omegaMin_i = aircraft.minSpeed / R_i
omegaMax_i = aircraft.maxSpeed / R_i
omegaMax_i = min(omegaMax_i, aircraft.maxTurnRate)

omegaMin = max(all omegaMin_i)
omegaMax = min(all omegaMax_i)
```

Reserve some speed authority where feasible (e.g. lower bound `minSpeed + minMargin`, upper bound `maxSpeed - catchUpMargin`). These margins are optional preferences, not replacements for hard physical limits. Guard against `R_i` near zero. Choose an angular speed inside the intersection, and compute `v = abs(omega) * R`. The nominal loiter speed ratio is a preference; it must never override feasibility.

### C++ feasibility interval for a steady orbit

Use this hard-limit intersection before selecting the preferred angular speed. The caller must separately evaluate correction margins, bounds, transient acceleration, and speed-dependent turning limits. Reject invalid input before calling; `nullopt` means no feasible steady orbit for the supplied members and radius.

```cpp
struct AssignedSlot {
    FormationSlot slot;
    AircraftLimits limits;
};

struct AngularSpeedInterval {
    double min;
    double max;
};

std::optional<AngularSpeedInterval> orbitSpeedInterval(
    double radius, OrbitDirection direction,
    const std::vector<AssignedSlot>& members)
{
    if (!std::isfinite(radius) || radius <= Epsilon || members.empty())
        return std::nullopt;

    const double sign = static_cast<int>(direction);
    double lower = 0.0;
    double upper = std::numeric_limits<double>::infinity();
    for (const auto& member : members) {
        const auto& slot = member.slot;
        const auto& limits = member.limits;
        const double slotRadius = std::hypot(radius - sign * slot.left, slot.forward);
        if (!std::isfinite(slotRadius) || slotRadius <= Epsilon ||
            !std::isfinite(limits.minSpeed) || !std::isfinite(limits.maxSpeed) ||
            !std::isfinite(limits.maxTurnRate) || limits.minSpeed <= 0.0 ||
            limits.maxSpeed < limits.minSpeed || limits.maxTurnRate <= 0.0)
            return std::nullopt;

        lower = std::max(lower, limits.minSpeed / slotRadius);
        upper = std::min({upper, limits.maxSpeed / slotRadius, limits.maxTurnRate});
        if (lower > upper) return std::nullopt;
    }
    return AngularSpeedInterval{lower, upper};
}
```

For non-orbit turns, curvature `kappa = omega / v` gives a useful common reference bound. Each slot's required speed is:

```text
slotSpeed_i = v * sqrt((1 - kappa*l_i)^2 + (kappa*f_i)^2)
```

Use this relationship to choose feasible speed and curvature. During curvature transitions, a slot's tangent heading rate is not necessarily equal to the reference angular rate. Check predicted slot heading changes, acceleration, and turn-rate demands over the planned transition. Ramping speed and curvature reduces abrupt demands. The steady-orbit interval alone does not guarantee a feasible transient maneuver.

If no feasible interval exists, in order of preference:

1. Try a larger orbit/turn radius, which usually reduces the relative speed difference and turn demand.
2. If allowed, reduce spacing gradually or select a compatible formation shape.
3. If the participating aircraft have fundamentally incompatible speed ranges, use the project's explicit split/unsupported policy. Do not keep silently demanding impossible velocities or orbit forever waiting for impossible readiness.

Respect map/airspace bounds and existing pathfinding when choosing the radius and holding center. If no holding orbit fits the available space, use the engine's valid alternative path or report that the requested constraint set is infeasible.

For straight flight, the hard upper group speed is the minimum of the participating aircraft's maximum speeds. Prefer a speed slightly below that limit (e.g. 90% of the minimum maximum speed) to leave trailing aircraft recovery authority. Also respect the largest minimum flight speed. A group with no feasible common speed needs an explicit fallback; averaging maximum speeds is incorrect.

---

## 8. Rendezvous, interception and synchronized readiness

### Gathering and waiting

The rendezvous state owns the waiting behavior. Keep the shared reference moving at a reduced feasible speed, generally continuing its current orbit. If starting from a scattered collection of aircraft, initialize a reference pose near the group and capture a feasible holding orbit rather than teleporting aircraft. A centroid can be a starting hint, not a continuously updated orbit center.

Aircraft near their slots track normally. Distant aircraft pursue a future position of their assigned slot with available catch-up speed. Because a slot is moving, pursuing only its current position can result in tail chasing and never converging.

Use a bounded lookahead or interception search:

```text
horizon = clamp(distanceToSlot / max(currentSpeed, epsilon),
                minLookahead, maxLookahead)
futureSlot = predictSlot(referenceTrajectory, slot, horizon)
```

For circular loiter, predict `phase + omega*horizon` and recompute the future reference and slot. For a route, sample the actual planned path if available. A more robust intercept solver searches a set of future times for a reachable target under speed/turn limits. Do not use a long straight-line velocity extrapolation for a turning slot.

Near the slot, blend back to local position/velocity tracking. Far from the slot, use feasible intercept steering; if the target is behind, choose a bounded turn/intercept instead of attempting to reverse, hover, or oscillate in place. Interception is not guaranteed when the aircraft lacks speed or maneuvering authority; the feasibility and timeout policies are required.

### Readiness definition

```text
positionError = length(slot.position - aircraft.position)
headingError  = abs(wrapAngle(slot.heading - aircraft.heading))
velocityError = length(slot.velocity - aircraft.velocity)

ready = positionError <= positionTolerance
     && headingError  <= headingTolerance
     && velocityError <= velocityTolerance
```

Compare to the aircraft's actual slot tangent heading and velocity, not necessarily the virtual leader's heading or nominal speed. Use the currently active, eligible member list, not stale or destroyed units.

Maintain a shared `allReadyDuration` timer:

```cpp
// Inside the formation controller; slotTargets is keyed by SlotId.
const bool allReady = !activeMembers.empty() && std::all_of(
    activeMembers.cbegin(), activeMembers.cend(),
    [&](const AircraftSnapshot& member) {
        const auto it = slotTargets.find(member.slotId);
        return it != slotTargets.end() && isReady(member, it->second);
    }
);

allReadyDuration = allReady ? allReadyDuration + dt : 0.0;
if (allReadyDuration >= config.readyDuration) {
    requestTransition(FlightState::Departure);
}
```

Use hysteresis if tracking is noisy: an aircraft enters ready at tight tolerances and loses ready only at slightly wider tolerances. Reset or re-evaluate readiness after material membership, slot, or order changes.

### Timeout and membership policy

- Remove destroyed/ineligible aircraft immediately from the active readiness set.
- Do not block on members assigned to separate orders, landing, or unavailable flight states; use the engine's participation rules.
- If rendezvous exceeds the configured timeout, resolve explicitly. Recommended default: if a nonempty ready subset exists, detach unavailable members into a separate valid holding/rejoin policy and depart with the ready subset. If nobody is ready, remain in a safe hold, retry/replan with a cooldown, and expose the failure reason. If the game requires strict all-member grouping, keep holding and report the block instead.
- Never mark a physically unready member ready just because a timer expired. Never silently drop an aircraft without updating its order/formation ownership.
- A rejoining aircraft must be assigned a slot intentionally; the controller should not reshuffle every other aircraft while in motion.

---

## 9. Individual aircraft flight guidance

Use desired world-space slot velocity as feedforward and position error as feedback. This is the local controller for an aircraft near its slot:

```cpp
FlightCommand trackSlot(
    const AircraftSnapshot& aircraft,
    const SlotTarget& slot,
    double positionGain,
    double maxCorrectionSpeed)
{
    const Vec2 error = slot.position - aircraft.position;
    const Vec2 correction = clampMagnitude(error * positionGain, maxCorrectionSpeed);
    const Vec2 desiredVelocity = slot.velocity + correction;
    const double magnitude = desiredVelocity.length();

    return {
        magnitude > Epsilon ? desiredVelocity.angle() : slot.heading,
        std::clamp(magnitude, aircraft.limits.minSpeed, aircraft.limits.maxSpeed)
    };
}
```

`positionGain` has units of inverse seconds. Limit feedback magnitude so a large position error cannot dominate the nominal trajectory and cause erratic steering. Use interception mode outside a capture distance, then switch or blend to tracking with hysteresis.

Optionally use longitudinal/lateral error in the slot tangent frame for independently tunable speed and steering corrections. If adding derivative/velocity feedback, use a filtered relative velocity error, e.g. `Kd * (slot.velocity - aircraft.velocity)`, with bounded output. Do not blindly increase gains to fix lag caused by impossible reference targets.

Apply speed and turn limits, then integrate using the actual constrained heading and speed:

```cpp
// Run only if this layer owns flight constraint enforcement.
const auto& limits = aircraft.limits;
const double turnError = wrapAngle(command.desiredHeading - aircraft.heading);
const double turn = std::clamp(
    turnError, -limits.maxTurnRate * dt, limits.maxTurnRate * dt);
const double nextHeading = wrapAngle(aircraft.heading + turn);

const double speedDelta = std::clamp(
    command.desiredSpeed - aircraft.speed,
    -limits.maxDeceleration * dt,
     limits.maxAcceleration * dt);
const double nextSpeed = std::clamp(
    aircraft.speed + speedDelta, limits.minSpeed, limits.maxSpeed);

const Vec2 actualVelocity = forward(nextHeading) * nextSpeed;
// Submit to existing movement/physics authority; integrate only once.
```

If turn rate depends on speed, query the existing flight model at the current/next speed rather than assuming a constant maximum. If the engine already applies acceleration and turning, issue desired commands and let that controller enforce constraints; do not integrate a second time.

The visual orientation/bank should be derived from actual heading/turn rate, not used as the movement source of truth.

### Expected correction behavior

| Error | Expected response |
|---|---|
| Behind moving slot | Accelerate using available speed margin |
| Ahead of moving slot | Reduce speed without violating minimum flight speed |
| Lateral displacement | Steer toward feasible interception/tracking direction |
| On outer slot during turn | Higher nominal speed from slot feedforward |
| On inner slot during turn | Lower nominal speed from slot feedforward |
| Near perfect alignment | Match slot tangent velocity, no unnecessary steering |
| Too far from slot | Predict future slot, intercept, then blend into local tracking |

---

## 10. Synchronized departure and cruise

After readiness is sustained, enter DEPARTURE. Do not allow separate members to leave their orbit at different times. The shared reference selects a departure path, and all slots follow that reference.

For a simple circle-to-straight departure, a natural exit occurs when the reference tangent points toward the destination from the current reference position:

```text
targetHeading = atan2(destination.y - P_ref.y,
                      destination.x - P_ref.x)
headingError  = abs(wrapAngle(targetHeading - psi))
```

While waiting for this exit, continue orbiting at a feasible holding speed. When within an exit tolerance, transition to the outbound path while preserving current position, heading, velocity, and preferably smoothing the curvature change. Ramp reference speed toward the feasible group cruise target using reference acceleration limits.

A tangent-only exit is insufficient for every destination: a point inside the current orbit has no forward tangent line from that circle, and a very close destination may require immediate arrival planning. Use a bounded-curvature connecting/intercept path (e.g. arc-line-arc or the engine's steering/path planner) when a tangent exit is unavailable, obstructed, or delayed past a maximum wait. For nearby destinations, connect directly to the arrival orbit instead of forcing a full-speed cruise segment.

Cruise follows the planned route, not independent aircraft waypoints. Use a lookahead/path-following reference and preserve turn feasibility in corners; sharp instantaneous waypoint heading changes break the formation. Avoid switching directly from circular omega to a large opposite angular rate. Keep available speed reserve for feedback and collision recovery.

---

## 11. Regrouping without oscillation

Individual guidance handles ordinary disturbances. A shared regroup is needed only for sustained or severe formation degradation.

Example policies:

```text
enter regroup if any eligible member exceeds regroupEnterDistance
  continuously for regroupEnterDuration

exit regroup if all eligible members satisfy the tighter readiness
  criteria continuously for readyDuration
```

Use separate entry and exit thresholds/timers, a cooldown after departure, and suppress noncritical regroup during short expected turn/capture transients. If an aircraft is in a temporary collision-avoidance maneuver, wait a reasonable grace period before declaring it lost from formation.

In REGROUP, reduce the reference speed within the feasible range while continuing along a valid path, or capture a holding orbit if sustained forward movement prevents rendezvous. Reuse the same interception and readiness logic from RENDEZVOUS. After recovery, return through DEPARTURE to ramp speed back up. Apply the same explicit timeout handling.

---

## 12. Arrival and return to idle orbit

Arrival is orbit capture, not a conventional ground-unit stop.

Plan the destination circle before arrival: choose a feasible radius and direction, resolve obstacles/bounds, and select an entry point with a tangent consistent with the desired circulation. Prefer a bounded-curvature route from the current pose to an orbit tangent.

Begin deceleration early enough to reach the desired entry speed. A minimum straight-line braking distance estimate is:

```text
brakingDistance = max(0, (vCurrent^2 - vOrbit^2) / (2*aDecel))
```

Use the distance along the planned approach, not just distance to the orbit center. Add margin for turn/capture geometry, acceleration limits, and the formation footprint. The formula is a planning lower bound, not a complete turning solution.

Orbit capture is complete when reference radial error, heading error relative to the desired tangent, and speed error are within thresholds. Keep the same reference and slot offsets through the transition. After capture, enter LOITER and maintain phase continuously. Individual members may finish small corrections while the reference continues orbiting.

Never snap the virtual leader to the destination, reset orbit phase to an arbitrary angle, reverse velocity, or instantaneously set all aircraft positions to their slots.

---

## 13. Collision avoidance and lifecycle

Formation slots must have adequate spacing relative to aircraft collision envelopes. Formation control alone does not guarantee collision-free gathering, crossing paths, or recovery from disturbances.

- Use existing local avoidance as a bounded steering/speed adjustment. Prioritize imminent collision avoidance over strict slot tracking.
- If no existing avoidance is present, a minimal predictive separation check can use relative position/velocity and time of closest approach over a short horizon. Avoid deterministic head-on deadlocks with consistent side preference and stable IDs; use engine-specific avoidance if available.
- Do not apply raw Boids cohesion/alignment as the main movement controller. It has no stable slot ownership or guarantee of coherent rotating geometry.
- Temporary avoidance may violate exact slot geometry; recover smoothly afterward. Do not teleport to resolve overlap.
- Destroying a physical aircraft in the nominal leader slot must not destroy or reset the virtual reference. Remove its assignment and retain other stable assignments unless an explicit reformation is chosen.
- On split/merge, establish clear ownership. A member cannot receive guidance from two formations simultaneously. Transfer current pose/velocity without snapping.
- A singleton formation follows the same orbit and order lifecycle. If the last member is removed, dispose of the empty formation and timers.

---

## 14. Fixed update order and implementation outline

Use a consistent tick snapshot for all aircraft so result does not depend on entity iteration order. The group reads actual aircraft poses at the beginning of the tick, compares them to the slot targets for that same reference time, then computes next commands.

```text
fixedUpdate(dt):
  1. Read queued orders and membership changes; snapshot actual poses.
  2. Resolve valid active membership and stable slot ownership.
  3. Compute current reference slot targets at time t.
  4. Evaluate readiness, state timers, regroup and arrival conditions.
  5. Apply at most one normal state transition (orders may override).
  6. Plan feasible reference speed, curvature and path for this tick.
  7. Advance/evaluate shared reference for t+dt, preserving continuity.
  8. Solve next slot positions and rotational feedforward velocities.
  9. Generate all aircraft guidance commands from the common snapshot.
 10. Resolve local collision avoidance consistently across commands.
 11. Apply commands through existing movement/physics integration.
 12. Publish debug state and render interpolated actual poses.
```

If the existing engine expects desired velocity at time `t` rather than a one-tick-ahead target, use that convention consistently. Do not compare actual pose at `t` to future slots for readiness. No aircraft should observe another aircraft's partially updated position within the same coordination step.

Suggested module boundaries (not mandatory filenames):

```text
FormationController    // state machine, membership, readiness, orders
ReferenceTrajectory    // orbit, route, departure, arrival, speed/turn planning
FormationSlotSolver    // pure slot position/velocity/feasibility math
AircraftGuidance       // intercept and local tracking commands
ExistingFlightSystem   // actual movement and constraints
FormationDebug         // optional visual diagnostics
```

---

## 15. Initial configuration (illustrative, not RA3 constants)

```cpp
struct FormationConfig {
    double loiterSpeedRatio = 0.45;       // preferred fraction of group max speed
    double rendezvousSpeedRatio = 0.35;   // constrained by min speeds
    double cruiseSpeedRatio = 0.90;
    double catchUpSpeedRatio = 1.00;
    double preferredOrbitRadius = 150.0; // world units; increase if infeasible
    double formationSpacing = 30.0;

    double positionGain = 0.5;           // 1/s
    double maxCorrectionSpeedRatio = 0.25;
    double positionTolerance = 5.0;
    double velocityTolerance = 3.0;      // world units/s
    double headingTolerance = degToRad(10.0);
    double readyDuration = 0.5;          // seconds continuously ready
    double rendezvousTimeout = 15.0;

    double departureHeadingTolerance = degToRad(15.0);
    double maxDepartureWait = 8.0;       // fallback to planned intercept
    double interceptMinLookahead = 0.25;
    double interceptMaxLookahead = 3.0;
    double interceptEnterDistance = 60.0;
    double interceptExitDistance = 30.0;
    double regroupEnterDistance = 60.0;
    double regroupEnterDuration = 1.5;
    double regroupCooldown = 2.0;
};

const FormationConfig config{};
```

Scale all distance thresholds to aircraft size, game world units, and formation spacing. Scale speed and velocity tolerances to the actual movement model. These example values may be infeasible for a particular aircraft; runtime feasibility constraints override preferred ratios. Use time-based thresholds, not frame counts.

---

## 16. Verification and acceptance tests

Implement pure math tests first, followed by deterministic multi-aircraft simulations and integration tests. Use the project's existing test runner and fixed timestep. Test against actual aircraft positions, velocities, and headings, not only generated slot targets.

| Test | Scenario | Acceptance condition |
|---|---|---|
| Slot transform | Heading 0, PI/2 and arbitrary headings | Correct local-to-world conversion and stable pairwise target distances |
| Angle wrapping | Headings near -PI/+PI | Shortest signed turn, no full-circle discontinuity |
| Orbit geometry | Single member, both directions | Correct radius, tangent heading, speed; continuous phase |
| Rotational feedforward | V formation in both orbit directions | Analytic slot velocities match finite-difference position derivatives within numerical tolerance |
| Speed compensation | R=150, v=60, lateral ±30 | CCW inner 48, leader 60, outer 72; roles reverse in CW |
| Orbit feasibility | Wide formation, low max speed, high min speed | Select feasible speed/radius or report explicit infeasibility; no impossible commands |
| Rendezvous | Three ready members, one distant | Ready group holds; distant aircraft intercepts; no departure before readiness duration |
| Readiness robustness | One member briefly crosses its slot at mismatched velocity | Not ready; sustained readiness timer resets on genuine loss |
| Departure | Group assembled on orbit, distant destination | Shared transition, continuous pose/speed, bounded turn, gradual acceleration |
| Close destination | Destination inside holding circle | Valid connecting/arrival path or explicit infeasibility; no indefinite tangent wait |
| Cruise | Mixed aircraft speed limits | Group speed bounded by slowest member, correction headroom retained where feasible |
| Regroup | Temporarily displace a member; then sustained displacement | Brief disturbance corrected locally; sustained error triggers one regroup; returns to cruise after recovery |
| Arrival | Cruise to destination | Smooth deceleration and orbit capture; no zero speed or teleport; stable orbit center |
| Timeout | One unreachable/unavailable member | Explicit policy resolves ownership; no fake readiness or endless unreported block |
| Membership | Remove nominal front aircraft during orbit | Reference remains continuous; remaining slots stable; no permanent wait |
| New order | Interrupt rendezvous, departure, arrival or cruise | Latest order wins without pose/velocity snap or stale timer |
| Avoidance | Two joining paths cross | Existing avoidance prioritizes separation and recovers formation where feasible |
| Long-run idle | Several complete revolutions | Bounded actual slot error after convergence; no systematic drift, swapping, or oscillation |
| Tick consistency | Different render frame rates, same simulation tick | Same movement outcome within integration tolerance; no frame-rate-dependent timers |

For feasible nominal scenarios, define a quantitative post-settling error tolerance proportional to formation spacing (e.g. actual slot error below 10–20% of spacing). Verify actual speeds never violate hard flight constraints beyond numerical tolerance; verify turn and acceleration limits. Test worst-case slot positions, both orbit directions, angle wrap, singleton, empty group, mixed capabilities, and infeasible geometry.

### Recommended debug overlays

Show orbit center/radius/direction, virtual reference pose, planned exit/entry path, each assigned slot and its velocity arrow, actual aircraft velocity, error line from aircraft to slot, actual vs target speed, formation state, ready member count, readiness timer, and infeasibility/timeout reason. Use stable colors or labels for slot IDs. Avoid shipping debug rendering enabled by default.

---

## 17. Non-negotiable implementation constraints

- One shared reference trajectory per formation, one active formation owner per aircraft.
- Stable slot identities and a common phase during idle loitering.
- Target slot velocity includes rotational feedforward; inner/outer speed compensation is mandatory.
- Group waits for readiness before departing, subject to an explicit timeout/eligibility policy.
- No independent full-speed departure, no per-aircraft idle orbit phase, no hard-coded identical turning speeds.
- No position teleportation, instantaneous heading/speed changes, zero-speed fixed-wing idle, or multiple movement integrators.
- Account for individual minimum/maximum speeds, acceleration, deceleration, turn limits, and correction headroom.
- All state transitions and membership changes have explicit ownership and deterministic behavior.
- Preserve continuity through idle, rendezvous, departure, cruise, regroup and arrival.
- Avoid unnecessary refactors and new dependencies; document unavoidable tradeoffs.

### Definition of done for Composer

The implementation is complete when a group of aircraft can begin scattered, assemble around a common holding orbit, maintain recognizable formation geometry while waiting, depart and accelerate as one group after synchronization, cruise and turn with individual speed compensation, recover from a lagging member, and enter a stable formation orbit at the destination. Verify these behaviors using actual simulation and the repository's tests. Summarize changed files, implementation choices, test results, and any remaining limitations or unimplemented behaviors. Do not claim that a feature is verified merely because it compiles.
