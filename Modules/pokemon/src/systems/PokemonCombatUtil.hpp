#pragma once

#include "systems/MoveTerrainProbe.hpp"
#include "components/PokemonComponents.hpp"
#include "components/StatusEffectComponents.hpp"
#include "data/ElementType.hpp"
#include "systems/MoveFxBus.hpp"
#include "systems/MoveCharge.hpp"
#include "systems/StatusEffectUtil.hpp"
#include "data/PokemonCatalog.hpp"
#include "data/StatFormulas.hpp"
#include "data/TypeChart.hpp"
#include "data/WildTypes.hpp"

#include <CharacterControllerComponent.hpp>

#include <Frigga/Animation/AnimationController.hpp>
#include <Frigga/ECS/Components/AnimatorComponent.hpp>
#include <Frigga/ECS/Components/RigidBodyComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>
#include <Frigga/Physics/Physics.hpp>

#include <Freyr/Freyr.hpp>

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace PokemonCombat
{
    inline constexpr std::int64_t kPhaseIdle       = 0;
    inline constexpr std::int64_t kPhaseCharging   = 1;
    inline constexpr std::int64_t kPhaseRecovering = 2;
    inline constexpr std::int64_t kPhaseLunging    = 3;
    inline constexpr std::int64_t kPhaseRecoiling  = 4;

    /// Clip for @p role on the species of @p root (its PokemonIdentity). Empty if unknown.
    [[nodiscard]] inline std::string_view ClipOf(fr::Registry &registry, fr::Entity root,
                                                 ClipRole role)
    {
        std::string_view species;
        registry.TryGetComponents<PokemonIdentity>(
            root, [&](PokemonIdentity &identity) { species = identity.speciesId; });
        return ClipFor(species, role);
    }

    [[nodiscard]] inline float SmoothStep(float t)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    inline void SetEntityWorldPos(fr::Registry &registry, const skr::Arc<fg::Physics> &physics,
                                  fr::Entity entity, const fra::Vec3 &position)
    {
        fra::Quat rotation {0.0f, 0.0f, 0.0f, 1.0f};
        if(registry.HasComponent<fg::TransformComponent>(entity))
        {
            rotation = fg::TransformUtil::GetWorldPose(registry, entity).rotation;
            fg::TransformUtil::SetWorldPose(registry, entity, position, rotation);
        }

        if(!physics)
        {
            return;
        }

        // Character controllers ignore SetTransform; teleport handles that path.
        physics->TeleportCharacter(entity, position);
        physics->SetLinearVelocity(entity, {0.0f, 0.0f, 0.0f});
        // Rigid-body dummies / props: snap the physics body too.
        physics->SetKinematicPose(entity, position, rotation);
    }

    inline void ZeroPlanarVelocity(const skr::Arc<fg::Physics> &physics, fr::Entity entity)
    {
        if(!physics)
        {
            return;
        }
        const fra::Vec3 v = physics->GetCharacterVelocity(entity);
        // Idle wilds hit this every frame — skip physics writes when already stopped.
        if(v.x * v.x + v.z * v.z < 1e-8f)
        {
            return;
        }
        physics->MoveCharacter(entity, {0.0f, v.y, 0.0f});
        physics->SetLinearVelocity(entity, {0.0f, 0.0f, 0.0f});
        physics->SetAngularVelocity(entity, {});
    }

    inline void SetLocomotionLocked(fr::Registry &registry, fr::Entity entity, bool locked)
    {
        if(!registry.HasComponent<CharacterControllerComponent>(entity))
        {
            return;
        }
        registry.TryGetComponents<CharacterControllerComponent>(
            entity, [&](CharacterControllerComponent &cc) { cc.locomotionLocked = locked; });
    }

    inline void BeginPhysicsCharge(fr::Registry &registry, const skr::Arc<fg::Physics> &,
                                   fr::Entity entity, PokemonCombatState &combat)
    {
        SetLocomotionLocked(registry, entity, true);
        // Sentinel: still charging (used by MoveCombat / StatusEffect cleanup).
        if(combat.savedMaxStrength < 0.0f)
        {
            combat.savedMaxStrength = 1.0f;
        }
    }

    inline void RestorePhysicsCharge(fr::Registry &, const skr::Arc<fg::Physics> &physics,
                                     fr::Entity entity, PokemonCombatState &combat)
    {
        combat.savedMaxStrength = -1.0f;
        ZeroPlanarVelocity(physics, entity);
    }

    inline void EndPhysicsCharge(fr::Registry &registry, const skr::Arc<fg::Physics> &physics,
                                 fr::Entity entity, PokemonCombatState &combat)
    {
        SetLocomotionLocked(registry, entity, false);
        RestorePhysicsCharge(registry, physics, entity, combat);
    }

    [[nodiscard]] inline fr::Entity FindAnimator(fr::Registry &registry, fr::Entity root)
    {
        if(registry.HasComponent<fg::AnimatorComponent>(root))
        {
            return root;
        }
        const auto              rootChildren = registry.Children(root);
        std::vector<fr::Entity> queue(rootChildren.begin(), rootChildren.end());
        for(std::size_t i = 0; i < queue.size(); ++i)
        {
            const fr::Entity node = queue[i];
            if(registry.HasComponent<fg::AnimatorComponent>(node))
            {
                return node;
            }
            for(const auto child : registry.Children(node))
            {
                queue.push_back(child);
            }
        }
        return fr::NullEntity;
    }

    [[nodiscard]] inline std::string &MoveIdAt(PokemonMoveset &moves, int slot)
    {
        switch(slot)
        {
        case 1:
            return moves.move1;
        case 2:
            return moves.move2;
        case 3:
            return moves.move3;
        default:
            return moves.move0;
        }
    }

    [[nodiscard]] inline float &CooldownAt(PokemonMoveset &moves, int slot)
    {
        switch(slot)
        {
        case 1:
            return moves.cd1;
        case 2:
            return moves.cd2;
        case 3:
            return moves.cd3;
        default:
            return moves.cd0;
        }
    }

    [[nodiscard]] inline fra::Vec3 ForwardFlat(const fra::Quat &rotation)
    {
        // Match CharacterMovement facing: mesh forward is +Z after quatLookAt(-moveDir).
        const fra::Vec3 forward = rotation * fra::Vec3 {0.0f, 0.0f, 1.0f};
        fra::Vec3       flat {forward.x, 0.0f, forward.z};
        if(fra::Dot(flat, flat) < 1e-8f)
        {
            return {0.0f, 0.0f, 1.0f};
        }
        return fra::Normalize(flat);
    }

    [[nodiscard]] inline float RandomFactor()
    {
        thread_local std::mt19937 rng {std::random_device {}()};
        std::uniform_real_distribution<float> dist(0.85f, 1.0f);
        return dist(rng);
    }

    [[nodiscard]] inline bool RollCritical()
    {
        thread_local std::mt19937 rng {std::random_device {}()};
        return std::bernoulli_distribution(Balance::kCritChance)(rng);
    }

    inline void PlayMoveAnim(fr::Registry &registry,
                             const skr::Arc<fg::AnimationController> &animation, fr::Entity root,
                             std::string_view clip)
    {
        if(!animation || clip.empty())
        {
            return;
        }
        const fr::Entity animator = FindAnimator(registry, root);
        if(animator != fr::NullEntity)
        {
            animation->CrossFade(animator, clip, 0.08f);
            // Loco / fight clips loop; KO explicitly disables loop in PlayKoAnim.
            animation->SetLoop(animator, true);
        }
    }

    inline void PlayKoAnim(fr::Registry &registry,
                           const skr::Arc<fg::AnimationController> &animation, fr::Entity root)
    {
        if(!animation)
        {
            return;
        }
        const fr::Entity animator = FindAnimator(registry, root);
        if(animator == fr::NullEntity)
        {
            return;
        }
        const std::string_view koClip = ClipOf(registry, root, ClipRole::Ko);
        if(!koClip.empty())
        {
            animation->CrossFade(animator, koClip, 0.08f);
        }
        animation->SetLoop(animator, false);
        // Stop CharacterMovement from replacing KO with idle/walk.
        SetLocomotionLocked(registry, root, true);
    }

    /// Re-asserts the faint clip on a KO body without restarting it when it is
    /// already playing. Covers death paths that bypass ApplyDamage (e.g. the
    /// Leech Seed DoT in StatusEffectSystem, which has no animation service)
    /// and any locomotion write that raced the KO frame: call every frame for
    /// knockedOut entities.
    inline void EnsureKoAnim(fr::Registry &registry,
                             const skr::Arc<fg::AnimationController> &animation, fr::Entity root)
    {
        if(!animation)
        {
            return;
        }
        const fr::Entity animator = FindAnimator(registry, root);
        if(animator == fr::NullEntity)
        {
            return;
        }
        const std::string_view koClip = ClipOf(registry, root, ClipRole::Ko);
        if(koClip.empty())
        {
            return;
        }
        bool alreadyKo = false;
        registry.TryGetComponents<fg::AnimatorComponent>(
            animator, [&](fg::AnimatorComponent &anim) {
                alreadyKo = anim.clipName == koClip;
            });
        if(alreadyKo)
        {
            return;
        }
        animation->CrossFade(animator, koClip, 0.08f);
        animation->SetLoop(animator, false);
        SetLocomotionLocked(registry, root, true);
    }

    /// Combat FX queue feeders (see MoveFxBus). Positions come from the world at resolution.
    inline void PushFxStart(fr::Registry &registry, fr::Entity caster, const MoveDef &move,
                            const fra::Vec3 &origin, const fra::Vec3 &forward)
    {
        MoveFxEvent event;
        event.phase  = MoveFxPhase::Start;
        event.moveId = std::string(move.id);
        event.author = caster;
        event.origin = origin;
        event.dir    = forward;
        event.end    = origin + forward * move.range;
        MoveFxBus::Push(std::move(event));
    }

    inline void PushFxMiss(const MoveDef &move, fr::Entity caster, const fra::Vec3 &origin,
                           const fra::Vec3 &forward)
    {
        MoveFxEvent event;
        event.phase  = MoveFxPhase::Miss;
        event.beamWidth = 2.f * move.radius;
        event.moveId = std::string(move.id);
        event.author = caster;
        event.origin = origin;
        event.dir    = forward;
        event.end    = origin + forward * move.range;
        event.normal = -forward;
        MoveFxBus::Push(std::move(event));
    }

    inline void PushFxContact(fr::Registry &registry, fr::Entity attacker, fr::Entity defender,
                              const MoveDef &move, const fra::Vec3 *contact = nullptr, float damage = 0.f,
                              bool critical = false)
    {
        const fra::Vec3 from = fg::TransformUtil::GetWorldPose(registry, attacker).position;
        const fra::Vec3 to   = fg::TransformUtil::GetWorldPose(registry, defender).position;
        fra::Vec3       dir {to.x - from.x, 0.0f, to.z - from.z};
        dir = fra::Dot(dir, dir) > 1e-6f ? fra::Normalize(dir) : fra::Vec3 {0.0f, 0.0f, 1.0f};

        MoveFxEvent event;
        event.phase  = MoveFxPhase::Contact;
        event.value  = damage;
        event.critical = critical;
        event.beamWidth = 2.f * move.radius;
        event.moveId = std::string(move.id);
        event.author = attacker;
        event.target = defender;
        event.origin = from + fra::Vec3 {0.0f, 0.6f, 0.0f};
        event.dir    = dir;
        event.end    = contact ? *contact : to + fra::Vec3 {0.0f, 0.6f, 0.0f};
        event.normal = dir;
        MoveFxBus::Push(std::move(event));
    }

    inline void ApplyLeechSeedLink(fr::Registry &registry, fr::Entity attacker, fr::Entity defender,
                                   const MoveDef &move)
    {
        if(!registry.HasComponent<PokemonStatus>(attacker) ||
           !registry.HasComponent<PokemonStatus>(defender))
        {
            return;
        }
        PushFxContact(registry, attacker, defender, move);

        registry.TryGetComponents<PokemonStatus>(defender, [&](PokemonStatus &defStatus) {
            defStatus.leechSeeded     = true;
            defStatus.leechSeedTimer  = move.statusDuration;
            defStatus.leechSeedTick   = 0.0f;
            defStatus.leechSeedDps    = move.statusDps;
            defStatus.leechSeedHeal   = move.healRatio;
            defStatus.leechSeedSource = static_cast<std::int64_t>(attacker);
        });

        registry.TryGetComponents<PokemonStatus>(attacker, [&](PokemonStatus &atkStatus) {
            atkStatus.leechSeeding      = true;
            atkStatus.leechSeedingTimer = move.statusDuration;
            atkStatus.leechSeedTarget   = static_cast<std::int64_t>(defender);
        });
    }

    [[nodiscard]] inline bool HasTeam(fr::Registry &registry, fr::Entity entity)
    {
        return registry.HasComponent<PokemonTeam>(entity);
    }

    [[nodiscard]] inline std::int64_t TeamOf(fr::Registry &registry, fr::Entity entity)
    {
        std::int64_t team = PokemonTeamId::kPlayer;
        if(registry.HasComponent<PokemonTeam>(entity))
        {
            registry.TryGetComponents<PokemonTeam>(entity,
                                                   [&](PokemonTeam &t) { team = t.team; });
        }
        return team;
    }

    [[nodiscard]] inline bool IsHostile(fr::Registry &registry, fr::Entity a, fr::Entity b)
    {
        // Unmarked entities (e.g. TrainingDummy) remain valid targets for everyone.
        if(!HasTeam(registry, a) || !HasTeam(registry, b))
        {
            return true;
        }
        return TeamOf(registry, a) != TeamOf(registry, b);
    }

    inline void NoteAttacker(fr::Registry &registry, fr::Entity attacker, fr::Entity defender)
    {
        if(!registry.HasComponent<WildPokemonAI>(defender))
        {
            return;
        }
        registry.TryGetComponents<WildPokemonAI>(defender, [&](WildPokemonAI &ai) {
            ai.lastAttacker = static_cast<std::int64_t>(attacker);
            ai.expCredit    = static_cast<std::int64_t>(attacker);
        });
    }

    [[nodiscard]] inline bool IsStunned(fr::Registry &registry, fr::Entity entity)
    {
        bool stunned = false;
        if(registry.HasComponent<PokemonStatus>(entity))
        {
            registry.TryGetComponents<PokemonStatus>(
                entity, [&](PokemonStatus &status) { stunned = status.stunTimer > 0.0f; });
        }
        return stunned;
    }

    inline void ApplyStun(fr::Registry &registry, const skr::Arc<fg::Physics> &physics,
                          fr::Entity entity, float duration)
    {
        if(duration <= 0.0f || !registry.HasComponent<PokemonStatus>(entity))
        {
            return;
        }

        registry.TryGetComponents<PokemonStatus>(entity, [&](PokemonStatus &status) {
            status.stunTimer = std::max(status.stunTimer, duration);
        });
        // The lock above is what gameplay uses; the effect entry only feeds the HUD and expiry.
        StatusEffectInstance stun;
        stun.kind      = StatusEffectKind::Stun;
        stun.duration  = duration;
        stun.interval  = 0.0f;
        StatusEffects::Apply(registry, entity, stun);
        SetLocomotionLocked(registry, entity, true);

        // Interrupt any in-progress move so AI/player control does not resume mid-knockback.
        if(registry.HasComponent<PokemonCombatState>(entity))
        {
            registry.TryGetComponents<PokemonCombatState>(
                entity, [&](PokemonCombatState &combat) {
                    if(combat.savedMaxStrength >= 0.0f)
                    {
                        RestorePhysicsCharge(registry, physics, entity, combat);
                    }
                    combat.phase         = kPhaseIdle;
                    combat.pendingSlot   = -1;
                    combat.hitTarget     = -1;
                    combat.damageApplied = false;
                    combat.phaseTimer    = 0.0f;
                    combat.busyTimer     = 0.0f;
                    combat.motionT       = 0.0f;
                    combat.activeMove.clear();
                });
        }
    }

    inline void ApplyKnockback(const skr::Arc<fg::Physics> &physics, fr::Entity defender,
                               const fra::Vec3 &fromAttacker, float speed)
    {
        if(!physics || speed <= 0.0f)
        {
            return;
        }
        fra::Vec3 dir {fromAttacker.x, 0.0f, fromAttacker.z};
        const float len = fra::Length(dir);
        if(len < 1e-4f)
        {
            dir = {0.0f, 0.0f, 1.0f};
        }
        else
        {
            dir /= len;
        }

        float mass = 70.0f;
        // Impulse ≈ mass * desired planar Δv so AddImpulse works for Dynamic characters.
        physics->AddImpulse(defender, {dir.x * speed * mass, 0.0f, dir.z * speed * mass});
    }

    enum class MoveReject : std::uint8_t
    {
        None,
        KnockedOut,
        Busy,
        Stunned,
        BadSlot,
        UnknownMove,
        Cooldown,
        Stamina,
    };

    [[nodiscard]] inline const char *MoveRejectName(MoveReject reason)
    {
        switch(reason)
        {
            case MoveReject::None: return "ok";
            case MoveReject::KnockedOut: return "knocked-out";
            case MoveReject::Busy: return "busy";
            case MoveReject::Stunned: return "stunned";
            case MoveReject::BadSlot: return "bad-slot";
            case MoveReject::UnknownMove: return "unknown-move";
            case MoveReject::Cooldown: return "cooldown";
            case MoveReject::Stamina: return "stamina";
        }
        return "?";
    }

    /// Side-effect free: can this slot start right now? TryStartMove re-checks it.
    [[nodiscard]] inline MoveReject CheckMove(fr::Registry &registry, fr::Entity entity,
                                              const PokemonVitals &vitals, PokemonMoveset &moves,
                                              const PokemonCombatState &combat, int slot)
    {
        if(vitals.knockedOut)
        {
            return MoveReject::KnockedOut;
        }
        if(combat.phase != kPhaseIdle || combat.busyTimer > 0.0f)
        {
            return MoveReject::Busy;
        }
        if(IsStunned(registry, entity))
        {
            return MoveReject::Stunned;
        }
        if(slot < 0 || slot > 3)
        {
            return MoveReject::BadSlot;
        }
        const MoveDef *def = FindMove(MoveIdAt(moves, slot));
        if(def == nullptr)
        {
            return MoveReject::UnknownMove;
        }
        if(CooldownAt(moves, slot) > 0.0f)
        {
            return MoveReject::Cooldown;
        }
        if(vitals.stamina < def->stamina)
        {
            return MoveReject::Stamina;
        }
        return MoveReject::None;
    }

    /// Starts a move slot if idle, off cooldown, and has stamina. Returns true on success.
    inline bool TryStartMove(fr::Registry &registry, fr::Entity entity, PokemonVitals &vitals,
                             PokemonMoveset &moves, PokemonCombatState &combat, int slot,
                             const fra::Vec3 &forwardOverride = {},
                             float charge = MoveCharge::kCatalogCast)
    {
        if(CheckMove(registry, entity, vitals, moves, combat, slot) != MoveReject::None)
        {
            return false;
        }
        const std::string &moveId = MoveIdAt(moves, slot);
        combat.castCharge = charge;
        const MoveDef charged = MoveCharge::Apply(*FindMove(moveId), charge);
        const MoveDef *def = &charged;

        const auto pose = fg::TransformUtil::GetWorldPose(registry, entity);
        fra::Vec3  forward =
            fra::Dot(forwardOverride, forwardOverride) > 1e-6f ? forwardOverride
                                                               : ForwardFlat(pose.rotation);
        if(fra::Dot(forward, forward) < 1e-6f)
        {
            forward = {0.0f, 0.0f, 1.0f};
        }
        else
        {
            forward = fra::Normalize(fra::Vec3 {forward.x, 0.0f, forward.z});
        }

        // Sample once per cast so the animation effects and all projectiles share one aim.
        if(StatusEffects::Has(registry, entity, StatusEffectKind::AccuracyDown))
        {
            thread_local std::mt19937 rng {std::random_device {}()};
            const float yaw = std::uniform_real_distribution<float>(-0.42f, 0.42f)(rng);
            forward = fra::AngleAxis(yaw, fra::Vec3 {0, 1, 0}) * forward;
        }

        combat.pendingSlot   = slot;
        combat.activeMove    = moveId;
        combat.hitTarget     = -1;
        combat.damageApplied = false;
        combat.motionT       = 0.0f;
        combat.forwardX      = forward.x;
        combat.forwardZ      = forward.z;
        combat.originX       = pose.position.x;
        combat.originY       = pose.position.y;
        combat.originZ       = pose.position.z;
        PushFxStart(registry, entity, *def, pose.position + fra::Vec3 {0.0f, 0.6f, 0.0f}, forward);
        vitals.stamina -= def->stamina;
        // Keep CharacterMovement from stomping fight clips / fighting move motion.
        SetLocomotionLocked(registry, entity, true);

        if(def->chargeSec > 0.0f)
        {
            combat.phase      = kPhaseCharging;
            combat.phaseTimer = def->chargeSec;
        }
        else if(def->lungeDistance > 0.0f)
        {
            combat.phase      = kPhaseLunging;
            combat.phaseTimer = std::max(def->lungeDuration, 0.05f);
        }
        else
        {
            combat.phase      = kPhaseRecovering;
            combat.phaseTimer = 0.0f;
            combat.busyTimer  = 0.25f;
        }
        return true;
    }

    [[nodiscard]] inline float PresenceRadius(fr::Registry &registry, fr::Entity entity)
    {
        float radius = 0.5f;
        if(registry.HasComponent<fg::RigidBodyComponent>(entity))
        {
            registry.TryGetComponents<fg::RigidBodyComponent>(
                entity, [&](fg::RigidBodyComponent &rb) {
                    radius = std::max(rb.radius, 0.05f);
                    if(rb.shape == fg::ColliderShape::Box)
                    {
                        radius = std::max({rb.halfExtents.x, rb.halfExtents.z, radius});
                    }
                });
        }
        return radius;
    }

    /// Prefer physics contact events; fall back to linked RigidBody capsule overlap (CC vs CC).
    [[nodiscard]] inline fr::Entity FindHostileContactTarget(
        fr::Registry &registry, fr::Entity caster,
        const std::vector<fg::PhysicsContactEvent> &contacts,
        const std::vector<std::pair<fr::Entity, fra::Vec3>> &candidates = {})
    {
        for(const auto &contact : contacts)
        {
            fr::Entity other = fr::NullEntity;
            if(contact.entityA == static_cast<std::uint64_t>(caster))
            {
                other = static_cast<fr::Entity>(contact.entityB);
            }
            else if(contact.entityB == static_cast<std::uint64_t>(caster))
            {
                other = static_cast<fr::Entity>(contact.entityA);
            }
            else
            {
                continue;
            }

            if(other == fr::NullEntity || other == caster)
            {
                continue;
            }
            if(!registry.HasComponent<PokemonVitals>(other) || !IsHostile(registry, caster, other))
            {
                continue;
            }

            bool ko = false;
            registry.TryGetComponents<PokemonVitals>(other,
                                                     [&](PokemonVitals &v) { ko = v.knockedOut; });
            if(!ko)
            {
                return other;
            }
        }

        if(candidates.empty() || !registry.HasComponent<fg::TransformComponent>(caster))
        {
            return fr::NullEntity;
        }

        const fra::Vec3 casterPos = fg::TransformUtil::GetWorldPose(registry, caster).position;
        const float     casterR   = PresenceRadius(registry, caster);
        fr::Entity      best      = fr::NullEntity;
        float           bestDist  = 1e9f;
        for(const auto &[entity, pos] : candidates)
        {
            if(entity == caster || !IsHostile(registry, caster, entity))
            {
                continue;
            }
            const float limit = casterR + PresenceRadius(registry, entity) + 0.08f;
            const float dist =
                fra::Length(fra::Vec3 {pos.x - casterPos.x, 0.0f, pos.z - casterPos.z});
            if(dist <= limit && dist < bestDist)
            {
                bestDist = dist;
                best     = entity;
            }
        }
        return best;
    }

    inline bool ApplyDamage(fr::Registry &registry, const skr::Arc<fg::Physics> &physics,
                            const skr::Arc<fg::AnimationController> &animation, fr::Entity attacker,
                            fr::Entity defender, const MoveDef &move, float powerScale = 1.0f,
                            bool applyKnockback = false, const fra::Vec3 *contact = nullptr)
    {
        if(!registry.HasComponent<PokemonVitals>(defender) ||
           !registry.HasComponent<PokemonStats>(attacker) ||
           !registry.HasComponent<PokemonStats>(defender) ||
           !registry.HasComponent<PokemonTypes>(attacker) ||
           !registry.HasComponent<PokemonTypes>(defender))
        {
            return false;
        }
        if(!IsHostile(registry, attacker, defender))
        {
            return false;
        }

        bool dealt = false;
        registry.TryGetComponents<PokemonStats, PokemonTypes>(
            attacker, [&](PokemonStats &atkStats, PokemonTypes &atkTypes) {
                registry.TryGetComponents<PokemonVitals, PokemonStats, PokemonTypes, PokemonStatus>(
                    defender,
                    [&](PokemonVitals &defVitals, PokemonStats &defStats, PokemonTypes &defTypes,
                        PokemonStatus &defStatus) {
                        if(defVitals.knockedOut)
                        {
                            return;
                        }

                        if(move.category == MoveCategory::Status)
                        {
                            if(move.inflict != StatusEffectKind::Count)
                            {
                                StatusEffects::Apply(registry, defender,
                                    StatusEffectInstance {.kind = move.inflict,
                                                          .duration = move.inflictDuration,
                                                          .interval = move.inflictInterval,
                                                          .intensity = move.inflictIntensity,
                                                          .source = static_cast<std::int64_t>(attacker)});
                                if(move.stunDuration > 0.0f)
                                {
                                    ApplyStun(registry, physics, defender, move.stunDuration);
                                }
                                PushFxContact(registry, attacker, defender, move, contact);
                            }
                            else if(move.id == "leech_seed")
                                ApplyLeechSeedLink(registry, attacker, defender, move);
                            else
                                return;
                            NoteAttacker(registry, attacker, defender);
                            dealt = true;
                            return;
                        }

                        int offense = move.category == MoveCategory::Special
                                          ? static_cast<int>(atkStats.spAttack)
                                          : static_cast<int>(atkStats.attack);
                        // Burn halves physical attack.
                        if(move.category == MoveCategory::Physical &&
                           StatusEffects::Has(registry, attacker, StatusEffectKind::Burn))
                        {
                            offense = std::max(1, offense / 2);
                        }
                        const int defense = move.category == MoveCategory::Special
                                                ? static_cast<int>(defStats.spDefense)
                                                : static_cast<int>(defStats.defense);

                        float stab = 1.0f;
                        if(move.element == ElementTypeFromInt(atkTypes.primary) ||
                           move.element == ElementTypeFromInt(atkTypes.secondary))
                        {
                            stab = Balance::kStab;
                        }

                        const float typeMult = TypeChart::Multiplier(
                            move.element, ElementTypeFromInt(defTypes.primary),
                            ElementTypeFromInt(defTypes.secondary));

                        float boost = 1.0f;
                        if(stab > 1.0f && move.element != ElementType::Normal)
                        {
                            registry.TryGetComponents<PokemonVitals>(
                                attacker, [&](PokemonVitals &v) {
                                    if(v.hp <= v.maxHp * Balance::kPinchHpRatio)
                                    {
                                        boost = Balance::kPinchMultiplier;
                                    }
                                });
                        }
                        const bool critical = typeMult > 0.0f && RollCritical();
                        if(critical)
                        {
                            boost *= Balance::kCritMultiplier;
                        }

                        std::int64_t level = 1;
                        registry.TryGetComponents<PokemonIdentity>(
                            attacker, [&](PokemonIdentity &id) { level = id.level; });
                        const int dmg = CalcDamage(static_cast<int>(level), move.power, offense,
                                                   defense, stab * boost, typeMult,
                                                   RandomFactor(), powerScale);
                        const float before = defVitals.hp;
                        defVitals.hp = std::max(0.f, before - static_cast<float>(dmg));
                        PushFxContact(registry, attacker, defender, move, contact, before - defVitals.hp,
                                      critical);
                        if(defVitals.hp <= 0.0f)
                        {
                            defVitals.knockedOut = true;
                            PlayKoAnim(registry, animation, defender);
                        }
                        else
                        {
                            if(move.stunDuration > 0.0f)
                            {
                                ApplyStun(registry, physics, defender, move.stunDuration);
                            }
                            // Knockback only when the caller confirmed a physics collision.
                            if(applyKnockback && move.knockbackSpeed > 0.0f)
                            {
                                const auto atkPose =
                                    fg::TransformUtil::GetWorldPose(registry, attacker);
                                const auto defPose =
                                    fg::TransformUtil::GetWorldPose(registry, defender);
                                ApplyKnockback(physics, defender,
                                               defPose.position - atkPose.position,
                                               move.knockbackSpeed);
                                // Lock locomotion for a short window so CharacterMovementSystem
                                // does not call SetLinearVelocity and cancel the impulse on the
                                // same fixed step.
                                constexpr float kKnockbackLockDur = 0.2f;
                                defStatus.stunTimer =
                                    std::max(defStatus.stunTimer, kKnockbackLockDur);
                                SetLocomotionLocked(registry, defender, true);
                            }
                        }
                        // Damaging moves may inflict a status on a defender that is still standing.
                        if(move.inflict != StatusEffectKind::Count && move.inflictDuration > 0.0f &&
                           !defVitals.knockedOut && dmg > 0)
                        {
                            StatusEffectInstance inflicted;
                            inflicted.kind      = move.inflict;
                            inflicted.duration  = move.inflictDuration;
                            inflicted.interval  = move.inflictInterval;
                            inflicted.intensity = move.inflictIntensity;
                            inflicted.source    = static_cast<std::int64_t>(attacker);
                            StatusEffects::Apply(registry, defender, inflicted);
                        }
                        NoteAttacker(registry, attacker, defender);
                        dealt = dmg > 0 || typeMult > 0.0f;
                    });
            });
        return dealt;
    }

    [[nodiscard]] inline fr::Entity FindClosestTarget(
        fr::Registry &registry,
        const std::vector<std::pair<fr::Entity, fra::Vec3>> &candidates, fr::Entity self,
        const fra::Vec3 &origin, const fra::Vec3 &forward, float range, float radius)
    {
        fr::Entity best      = fr::NullEntity;
        float      bestScore = range + 1.0f;

        for(const auto &[entity, pos] : candidates)
        {
            if(entity == self || !IsHostile(registry, self, entity))
            {
                continue;
            }
            const fra::Vec3 to   = pos - origin;
            const float     dist = fra::Length(to);
            if(dist > range || dist < 1e-4f)
            {
                continue;
            }
            const fra::Vec3 dir   = to / dist;
            const float     along = fra::Dot(dir, forward);
            if(along < 0.15f)
            {
                continue;
            }
            const float lateral = fra::Length(to - forward * fra::Dot(to, forward));
            if(lateral > radius + 0.75f)
            {
                continue;
            }
            if(dist < bestScore)
            {
                bestScore = dist;
                best      = entity;
            }
        }
        return best;
    }

    [[nodiscard]] inline fr::Entity FindTarget(
        fr::Registry &registry, const skr::Arc<fg::Physics> &physics, fr::Entity attacker,
        const fra::Vec3 &origin, const fra::Vec3 &forward, const MoveDef &move,
        const std::vector<std::pair<fr::Entity, fra::Vec3>> &candidates)
    {
        fr::Entity target = fr::NullEntity;
        if(physics)
        {
            fg::QueryFilter filter {};
            filter.ignoreEntity = static_cast<std::uint64_t>(attacker);
            const auto hit =
                physics->SphereCast(origin, forward, move.radius, move.range, filter);
            if(hit.hit)
            {
                const auto hitEntity =
                    hit.entityId != 0 ? static_cast<fr::Entity>(hit.entityId) : fr::NullEntity;
                if(hitEntity != fr::NullEntity && registry.HasComponent<PokemonVitals>(hitEntity) &&
                   IsHostile(registry, attacker, hitEntity))
                {
                    target = hitEntity;
                }
                else if(move.stopsAtObstacle)
                {
                    // A beam ends at the first body it meets: terrain or a bystander blocks
                    // it, and a foe behind that body is not reachable.
                    return fr::NullEntity;
                }
            }
        }
        // With physics, beams trust the cast alone; the geometric search covers only the
        // case where no physics world exists.
        if(target == fr::NullEntity && !(physics && move.stopsAtObstacle))
        {
            target = FindClosestTarget(registry, candidates, attacker, origin, forward, move.range,
                                       move.radius);
        }
        return target;
    }

    inline void ResolveHit(fr::Registry &registry, const skr::Arc<fg::Physics> &physics,
                           const skr::Arc<fg::AnimationController> &animation, fr::Entity attacker,
                           const MoveDef &move, const fra::Vec3 &forward,
                           const std::vector<std::pair<fr::Entity, fra::Vec3>> &candidates)
    {
        const auto pose = fg::TransformUtil::GetWorldPose(registry, attacker);
        const fra::Vec3 origin  = pose.position + fra::Vec3 {0.0f, 0.6f, 0.0f} + forward * 0.4f;
        const fra::Vec3 aim     = MoveTerrain::AimBeam(MoveTerrain::Probe(registry, physics),
                                                       pose.position, forward, move.range);
        const fr::Entity target =
            FindTarget(registry, physics, attacker, origin, aim, move, candidates);
        if(target != fr::NullEntity)
        {
            ApplyDamage(registry, physics, animation, attacker, target, move);
        }
        else
        {
            PushFxMiss(move, attacker, origin, aim);
        }
    }
} // namespace PokemonCombat
