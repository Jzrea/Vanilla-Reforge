# RA3 Orders — C++17 Reference Logic

Companion to `ra3-orders-implementation.md`. These snippets illustrate state, invariants and arbitration. They are not standalone production code: `Engine`, `Unit`, `Vec2`, handles and controller methods represent existing project APIs to be discovered and adapted. Do not paste a parallel simulation into the project.

## 1. Order and stance types

```cpp
enum class Stance : uint8_t {
    Aggressive, Guard, HoldGround, HoldFire
};
enum class OrderKind : uint8_t {
    Move, Attack, AttackMove, CrushMove, ReverseMove
};
enum class TargetAuthority : uint8_t { None, Autonomous, Explicit };
enum class LegResult : uint8_t { Running, Arrived, Invalid, Failed };

struct OrderNode {
    OrderKind kind;
    WorldPosition position; // existing coordinate type
    EntityHandle entity;    // generation-safe; required for Attack
};
struct Route {
    RouteId id;
    std::vector<OrderNode> nodes;
    std::optional<size_t> loopStart;
};
struct RouteProgress {
    RouteId routeId;
    size_t index = 0;
    size_t consecutiveFailures = 0;
};
struct Engagement {
    EntityHandle target;
    TargetAuthority authority;
    // retain engine execution token for an interrupted AttackMove
};
struct CombatPolicyState {
    Stance stance = Stance::Guard;
    std::optional<WorldPosition> guardAnchor;
    std::optional<Engagement> autonomous;
};
```

Share route data by stable ID; keep progress per member or in the existing group controller as appropriate. Never store persistent pointers into mutable vectors or duplicated route nodes per lap.

## 2. Plotting state (client only)

```cpp
struct PlotSession {
    bool active = false;
    std::vector<EntityHandle> capturedSelection;
    std::vector<OrderNode> draft;
    std::optional<OrderKind> armedMove;
};

void onPlotAction(PlotSession& p, Client& c) {
    if (!p.active) {
        auto selected = c.controllableSelection();
        if (selected.empty()) return;
        p = PlotSession{};
        p.active = true;
        p.capturedSelection = std::move(selected);
        c.showPlotPreview(p);
        return;
    }
    if (p.draft.empty()) { c.reportEmptyRoute(); return; }
    if (c.submitValidatedRoute(p.capturedSelection, p.draft, std::nullopt)) {
        p = PlotSession{};
        c.hidePlotPreview();
    }
}

void onPlotClick(PlotSession& p, const Click& click, Client& c) {
    if (!p.active) return;
    if (!p.armedMove) {
        if (auto marker = c.hitTestDraftMarker(click)) {
            if (!c.validMovementLoop(p.draft, *marker)) {
                c.reportInvalidLoop(); return;
            }
            if (c.submitValidatedRoute(p.capturedSelection, p.draft, *marker)) {
                p = PlotSession{};
                c.hidePlotPreview();
            }
            return;
        }
    }
    auto node = c.resolveOrderNode(click, p.armedMove);
    if (!node || !c.validateDraftAppend(p, *node)) return;
    p.draft.push_back(*node);
    p.armedMove.reset(); // one-shot targeting, plotting stays active
    c.showPlotPreview(p);
}

void cancelPlot(PlotSession& p, Client& c) {
    p = PlotSession{};
    c.hidePlotPreview(); // no simulation mutation
}
```

Use real selection and input APIs. On server/authoritative receiver, repeat validation. An asynchronous transport needs existing pending/ack semantics rather than treating transport success as authoritative acceptance. Key-up must not commit. Full chord resolution happens before bare keys, and repeated key-down is ignored for toggles.

## 3. Route validation and progression

```cpp
bool validLoop(const std::vector<OrderNode>& nodes, size_t start) {
    if (start >= nodes.size() || nodes.size() - start < 2) return false;
    bool distinct = false;
    for (size_t i = start; i < nodes.size(); ++i) {
        if (nodes[i].kind == OrderKind::Attack) return false;
        // Use engine position comparison and nav/capability validation too.
        if (!sameNavigablePosition(nodes[i].position, nodes[start].position))
            distinct = true;
    }
    return distinct;
}

enum class Advance { Stay, Next, Finished, Abort };
Advance advanceRoute(const Route& r, RouteProgress& p, LegResult result) {
    if (r.nodes.empty() || p.index >= r.nodes.size()) return Advance::Abort;
    if (result == LegResult::Running) return Advance::Stay;
    if (result == LegResult::Arrived) p.consecutiveFailures = 0;
    else ++p.consecutiveFailures;
    if (r.loopStart && p.index >= *r.loopStart &&
        p.consecutiveFailures >= r.nodes.size() - *r.loopStart)
        return Advance::Abort;
    if (p.index + 1 < r.nodes.size()) { ++p.index; return Advance::Next; }
    if (!r.loopStart) return Advance::Finished;
    p.index = *r.loopStart;
    return Advance::Next;
}
```

