#include "systems/WildAISystem.hpp"

#include "Locomotion.hpp"
#include "components/PokemonComponents.hpp"
#include "data/PokemonCatalog.hpp"
#include "data/WildTypes.hpp"
#include "systems/ExperienceAward.hpp"
#include "systems/PokemonCombatUtil.hpp"
#include "systems/WildBehavior.hpp"
#include "systems/WildPhysicsUtil.hpp"

#include <Frigga/ECS/Components/AnimatorComponent.hpp>
#include <Frigga/ECS/Components/RigidBodyComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>

namespace {

    thread_local std::mt19937 rng{std::random_device{}()};

#ifdef WILDAI_DIAG
    // Compile-time diagnostics: state transitions and back-off reasons, never per frame.
    #define WILDAI_DIAG_LOG(...) std::fprintf(stderr, "[wildai] " __VA_ARGS__)
#else
    #define WILDAI_DIAG_LOG(...) ((void)0)
#endif

    /// How long a wild Pokémon stands still after spotting the player (Alert clip plays once).
    constexpr float kAlertSeconds = 0.9f;

    /// Locomotion request gathered during one AI tick. Every path (stop, walk, look) only
    /// fills this; a single Locomotion::Step then limits turn rate / acceleration and applies
    /// the result, so turning and moving never consume the angular limit twice.
    struct LocoCmd {
        bool active = false;
        bool hasVel = false;
        fra::Vec3 vel{};
        bool hasFace = false;
        fra::Vec3 face{};
    };

    void PlayLoco(fr::Registry &registry, const skr::Arc<fg::AnimationController> &animation,
                  fr::Entity entity, WildPokemonAI &ai, std::string_view clip, bool loop = true,
                  float refSpeed = 0.0f) {
        // Reference speed follows the request even when the clip is unchanged (target speed
        // can change within the same cycle); WildLocomotionSystem applies the rate per frame.
        ai.locoRefSpeed = refSpeed;
        if (!animation || clip.empty() || ai.locoClip == clip) {
            return;
        }

        FREYR_TRACE("APP", "WildAI.PlayLoco");
        fr::Entity animator = fr::NullEntity;
        if (ai.animatorEntity >= 0) {
            animator = static_cast<fr::Entity>(ai.animatorEntity);
            if (!registry.HasComponent<fg::AnimatorComponent>(animator)) {
                animator = fr::NullEntity;
                ai.animatorEntity = -1;
            }
        }
        if (animator == fr::NullEntity) {
            FREYR_TRACE("APP", "WildAI.FindAnimator");
            animator = PokemonCombat::FindAnimator(registry, entity);
            ai.animatorEntity =
                    animator != fr::NullEntity ? static_cast<std::int64_t>(animator) : -1;
        }
        if (animator != fr::NullEntity) {
            animation->CrossFade(animator, clip, 0.08f);
            animation->SetLoop(animator, loop);
        }
        ai.locoClip.assign(clip.data(), clip.size());
    }

    /// Immediate stop (KO). Normal stops go through LocoCmd and brake.
    void ZeroPlanar(const skr::Arc<fg::Physics> &physics, fr::Entity entity) {
        FREYR_TRACE("APP", "WildAI.ZeroPlanar");
        PokemonCombat::ZeroPlanarVelocity(physics, entity);
    }

    /// Distance at which a move connects, derived from how the move actually resolves.
    [[nodiscard]] float MoveReach(const MoveDef &def) {
        float reach = def.range;
        if (def.delivery == MoveDelivery::Projectile || def.projectileCount > 0) {
            reach = std::max(reach, def.projectileSpeed * def.projectileLife * 0.6f);
        }
        if (def.lungeDistance > 0.0f) {
            reach = std::max(reach, def.lungeDistance * 0.8f + def.radius);
        }
        return std::max(reach, 0.8f);
    }

    [[nodiscard]] bool NeedsLineOfSight(const MoveDef &def) {
        return def.delivery != MoveDelivery::Melee || def.stopsAtObstacle;
    }

    struct MoveDecision {
        int   execSlot    = -1;   ///< Usable right now (in reach, clear line).
        int   desiredSlot = -1;   ///< Best viable move regardless of position.
        float desiredReach = 1.5f;
        float execReach   = 1.5f;
        bool  desiredRanged = false;
        int   viable      = 0;
        PokemonCombat::MoveReject lastReject = PokemonCombat::MoveReject::None;
    };

    /// Scores every viable move: expected damage, stamina cost, exposure, repetition and a
    /// reproducible jitter so equal options vary between individuals.
    [[nodiscard]] MoveDecision DecideMove(fr::Registry &registry, fr::Entity entity,
                                          const PokemonVitals &vitals, PokemonMoveset &moves,
                                          const PokemonCombatState &combat,
                                          const WildPokemonAI &ai, float dist, float time) {
        MoveDecision out;
        float bestExec = -1.0f;
        float bestDesired = -1.0f;
        int viableSlots = 0;
        for (int slot = 0; slot < 4; ++slot) {
            if ((ai.slotBlockMask >> slot) & 1) {
                continue;
            }
            const auto reject =
                    PokemonCombat::CheckMove(registry, entity, vitals, moves, combat, slot);
            if (reject != PokemonCombat::MoveReject::None) {
                out.lastReject = reject;
                continue;
            }
            ++viableSlots;
        }
        out.viable = viableSlots;
        for (int slot = 0; slot < 4; ++slot) {
            if ((ai.slotBlockMask >> slot) & 1) {
                continue;
            }
            if (PokemonCombat::CheckMove(registry, entity, vitals, moves, combat, slot) !=
                PokemonCombat::MoveReject::None) {
                continue;
            }
            const MoveDef *def = FindMove(PokemonCombat::MoveIdAt(moves, slot));
            const float reach = MoveReach(*def);
            const float power = std::max(def->power, 5.0f);
            const float cost = def->stamina / std::max(vitals.stamina, 1.0f);
            float score = power / (1.0f + 0.6f * std::min(cost, 1.0f));
            if (def->delivery == MoveDelivery::Melee) {
                score *= 0.95f; // closer to the counter-attack
            }
            if (slot == ai.lastSlot && viableSlots > 1) {
                score *= 0.75f;
            }
            if (slot == ai.chosenSlot) {
                score *= 1.15f; // short-lived commitment
            }
            score *= 0.92f + 0.16f * WildBehavior::Unit(static_cast<std::uint64_t>(ai.seed) + slot,
                                                        static_cast<std::uint64_t>(time * 2.0f));

            if (score > bestDesired) {
                bestDesired = score;
                out.desiredSlot = slot;
                out.desiredReach = reach;
                out.desiredRanged = def->delivery != MoveDelivery::Melee && reach > 3.0f;
            }
            const bool inReach = dist <= reach * 0.9f + 0.3f;
            if (inReach && (!NeedsLineOfSight(*def) || ai.losClear) && score > bestExec) {
                bestExec = score;
                out.execSlot = slot;
                out.execReach = reach;
            }
        }
        return out;
    }

} // namespace

WildAISystem::WildAISystem(const skr::Arc<fr::Registry> &registry,
                           const skr::Arc<fg::Physics> &physics,
                           const skr::Arc<fg::AnimationController> &animation,
                           const skr::Arc<fg::NavigationController> &navigation)
    : fr::System(registry), mNavigation(navigation), mPhysics(physics), mAnimation(animation) {
}

void WildAISystem::planRoutes(float deltaTime) {
    FREYR_TRACE("APP", "WildAI.PlanRoutes");
    const bool ready = mNavigation && mNavigation->IsReady();
    if (mNavigation && !ready) {
        // The first bake can run before the static bodies exist; ask again.
        mBakeRetryTimer += deltaTime;
        if (mBakeRetryTimer >= 1.0f) {
            mBakeRetryTimer = 0.0f;
            mNavigation->RequestRebuild();
        }
    }

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, WildPokemonAI &, fg::TransformComponent &transform) {
            WildNav::Route &route = mRoutes[entity];
            route.age += deltaTime;
            if (!ready) {
                route.points.clear();
                route.planned = false;
                return;
            }
            if (!route.wanted) {
                return;
            }
            route.wanted = false;
            if (!WildNav::NeedsPlan(route)) {
                return;
            }
            std::vector<fra::Vec3> points;
            // A goal inside an obstacle can snap to the walkable patch on top of it, so
            // only floor-level points count; try beside the goal before giving up.
            constexpr float kAside = 2.0f;
            const fra::Vec3 offsets[] = {{0.0f, 0.0f, 0.0f},   {kAside, 0.0f, 0.0f},
                                         {-kAside, 0.0f, 0.0f}, {0.0f, 0.0f, kAside},
                                         {0.0f, 0.0f, -kAside}};
            for (const fra::Vec3 &offset : offsets) {
                const fra::Vec3 probe{route.goal.x + offset.x, transform.position.y,
                                      route.goal.z + offset.z};
                fra::Vec3 end{};
                if (mNavigation->FindNearestPoint(probe, end) &&
                    std::abs(end.y - transform.position.y) < 1.0f) {
                    if (!mNavigation->FindPath(transform.position, end, points)) {
                        points.clear();
                    }
                    break;
                }
            }
            WildNav::SetPath(route, std::move(points));
        });
}

void WildAISystem::drainPendingDestroys() {
    FREYR_TRACE("APP", "WildAI.DrainDestroys");
    std::pair<fr::Entity, fr::Entity> knockout;
    while (mPendingKnockouts.try_pop(knockout)) {
        ExperienceAward::OnKnockout(*mRegistry, knockout.first, knockout.second);
    }
    fr::Entity entity = fr::NullEntity;
    while (mPendingDestroy.try_pop(entity)) {
        if (!mRegistry->HasComponent<WildPokemonAI>(entity)) {
            continue;
        }
        WildPhysics::DestroyCharacter(*mRegistry, mPhysics, entity);
        mRegistry->DestroyEntity(entity);
        mRoutes.erase(entity);
    }
}

void WildAISystem::buildSnapshot(float deltaTime, bool hasPlayer, const fra::Vec3 &playerPos) {
    FREYR_TRACE("APP", "WildAI.Snapshot");
    mGrid.Clear();

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, WildPokemonAI &ai, fg::TransformComponent &transform) {
            const fra::Vec3 pos = transform.position;
            mGrid.Add({static_cast<std::uint64_t>(entity), pos, WildBehavior::kBodyRadius});

            if (ai.state == WildAIState::kFainted || !mPhysics) {
                return;
            }

            // Obstacle probes along the last commanded heading (staggered per entity).
            ai.probeTimer -= deltaTime;
            if (ai.probeTimer <= 0.0f) {
                ai.probeTimer = 0.2f + 0.05f * WildBehavior::Unit(static_cast<std::uint64_t>(ai.seed),
                                                               static_cast<std::uint64_t>(mTime * 5.0f));
                fg::QueryFilter filter{};
                filter.ignoreEntity = static_cast<std::uint64_t>(entity);
                const fra::Vec3 dir{ai.cmdDirX, 0.0f, ai.cmdDirZ};
                if (fra::Dot(dir, dir) < 0.25f) {
                    ai.clearF = ai.clearL = ai.clearR = 9.0f;
                } else {
                    const fra::Vec3 origin = pos + fra::Vec3{0.0f, 0.7f, 0.0f};
                    const std::uint64_t ignore =
                            ai.state == WildAIState::kCombat && ai.target >= 0
                                ? static_cast<std::uint64_t>(ai.target)
                                : 0ull;
                    const auto probe = [&](const fra::Vec3 &d) {
                        const auto hit = mPhysics->SphereCast(origin, d, 0.3f, 1.6f, filter);
                        // Hits at ~0 start inside geometry (own body / ground contact): not a blocker.
                        if (!hit.hit || hit.distance < 0.05f ||
                            (ignore != 0 && hit.entityId == ignore)) {
                            return 9.0f;
                        }
                        return hit.distance;
                    };
                    ai.clearF = probe(dir);
                    ai.clearL = probe(WildBehavior::RotateY(dir, -0.785f));
                    ai.clearR = probe(WildBehavior::RotateY(dir, 0.785f));
                }
            }

            // Line of sight to the combat target (decides whether a move is executable).
            if (ai.state == WildAIState::kCombat && ai.target >= 0) {
                const auto target = static_cast<fr::Entity>(ai.target);
                if (mRegistry->HasComponent<fg::TransformComponent>(target)) {
                    fra::Vec3 tpos = pos;
                    mRegistry->TryGetComponents<fg::TransformComponent>(
                        target, [&](fg::TransformComponent &t) { tpos = t.position; });
                    const fra::Vec3 from = pos + fra::Vec3{0.0f, 0.6f, 0.0f};
                    const fra::Vec3 to = tpos + fra::Vec3{0.0f, 0.6f, 0.0f};
                    const float len = fra::Length(to - from);
                    if (len > 0.3f) {
                        fg::QueryFilter filter{};
                        filter.ignoreEntity = static_cast<std::uint64_t>(entity);
                        const auto hit = mPhysics->Raycast(from, (to - from) / len, len, filter);
                        ai.losClear = !hit.hit || hit.entityId == static_cast<std::uint64_t>(target);
                    } else {
                        ai.losClear = true;
                    }
                }
            }
        });

    if (hasPlayer && mPlayer != fr::NullEntity) {
        mGrid.Add({static_cast<std::uint64_t>(mPlayer), playerPos, WildBehavior::kBodyRadius});
    }
    mGrid.Build();

}