Call only after terminal leg result, once per simulation tick; bounded retry/backoff is handled by the existing path controller before reporting failure. Count consecutive failed loop legs separately from prefix failures in production (reset when first entering loop). Route replacement invalidates old execution tokens; ignore stale path callbacks. Do not advance when combat merely interrupts a leg.

## 4. Stance permissions and explicit authority

```cpp
struct Policy {
    bool acquire;
    bool approach;
    bool pursue;
    bool returnToAnchor;
};
constexpr Policy policy(Stance s) {
    switch (s) {
        case Stance::Aggressive: return {true, true, true, false};
        case Stance::Guard:      return {true, true, true, true};
        case Stance::HoldGround: return {true, false, false, false};
        case Stance::HoldFire:   return {false, false, false, false};
    }
    return {false, false, false, false};
}

bool mayFire(const Unit& u, EntityHandle target,
             TargetAuthority authority, const Engine& e) {
    if (!e.isWeaponTargetLegal(u, target)) return false;
    if (authority == TargetAuthority::Explicit)
        return e.activeExplicitAttackAuthorizes(u, target);
    if (authority != TargetAuthority::Autonomous) return false;
    return u.combat.stance != Stance::HoldFire &&
           e.autonomousFireAllowedByCurrentOrder(u, target);
}

void applyStance(Unit& u, Stance next, Engine& e) {
    const auto old = u.combat.stance;
    if (old == next) return;
    u.combat.stance = next;
    if (next == Stance::HoldFire || next == Stance::HoldGround) {
        e.cancelAutonomousTranslation(u); // never cancel explicit locomotion
        e.clearAutonomousTarget(u);
    }
    if (next == Stance::HoldFire) e.cancelPendingAutonomousShots(u);
    if (next == Stance::Guard) e.establishGuardAnchorWhenAppropriate(u);
    else e.clearIdleGuardReturn(u);
    e.revalidateAutonomousEngagement(u);
}
```

Guard's `pursue` permission is subject to anchor/leash and target legality; it is not equivalent to unlimited Aggressive pursuit. Actual weapon fire also checks range, cooldown, ammo and line of fire through existing APIs. Explicit authorization is tied to the currently executing attack command and exact target, not selection or a historical flag.

## 5. Single-owner command arbitration

```cpp
void tickUnitIntent(Unit& u, Engine& e) {
    if (e.applyHigherPriorityRestrictions(u)) return;
    auto order = e.activeExplicitNode(u);
    if (order) {
        switch (order->kind) {
            case OrderKind::Attack:
                e.executeExplicitAttack(u, *order);
                return;
            case OrderKind::Move:
            case OrderKind::ReverseMove:
            case OrderKind::CrushMove:
                e.executeMovement(u, *order);
                e.tryLegalFireWithoutPursuit(u);
                return;
            case OrderKind::AttackMove:
                if (u.combat.stance != Stance::HoldFire &&
                    e.tickPermittedAttackMoveEngagement(u, policy(u.combat.stance)))
                    return; // leg remains active, locomotor has one owner
                e.resumeOrContinueMovement(u, *order);
                return;
        }
    }
    if (u.combat.stance == Stance::HoldFire) {
        e.maintainLegalIdleLocomotion(u); return;
    }
    if (e.tickIdleAutonomousEngagement(u, policy(u.combat.stance))) return;
    if (u.combat.stance == Stance::Guard && e.needsGuardReturn(u)) {
        e.returnToGuardAnchor(u); return;
    }
    e.maintainLegalIdleLocomotion(u);
}
```

Idle target queries use the existing spatial index and scan interval. Hold Ground only considers reachable targets from its position, not positions that require repositioning. Keep an active Guard anchor immutable during idle pursuit/return, and update it only when explicit movement completes or when appropriate on stance entry. `maintainLegalIdleLocomotion` must dispatch to fixed-wing loiter or helicopter hover where applicable. Route completion/leg advancement belongs to the existing execution layer, not target acquisition.

## 6. Crush Move: traversal and contact