void WildAISystem::Update(float deltaTime) {
    FREYR_TRACE("APP", "WildAI.Update");
    if (deltaTime <= 0.0f) {
        return;
    }
    mTime += deltaTime;

    {
        FREYR_TRACE("APP", "WildAI.SnapshotPlayer");
        if (mPlayer == fr::NullEntity || !mRegistry->HasComponent<PlayerTag>(mPlayer)) {
            const auto player = mRegistry->CreateQuery()->First<PlayerTag>();
            mPlayer = player.has_value() ? player.value() : fr::NullEntity;
        }
    }

    fra::Vec3 playerPos{};
    bool playerAlive = false;
    if (mPlayer != fr::NullEntity &&
        mRegistry->HasComponent<PokemonVitals>(mPlayer) &&
        mRegistry->HasComponent<fg::TransformComponent>(mPlayer)) {
        mRegistry->TryGetComponents<fg::TransformComponent>(
            mPlayer, [&](fg::TransformComponent &t) { playerPos = t.position; });
        mRegistry->TryGetComponents<PokemonVitals>(
            mPlayer, [&](PokemonVitals &vitals) { playerAlive = !vitals.knockedOut; });
    } else {
        mPlayer = fr::NullEntity;
    }

    const bool hasPlayer = playerAlive && mPlayer != fr::NullEntity;
    buildSnapshot(deltaTime, mPlayer != fr::NullEntity, playerPos);
    planRoutes(deltaTime);

    using WildBehavior::Flat;
    using WildBehavior::SafeNormalize;

    mRegistry->CreateMutation()
            ->WithLabel("WildAI")
            .EachAsync(
                [&, deltaTime, hasPlayer, playerPos](fr::Entity entity, WildPokemonAI &ai, PokemonVitals &vitals, PokemonMoveset &moves,
                    PokemonCombatState &combat, PokemonStatus &status, fg::RigidBodyComponent &rb,
                    fg::TransformComponent &transform) {
                    const fra::Vec3 &pos = transform.position;
                    const float dt = deltaTime;
                    const auto selfId = static_cast<std::uint64_t>(entity);

                    LocoCmd cmd;
                    const auto faceFlat = [&](const fra::Vec3 &dir) {
                        if (fra::Dot(dir, dir) < 1e-6f) {
                            return;
                        }
                        cmd.active = true;
                        cmd.hasFace = true;
                        cmd.face = fra::Vec3{dir.x, 0.0f, dir.z};
                    };
                    const auto moveFlat = [&](const fra::Vec3 &vel, const fra::Vec3 *face) {
                        cmd.active = true;
                        cmd.hasVel = true;
                        cmd.vel = fra::Vec3{vel.x, 0.0f, vel.z};
                        if (face != nullptr) {
                            faceFlat(*face);
                        }
                    };
                    const auto haltPlanar = [&]() {
                        cmd.active = true;
                        cmd.hasVel = true;
                        cmd.vel = fra::Vec3{};
                    };
                    // Drop stale commands when something else (KO, knockback, combat) owned
                    // the body; the next drive re-seeds from the real pose.
                    const auto releaseControl = [&]() {
                        ai.locoInit = false;
                        ai.cmdActive = false;
                    };

                    // Publishes the tick's command when it ends (any return path). The per-frame
                    // WildLocomotionSystem integrates it, so 10 Hz decisions give smooth motion.
                    const auto applyLoco = [&]() {
                        if (!cmd.active) {
                            return;
                        }
                        ai.cmdActive = true;
                        ai.cmdHasVel = cmd.hasVel;
                        ai.cmdVelX = cmd.vel.x;
                        ai.cmdVelZ = cmd.vel.z;
                        ai.cmdHasFace = cmd.hasFace;
                        ai.cmdFaceX = cmd.face.x;
                        ai.cmdFaceZ = cmd.face.z;
                    };
                    struct TickEnd {
                        decltype(applyLoco) &fn;
                        ~TickEnd() { fn(); }
                    } tickEnd{applyLoco};

                    const auto setState = [&](std::int64_t next, const char *reason) {
                        if (ai.state == next) {
                            return;
                        }
                        WILDAI_DIAG_LOG("entity %llu state %lld -> %lld (%s)\n",
                                        static_cast<unsigned long long>(selfId),
                                        static_cast<long long>(ai.state),
                                        static_cast<long long>(next), reason);
                        (void)reason;
                        ai.state = next;
                        ai.holding = false;
                        ai.hasDest = false;
                        ai.loseTimer = 0.0f;
                        ai.safeTimer = 0.0f;
                        ai.progressTimer = 0.0f;
                        ai.progressExpected = 0.0f;
                        ai.stuckCount = 0;
                        ai.noMoveTime = 0.0f;
                        ai.decisionTimer = 0.0f;
                    };

                    const auto stopMoving = [&](ClipRole clip) {
                        ai.cmdDirX = ai.cmdDirZ = 0.0f;
                        ai.progressTimer = 0.0f;
                        ai.progressExpected = 0.0f;
                        PlayLoco(*mRegistry, mAnimation, entity, ai,
                                 PokemonCombat::ClipOf(*mRegistry, entity, clip));
                        haltPlanar();
                    };

                    // One locomotion path for wander, flee, return and combat: steering around
                    // scenery and neighbours, braking on arrival, and a progress watchdog.
                    // Returns true once within `arrive` of the destination.
                    const auto locomote = [&](const fra::Vec3 &dest, float speed, ClipRole clip,
                                              std::uint64_t ignoreId, const fra::Vec3 *face,
                                              float arrive, bool brake = true) -> bool {
                        WildNav::Heading heading{dest, dest, fra::Length(Flat(dest - pos))};
                        if (const auto route = mRoutes.find(entity); route != mRoutes.end()) {
                            heading = WildNav::Follow(route->second, pos, dest);
                        }
                        const fra::Vec3 to = Flat(heading.waypoint - pos);
                        const float dist = heading.remaining;
                        // Finite goals stop with hysteresis (resume radius > stop radius);
                        // directional goals (flee) keep the plain threshold.
                        ai.holding = brake ? WildBehavior::UpdateHolding(ai.holding, dist, arrive)
                                           : dist <= arrive;
                        if (ai.holding) {
                            stopMoving(ClipRole::Idle);
                            return true;
                        }
                        const fra::Vec3 desired =
                                SafeNormalize(to, SafeNormalize(Flat(dest - pos),
                                                                fra::Vec3{0.0f, 0.0f, 1.0f}));
                        const fra::Vec3 perp{-desired.z, 0.0f, desired.x};

                        if (ai.backoffTimer > 0.0f) {
                            // Step back/aside, then re-plan with the opposite side preferred.
                            ai.backoffTimer -= dt;
                            const fra::Vec3 dir =
                                    SafeNormalize(desired * -0.5f + perp * ai.sideSign * 0.9f, desired);
                            ai.cmdDirX = dir.x;
                            ai.cmdDirZ = dir.z;
                            ai.progressTimer = 0.0f;
                            ai.progressExpected = 0.0f;
                            PlayLoco(*mRegistry, mAnimation, entity, ai,
                                     PokemonCombat::ClipOf(*mRegistry, entity, ClipRole::Walk),
                                     true, ai.moveSpeed);
                            moveFlat(dir * (speed * 0.5f), face);
                            return false;
                        }

                        WildBehavior::SteerInput in;
                        in.pos = pos;
                        in.desired = desired;
                        in.selfId = selfId;
                        in.ignoreId = ignoreId;
                        in.clearForward = ai.clearF;
                        in.clearLeft = ai.clearL;
                        in.clearRight = ai.clearR;
                        in.sideSign = ai.sideSign;
                        in.distToGoal = dist;
                        in.selfRadius = WildPhysics::kRadius;
                        in.extraMargin = ai.personalMargin;
                        in.finiteGoal = brake;
                        in.arriveRadius = arrive;
                        in.speed = speed;
                        in.brakeDecel = Locomotion::Settings{}.brakeDecel * ai.profBrake;
                        in.stepSeconds = dt;
                        in.lookAhead = WildBehavior::LookAhead(
                                std::min(speed, std::max(ai.locoCmdSpeed, 0.5f)), in.brakeDecel,
                                WildPhysics::kRadius, 0.25f);
                        const WildBehavior::SteerOutput out = WildBehavior::Steer(in, mGrid);

                        const float moveSpeed = speed * out.speedScale;
                        ai.cmdDirX = out.dir.x;
                        ai.cmdDirZ = out.dir.z;

                        // Progress window: deliberate waiting (yielding / braking) is excluded.
                        if (out.speedScale >= 0.5f && !out.yielding) {
                            if (ai.progressTimer <= 0.0f) {
                                ai.progressX = pos.x;
                                ai.progressZ = pos.z;
                                ai.progressExpected = 0.0f;
                            }
                            ai.progressTimer += dt;
                            // Expected progress follows the commanded speed after turn/accel limits (not measured).
                            ai.progressExpected += std::min(moveSpeed, ai.locoCmdSpeed) * dt;
                            if (ai.progressTimer >= WildBehavior::kProgressWindow) {
                                const float moved = std::sqrt((pos.x - ai.progressX) * (pos.x - ai.progressX) +
                                                              (pos.z - ai.progressZ) * (pos.z - ai.progressZ));
                                if (WildBehavior::IsStuck(moved, ai.progressExpected)) {
                                    ++ai.stuckCount;
                                    WILDAI_DIAG_LOG("entity %llu stuck #%lld moved %.2f expected %.2f\n",
                                                    static_cast<unsigned long long>(selfId),
                                                    static_cast<long long>(ai.stuckCount), moved,
                                                    ai.progressExpected);
                                    ai.backoffTimer = 0.45f;
                                    ai.sideSign = -ai.sideSign;
                                } else {
                                    ai.stuckCount = 0;
                                }
                                ai.progressTimer = 0.0f;
                            }
                        } else {
                            ai.progressTimer = 0.0f;
                        }

                        // Walk is authored for moveSpeed and Run for 1.85x that (the AI's own
                        // run multiplier), so a cycle plays at ~1x at its nominal speed.
                        const float ref = clip == ClipRole::Walk  ? ai.moveSpeed
                                          : clip == ClipRole::Run ? ai.moveSpeed * 1.85f
                                                                  : 0.0f;
                        PlayLoco(*mRegistry, mAnimation, entity, ai,
                                 PokemonCombat::ClipOf(*mRegistry, entity, clip), true, ref);
                        moveFlat(out.dir * moveSpeed, face);
                        return false;
                    };

                    // --- Fainted -------------------------------------------------------------
                    if (ai.state == WildAIState::kFainted || vitals.knockedOut) {
                        FREYR_TRACE("APP", "WildAI.Fainted");
                        if (ai.state != WildAIState::kFainted) {
                            ai.state = WildAIState::kFainted;
                            float delay = 30.0f;
                            if (ai.spawnArea >= 0 &&
                                mRegistry->HasComponent<WildSpawnArea>(
                                    static_cast<fr::Entity>(ai.spawnArea))) {
                                mRegistry->TryGetComponents<WildSpawnArea>(
                                    static_cast<fr::Entity>(ai.spawnArea), [&](WildSpawnArea &area) {
                                        delay = std::max(0.5f, area.faintRespawnDelay);
                                    });
                            }
                            ai.faintTimer = delay;
                            if (ai.expCredit >= 0) {
                                mPendingKnockouts.emplace(entity, static_cast<fr::Entity>(ai.expCredit));
                                ai.expCredit = -1;
                            }
                            PokemonCombat::PlayKoAnim(*mRegistry, mAnimation, entity);
                            ZeroPlanar(mPhysics, entity);
                            releaseControl();
                            combat.phase = PokemonCombat::kPhaseIdle;
                            combat.activeMove.clear();
                        }

                        ai.faintTimer -= deltaTime;
                        ZeroPlanar(mPhysics, entity);
                        if (ai.faintTimer <= 0.0f) {
                            mPendingDestroy.emplace(entity);
                        }
                        return;
                    }

                    if (status.stunTimer > 0.0f) {
                        // Let physics knockback resolve — do not zero velocity or steer.
                        releaseControl();
                        ai.locoClip.clear();
                        ai.progressTimer = 0.0f;
                        return;
                    }

                    if (combat.phase != PokemonCombat::kPhaseIdle) {
                        // Fight anim owns the animator while a move is resolving.
                        releaseControl();
                        ai.locoClip.clear();
                        ai.progressTimer = 0.0f;
                        return;
                    }

                    // Sanitize timers that gate behaviour.
                    ai.slotBlockTimer -= dt;
                    if (ai.slotBlockTimer <= 0.0f) {
                        ai.slotBlockMask = 0;
                    }
                    ai.safeTimer = std::max(ai.safeTimer, 0.0f);

                    const fra::Vec3 toPlayer =
                            hasPlayer ? fra::Vec3{playerPos.x - pos.x, 0.0f, playerPos.z - pos.z}
                                      : fra::Vec3{};
                    const float distPlayer = hasPlayer ? fra::Length(toPlayer) : 1e9f;
                    const fra::Vec3 home{ai.homeX, pos.y, ai.homeZ};
                    const float homeDist = fra::Length(Flat(pos - home));

                    // --- Threat events: damage ------------------------------------------------
                    if (ai.lastAttacker >= 0) {
                        const auto attacker = static_cast<fr::Entity>(ai.lastAttacker);
                        bool valid = mRegistry->HasComponent<PokemonVitals>(attacker) &&
                                     mRegistry->HasComponent<fg::TransformComponent>(attacker);
                        if (valid) {
                            mRegistry->TryGetComponents<PokemonVitals>(
                                attacker, [&](PokemonVitals &v) { valid = !v.knockedOut; });
                        }
                        if (valid) {
                            const WildBehavior::Reaction r = WildBehavior::OnDamage(ai.personality);
                            if (r.change) {
                                setState(r.state, "damage");
                                ai.target = ai.lastAttacker;
                                ai.reengageLocked = false;
                            }
                        }
                        // An invalid attacker is simply dropped; nothing picks the player instead.
                        ai.lastAttacker = -1;
                    }

                    // --- Threat events: challenge ---------------------------------------------
                    if (ai.challenger >= 0) {
                        const auto challenger = static_cast<fr::Entity>(ai.challenger);
                        bool valid = mRegistry->HasComponent<PokemonVitals>(challenger) &&
                                     mRegistry->HasComponent<fg::TransformComponent>(challenger);
                        if (valid) {
                            mRegistry->TryGetComponents<PokemonVitals>(
                                challenger, [&](PokemonVitals &v) { valid = !v.knockedOut; });
                        }
                        if (valid) {
                            setState(WildAIState::kCombat, "challenge");
                            ai.target = ai.challenger;
                            ai.reengageLocked = false;
                            ai.alertTimer = 0.0f;
                        }
                        ai.challenger = -1;
                    }

                    // --- Threat events: proximity ---------------------------------------------
                    if (ai.state == WildAIState::kPassive && hasPlayer && !ai.reengageLocked &&
                        distPlayer <= ai.alertRadius) {
                        const WildBehavior::Reaction r = WildBehavior::OnProximity(ai.personality);
                        if (r.change) {
                            setState(r.state, "proximity");
                            ai.target = static_cast<std::int64_t>(mPlayer);
                            if (r.alert) {
                                ai.alertTimer = kAlertSeconds;
                            }
                        }
                    }

                    // Spot reaction: stand still while the Alert clip plays once.
                    if (ai.alertTimer > 0.0f) {
                        ai.alertTimer -= dt;
                        if (toPlayer.x != 0.0f || toPlayer.z != 0.0f) {
                            faceFlat(toPlayer);
                        }
                        PlayLoco(*mRegistry, mAnimation, entity, ai,
                                 PokemonCombat::ClipOf(*mRegistry, entity, ClipRole::Alert), false);
                        haltPlanar();
                        return;
                    }

                    // --- Fleeing --------------------------------------------------------------
                    if (ai.state == WildAIState::kFleeing) {
                        FREYR_TRACE("APP", "WildAI.Flee");
                        const auto threat = static_cast<fr::Entity>(ai.target);
                        fra::Vec3 threatPos = pos;
                        bool threatValid = ai.target >= 0 &&
                                           mRegistry->HasComponent<fg::TransformComponent>(threat) &&
                                           mRegistry->HasComponent<PokemonVitals>(threat);
                        if (threatValid) {
                            mRegistry->TryGetComponents<fg::TransformComponent>(
                                threat, [&](fg::TransformComponent &t) { threatPos = t.position; });
                            mRegistry->TryGetComponents<PokemonVitals>(
                                threat, [&](PokemonVitals &v) { threatValid = !v.knockedOut; });
                        }
                        if (!threatValid) {
                            ai.target = -1;
                            setState(WildAIState::kReturning, "threat-gone");
                            stopMoving(ClipRole::Idle);
                            return;
                        }

                        const fra::Vec3 toThreat = Flat(threatPos - pos);
                        const float distThreat = fra::Length(toThreat);
                        const fra::Vec3 away = SafeNormalize(-toThreat, fra::Vec3{0.0f, 0.0f, 1.0f});

                        bool hasShelter = false;
                        fra::Vec3 shelterPos{};
                        float shelterR = 2.0f;
                        if (ai.spawnArea >= 0) {
                            const auto spawn = static_cast<fr::Entity>(ai.spawnArea);
                            if (mRegistry->HasComponent<WildSpawnArea>(spawn)) {
                                mRegistry->TryGetComponents<WildSpawnArea>(
                                    spawn, [&](WildSpawnArea &area) {
                                        const fr::Entity escape = area.escapeArea.id;
                                        if (escape == fr::NullEntity ||
                                            !mRegistry->HasComponent<WildEscapeArea>(escape) ||
                                            !mRegistry->HasComponent<fg::TransformComponent>(escape)) {
                                            return;
                                        }
                                        hasShelter = true;
                                        mRegistry->TryGetComponents<fg::TransformComponent>(
                                            escape, [&](fg::TransformComponent &t) {
                                                shelterPos = t.position;
                                            });
                                        mRegistry->TryGetComponents<WildEscapeArea>(
                                            escape, [&](WildEscapeArea &esc) { shelterR = esc.radius; });
                                    });
                            }
                        }

                        if (hasShelter) {
                            const fra::Vec3 toShelter = Flat(shelterPos - pos);
                            const float distShelter = fra::Length(toShelter);
                            if (distShelter <= shelterR) {
                                mPendingDestroy.emplace(entity);
                                return;
                            }
                            // The first stretch must not run into the threat.
                            const bool blocked =
                                    fra::Dot(SafeNormalize(toShelter), SafeNormalize(toThreat)) > 0.5f &&
                                    distThreat < distShelter;
                            if (!blocked) {
                                // Spread arrivals around the shelter instead of one point.
                                const float a = WildBehavior::Unit(static_cast<std::uint64_t>(ai.seed), 77) * 6.2831853f;
                                const fra::Vec3 spot = shelterPos + fra::Vec3{std::cos(a), 0.0f, std::sin(a)} *
                                                                           (shelterR * 0.5f);
                                locomote(spot, ai.moveSpeed * 1.85f, ClipRole::Run, 0, nullptr, 0.3f, false);
                                return;
                            }
                        }

                        // No (usable) shelter: get distance, then wait and re-evaluate.
                        const float safeDist = ai.alertRadius * WildBehavior::kExitAlertFactor;
                        if (distThreat >= safeDist) {
                            stopMoving(ClipRole::Idle);
                            faceFlat(toThreat);
                            ai.safeTimer += dt;
                            if (ai.safeTimer >= WildBehavior::SafeWaitSeconds(ai.personality)) {
                                ai.target = -1;
                                setState(WildAIState::kReturning, "safe");
                            }
                            return;
                        }
                        ai.safeTimer = 0.0f;
                        fra::Vec3 dest = pos + away * 4.0f;
                        const fra::Vec3 fromHome = Flat(dest - home);
                        const float maxFromHome = ai.spawnRadius + ai.alertRadius;
                        if (fra::Length(fromHome) > maxFromHome) {
                            // Slide along the leash circle rather than into the wall of it.
                            const fra::Vec3 tangent{-fromHome.z, 0.0f, fromHome.x};
                            const float side = ai.sideSign;
                            dest = home + SafeNormalize(fromHome) * maxFromHome + SafeNormalize(tangent) * side * 2.0f;
                        }
                        locomote(dest, ai.moveSpeed * 1.85f, ClipRole::Run, 0, nullptr, 0.2f, false);
                        return;
                    }

                    // --- Returning ------------------------------------------------------------
                    if (ai.state == WildAIState::kReturning) {
                        ai.reengageLocked = true;
                        const float arrive = ai.spawnRadius * 0.7f;
                        if (homeDist <= arrive) {
                            ai.reengageLocked = false;
                            ai.target = -1;
                            setState(WildAIState::kPassive, "back-in-territory");
                            stopMoving(ClipRole::Idle);
                            return;
                        }
                        if (ai.stuckCount >= 4) {
                            // Cannot get home: give up the lock rather than stand forever.
                            ai.reengageLocked = false;
                            setState(WildAIState::kPassive, "return-blocked");
                            return;
                        }
                        locomote(home, ai.moveSpeed * 1.2f, ClipRole::Walk, 0, nullptr, arrive);
                        return;
                    }

                    // --- Combat ---------------------------------------------------------------
                    if (ai.state == WildAIState::kCombat) {
                        FREYR_TRACE("APP", "WildAI.Combat");
                        const auto target = static_cast<fr::Entity>(ai.target);
                        bool targetOk = ai.target >= 0 &&
                                        mRegistry->HasComponent<PokemonVitals>(target) &&
                                        mRegistry->HasComponent<fg::TransformComponent>(target);
                        if (targetOk) {
                            mRegistry->TryGetComponents<PokemonVitals>(
                                target, [&](PokemonVitals &tv) { targetOk = !tv.knockedOut; });
                        }
                        if (!targetOk) {
                            // Removed or knocked out: lose the target, never swap to the player.
                            ai.target = -1;
                            setState(WildAIState::kReturning, "target-invalid");
                            stopMoving(ClipRole::Idle);
                            return;
                        }

                        fra::Vec3 tpos = pos;
                        mRegistry->TryGetComponents<fg::TransformComponent>(
                            target, [&](fg::TransformComponent &t) { tpos = t.position; });
                        fra::Vec3 toT = Flat(tpos - pos);
                        const float dist = fra::Length(toT);
                        toT = SafeNormalize(toT, fra::Vec3{0.0f, 0.0f, 1.0f});

                        // Territory leash and contact loss (with hysteresis).
                        const float leash = ai.spawnRadius +
                                            ai.alertRadius * WildBehavior::LeashAlertFactor(ai.personality);
                        const float targetHome = fra::Length(Flat(tpos - home));
                        if (targetHome > leash || homeDist > leash + 2.0f) {
                            ai.target = -1;
                            setState(WildAIState::kReturning, "leash");
                            return;
                        }
                        if (dist > ai.alertRadius * WildBehavior::kChaseAlertFactor) {
                            ai.loseTimer += dt;
                            if (ai.loseTimer >= WildBehavior::LoseContactSeconds(ai.personality)) {
                                ai.target = -1;
                                setState(WildAIState::kReturning, "lost-contact");
                                return;
                            }
                        } else {
                            ai.loseTimer = 0.0f;
                        }

                        const auto targetId = static_cast<std::uint64_t>(target);
                        if (combat.busyTimer > 0.0f) {
                            // Recovery from the previous move: hold position, face the target.
                            faceFlat(toT);
                            stopMoving(ClipRole::BattleIdle);
                            return;
                        }

                        const float runSpeed = ai.moveSpeed * 1.75f;
                        ai.decisionTimer -= dt;
                        if (ai.decisionTimer <= 0.0f) {
                            const MoveDecision d = DecideMove(*mRegistry, entity, vitals, moves, combat,
                                                              ai, dist, mTime);
                            ai.decisionTimer = 0.15f + 0.1f * WildBehavior::Unit(
                                                                  static_cast<std::uint64_t>(ai.seed),
                                                                  static_cast<std::uint64_t>(mTime * 4.0f));
                            std::int64_t intent;
                            if (d.execSlot >= 0) {
                                intent = 0;
                                ai.chosenSlot = d.execSlot;
                                ai.desiredReach = d.execReach;
                            } else if (d.desiredSlot >= 0) {
                                intent = 1;
                                ai.chosenSlot = d.desiredSlot;
                                ai.desiredReach = d.desiredReach;
                                if (d.desiredRanged && dist < 1.6f && ai.stuckCount == 0) {
                                    intent = 3; // shooter under pressure opens distance
                                }
                            } else {
                                intent = 2; // nothing usable: recover stamina / wait out cooldowns
                                ai.chosenSlot = -1;
                            }
                            ai.intent = intent;
                        }

                        if (ai.intent == 2) {
                            ai.noMoveTime += dt;
                            if (ai.noMoveTime > 8.0f) {
                                ai.target = -1;
                                setState(WildAIState::kReturning, "no-usable-moves");
                                return;
                            }
                        } else {
                            ai.noMoveTime = 0.0f;
                        }

                        // Keep the in-reach check fresh: decisions can be up to 0.25 s old.
                        const bool inReachNow = dist <= ai.desiredReach * 0.9f + 0.3f;
                        if (ai.intent == 0 && ai.chosenSlot >= 0 && inReachNow) {
                            faceFlat(toT);
                            stopMoving(ClipRole::BattleIdle);
                            FREYR_TRACE("APP", "WildAI.TryStartMove");
                            const int slot = static_cast<int>(ai.chosenSlot);
                            if (PokemonCombat::TryStartMove(*mRegistry, entity, vitals, moves, combat,
                                                            slot, toT)) {
                                ai.lastSlot = slot;
                                ai.decisionTimer = 0.3f; // re-position before chaining
                            } else {
                                // Do not retry the same slot every frame.
                                ai.slotBlockMask |= (1ll << slot);
                                ai.slotBlockTimer = 1.0f;
                                ai.decisionTimer = 0.0f;
                            }
                            return;
                        }

                        if (ai.intent == 3) {
                            locomote(pos - toT * 2.5f, ai.moveSpeed * 1.2f, ClipRole::Walk, targetId, &toT, 0.2f, false);
                            return;
                        }

                        if (ai.intent == 2) {
                            // Hold a comfortable gap; strafe instead of standing still.
                            if (dist < 2.5f) {
                                locomote(pos - toT * 2.0f, ai.moveSpeed, ClipRole::Walk, targetId, &toT, 0.2f, false);
                            } else if (dist > 4.5f) {
                                locomote(tpos, runSpeed, ClipRole::Run, targetId, nullptr, 3.5f);
                            } else {
                                const fra::Vec3 side{-toT.z * ai.strafeSign, 0.0f, toT.x * ai.strafeSign};
                                locomote(pos + side * 2.0f, ai.moveSpeed * 0.6f, ClipRole::Walk, targetId, &toT, 0.1f, false);
                                if (ai.stuckCount > 0) {
                                    ai.strafeSign = -ai.strafeSign;
                                }
                            }
                            return;
                        }

                        // Approach (or an attack whose reach is not met yet): take a personal
                        // slot on the perimeter so several attackers do not stack on one point.
                        const float standOff = std::max(0.9f, ai.desiredReach * 0.8f);
                        const float slotAngle = (static_cast<float>(ai.seed % 5) - 2.0f) * 0.3f;
                        const fra::Vec3 fromTarget = WildBehavior::RotateY(-toT, slotAngle);
                        const fra::Vec3 spot = tpos + fromTarget * standOff;
                        // Same convention as the attack check (dist <= reach*0.9 + 0.3): the
                        // stop radius never lets the stop point fall outside it.
                        const float strikeLimit = ai.desiredReach * 0.9f + 0.3f;
                        const float arriveCombat =
                                std::clamp(strikeLimit - standOff - 0.02f, 0.05f, 0.25f);
                        // Cover in the way: standing at the slot would never open a shot, so
                        // follow the navmesh towards the target until the line clears.
                        if (!ai.losClear && inReachNow) {
                            locomote(tpos, runSpeed, ClipRole::Run, targetId, nullptr, 1.2f);
                            return;
                        }
                        if (locomote(spot, runSpeed, ClipRole::Run, targetId, nullptr, arriveCombat)) {
                            faceFlat(toT);
                            ai.decisionTimer = 0.0f; // arrived: decide immediately
                        } else if (inReachNow && ai.losClear) {
                            ai.decisionTimer = std::min(ai.decisionTimer, 0.0f);
                        }
                        return;
                    }

                    // --- Passive: purposeful activity ----------------------------------------
                    {
                        FREYR_TRACE("APP", "WildAI.Wander");
                        constexpr std::int64_t kRest = 0, kLook = 1, kWalk = 2, kObserve = 3;
                        ai.safeTimer = std::max(0.0f, ai.safeTimer - dt); // observe cooldown

                        const bool playerNear = hasPlayer && distPlayer <= ai.alertRadius;
                        if (playerNear && ai.personality == WildPersonality::kCowardly) {
                            // Give space, then keep watching.
                            if (distPlayer < ai.alertRadius * 0.85f) {
                                const fra::Vec3 away = SafeNormalize(-toPlayer);
                                locomote(pos + away * 3.0f, ai.moveSpeed, ClipRole::Walk, 0, nullptr, 0.2f, false);
                            } else {
                                faceFlat(toPlayer);
                                stopMoving(ClipRole::Idle);
                            }
                            return;
                        }
                        if (playerNear && ai.personality == WildPersonality::kPeaceful &&
                            ai.activity != kObserve && ai.safeTimer <= 0.0f) {
                            ai.activity = kObserve;
                            ai.activityTimer = 1.5f;
                            ai.safeTimer = 8.0f; // observe, then resume; do not re-trigger at once
                            ai.hasDest = false;
                        }

                        ai.activityTimer -= dt;
                        if (ai.activity == kObserve) {
                            if (ai.activityTimer > 0.0f && playerNear) {
                                faceFlat(toPlayer);
                                stopMoving(ClipRole::Idle);
                                return;
                            }
                            ai.activity = kRest;
                            ai.activityTimer = 0.0f;
                        }

                        if (ai.activityTimer <= 0.0f) {
                            // Choose the next activity; weights depend on personality.
                            float wWalk = 0.55f, wRest = 0.25f;
                            switch (ai.personality) {
                                case WildPersonality::kAggressive: wWalk = 0.65f; wRest = 0.15f; break;
                                case WildPersonality::kSkittish: wWalk = 0.6f; wRest = 0.15f; break;
                                case WildPersonality::kCowardly: wWalk = 0.5f; wRest = 0.3f; break;
                                default: break;
                            }
                            // One counter per decision (not elapsed time): same seed, same
                            // choices at any frame rate.
                            const std::uint64_t n =
                                    static_cast<std::uint64_t>(ai.decisionCount++) * 4;
                            const float roll = WildBehavior::Unit(static_cast<std::uint64_t>(ai.seed), n);
                            if (roll < wWalk) {
                                ai.activity = kWalk;
                            } else if (roll < wWalk + wRest) {
                                ai.activity = kRest;
                            } else {
                                ai.activity = kLook;
                            }
                            ai.hasDest = false;
                            const float u = WildBehavior::Unit(static_cast<std::uint64_t>(ai.seed), n + 1);
                            if (ai.activity == kRest) {
                                ai.activityTimer = ai.restMin + (ai.restMax - ai.restMin) * u;
                            } else if (ai.activity == kLook) {
                                ai.activityTimer = 1.0f + 1.5f * u;
                                const float a = WildBehavior::Unit(static_cast<std::uint64_t>(ai.seed), n + 2) * 6.2831853f;
                                ai.wanderDirX = std::cos(a);
                                ai.wanderDirZ = std::sin(a);
                            } else {
                                ai.activityTimer = 20.0f; // upper bound; arrival ends it sooner
                            }
                        }

                        if (ai.activity == kRest) {
                            stopMoving(ClipRole::Idle);
                            return;
                        }
                        if (ai.activity == kLook) {
                            faceFlat(fra::Vec3{ai.wanderDirX, 0.0f, ai.wanderDirZ});
                            stopMoving(ClipRole::Idle);
                            return;
                        }

                        // Walk: pick a reachable, uncrowded, internal point.
                        if (!ai.hasDest) {
                            const std::uint64_t n =
                                    static_cast<std::uint64_t>(ai.decisionCount++) * 16 + 1000003ull;
                            float bestScore = -1e9f;
                            fra::Vec3 best = pos;
                            const float minStep = 2.0f;
                            const float maxStep = std::max(minStep, (3.0f + ai.spawnRadius * 0.6f) * ai.wanderRange);
                            const float limit = std::max(1.0f, ai.spawnRadius * 0.9f);
                            // Continue from the current pose with a bounded turn (+-35 deg); the
                            // pull toward home grows smoothly near the territory limit.
                            const float yaw = Locomotion::QuatToYaw(transform.rotation);
                            const fra::Vec3 base{std::sin(yaw), 0.0f, std::cos(yaw)};
                            const float edge = WildBehavior::EdgeWeight(homeDist, limit);
                            const float dev = WildBehavior::Unit(static_cast<std::uint64_t>(ai.seed), n) * 2.0f - 1.0f;
                            const fra::Vec3 heading = WildBehavior::ExploreHeading(base, Flat(home - pos), edge, dev);
                            // A few lateral alternatives if the first goal is crowded; never an open search.
                            const float extras[3] = {0.0f, 0.9f * ai.sideSign, -0.9f * ai.sideSign};
                            for (int i = 0; i < 3; ++i) {
                                const std::uint64_t k = n + 1 + static_cast<std::uint64_t>(i) * 3;
                                const float len = minStep + (maxStep - minStep) *
                                                  WildBehavior::Unit(static_cast<std::uint64_t>(ai.seed), k + 1);
                                fra::Vec3 cand = pos + WildBehavior::RotateY(heading, extras[i]) * len;
                                // Soft edge: pull candidates back inside 90% of the territory.
                                const fra::Vec3 fromHome = Flat(cand - home);
                                const float fh = fra::Length(fromHome);
                                if (fh > limit) {
                                    cand = home + fromHome / fh * limit;
                                }
                                float score = 0.0f;
                                mGrid.ForEachNear(cand, 3.0f, [&](const WildBehavior::Agent &o) {
                                    if (o.id == selfId) {
                                        return;
                                    }
                                    const float d = fra::Length(Flat(o.pos - cand));
                                    score -= std::max(0.0f, 3.0f - d);
                                });
                                // Prefer places away from the previous goal (fewer repeats).
                                if (ai.destX != 0.0f || ai.destZ != 0.0f) {
                                    score += 0.3f * std::min(fra::Length(Flat(cand - fra::Vec3{ai.destX, 0.0f, ai.destZ})), 6.0f);
                                }
                                score += WildBehavior::Unit(static_cast<std::uint64_t>(ai.seed), k + 2) * 0.5f;
                                if (score > bestScore) {
                                    bestScore = score;
                                    best = cand;
                                }
                            }
                            ai.destX = best.x;
                            ai.destZ = best.z;
                            ai.hasDest = true;
                            ai.holding = false;
                            ai.stuckCount = 0;
                            const float travel = fra::Length(Flat(best - pos));
                            ai.activityTimer = travel / std::max(ai.moveSpeed, 0.1f) * 1.8f + 1.0f;
                        }

                        const fra::Vec3 dest{ai.destX, pos.y, ai.destZ};
                        if (locomote(dest, ai.moveSpeed, ClipRole::Walk, 0, nullptr, 0.4f)) {
                            ai.activity = kRest;
                            ai.activityTimer = 0.5f * ai.restMin + 0.6f * (ai.restMax - ai.restMin) *
                                               WildBehavior::Unit(static_cast<std::uint64_t>(ai.seed),
                                                                  static_cast<std::uint64_t>(ai.decisionCount++) * 16 + 7);
                            ai.hasDest = false;
                        } else if (ai.stuckCount >= 3) {
                            // Blocked path: abandon this goal and choose another later.
                            ai.hasDest = false;
                            ai.stuckCount = 0;
                            ai.activity = kRest;
                            ai.activityTimer = 0.8f;
                        }
                    }
                });

}

void WildAISystem::PostUpdate(float /*deltaTime*/) {
    drainPendingDestroys();
}