```cpp
bool eligibleCrushContact(const Unit& crusher, const Entity& other,
                          const Engine& e) {
    return e.canCrush(crusher, other) && // capability, weight, immunity
           e.isHostile(crusher, other) &&
           e.sameCollisionLayer(crusher, other);
}

bool mayTraverseDynamicObstacle(const Unit& u, const Entity& obstacle,
                                OrderKind kind, const Engine& e) {
    if (kind == OrderKind::CrushMove &&
        eligibleCrushContact(u, obstacle, e)) return true;
    return e.normalDynamicTraversalAllowed(u, obstacle);
}

void onSweptContact(Unit& u, Entity& obstacle, const Contact& contact, Engine& e) {
    // Existing physics/contact system owns deduplication and normal incidental crush.
    if (e.currentMovementKind(u) == OrderKind::CrushMove &&
        contact.isActualContact() && eligibleCrushContact(u, obstacle, e)) {
        e.resolveCrushThroughExistingDamagePipeline(u, obstacle, contact);
    }
}
```

Use the same dynamic policy in pathfinding and local avoidance; static obstacle rules remain unchanged. Restore normal navigation policy when the order exits. Never synthesize damage from planned route intersections. If the engine already handles all physical crushing, use its existing contact event rather than adding a duplicate handler.

## 7. Reverse Move: hull and velocity

```cpp
void steerReverse(Unit& u, const Vec2& pathTangent, float dt, Engine& e) {
    if (!e.supportsReverse(u)) { e.failCurrentOrder(u); return; }
    if (nearZero(pathTangent)) { e.brake(u, dt); return; }
    const Vec2 travel = normalized(pathTangent);
    const auto desiredHull = e.headingFromVector(-travel);
    const auto delta = e.shortestHeadingDelta(u.hullHeading, desiredHull);
    e.steerHullToward(u, desiredHull, dt); // turn-rate limited
    if (absAngle(delta) > e.reverseAlignmentTolerance(u)) {
        e.brake(u, dt); // let the chassis align before backward motion
        return;
    }
    e.driveSignedThrottle(u, -e.reverseThrottleForPath(u, travel), dt);
    // Existing locomotor clamps reverse speed and handles collision/acceleration.
}
```

Use actual engine heading convention, radians/degrees and steering model; tracked and wheeled units may align differently. Do not set world velocity directly if the existing locomotor handles signed throttle. Actual front/rear damage tests reference actual hull orientation, independent of turret heading. Group slot solver uses path tangent for travel reference and reverse hull heading for vehicle orientation, with no unintended mirroring.

## 8. Shared settings descriptor sketch

```cpp
enum class InputBehavior { ToggleMode, ApplyStance, ArmTargeting };
struct ActionDescriptor {
    const char* id;
    const char* label;
    const char* suggestedChord;
    InputBehavior behavior;
};
constexpr ActionDescriptor kOrders[] = {
    {"orders.waypoint_planning", "Waypoint Planning & Patrol", "Ctrl+Z", InputBehavior::ToggleMode},
    {"orders.stance.aggressive", "Aggressive Stance", "Alt+A", InputBehavior::ApplyStance},
    {"orders.stance.guard", "Guard Stance", "Alt+S", InputBehavior::ApplyStance},
    {"orders.stance.hold_ground", "Hold Ground Stance", "Alt+D", InputBehavior::ApplyStance},
    {"orders.stance.hold_fire", "Hold Fire", "Alt+G", InputBehavior::ApplyStance},
    {"orders.crush_move", "Crush Move", "G", InputBehavior::ArmTargeting},
    {"orders.reverse_move", "Reverse Move", "D", InputBehavior::ArmTargeting},
};
```

This is a conceptual registry fragment: extend the existing registry rather than introducing a second registry. If game and launcher cannot share C++ code, use their existing shared schema or generate one manifest from the authoritative registry. Both must preserve explicit unbound values and existing bindings. Use actual action dispatch callbacks and localization metadata, not string comparisons scattered across gameplay code.

## 9. TDD execution sequence

- First add characterization tests for normal move, attack, attack-move, formations and existing bindings.
- Test route draft/commit/cancel and closed-loop progression as pure state transitions; then integration-test input and simulation commands.
- Test each stance with fake visibility, target legality, movement and weapon callbacks. Include stale target and explicit authorization cases.
- Test crush path/local avoidance consistency and actual contact damage; test reverse hull/velocity alignment and directional armor integration.
- Test game/launcher settings round trips, migration, conflicting chords, explicit unbound state and focus isolation.
- Exercise save/load/replay, mixed formations, and aircraft locomotor regression scenarios from the implementation contract. Run existing build/test commands and report actual results.
