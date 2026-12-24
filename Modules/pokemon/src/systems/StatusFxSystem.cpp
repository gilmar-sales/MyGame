#include "systems/StatusFxSystem.hpp"

#include "components/MoveFxComponents.hpp"
#include "components/PokemonComponents.hpp"
#include "components/StatusEffectComponents.hpp"
#include "data/StatusEffectKind.hpp"

#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/ParticleEmitterComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <Freya/Core/ParticleEmitter.hpp>

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <map>
#include <utility>
#include <vector>

namespace
{
    using Key = std::pair<std::int64_t, StatusEffectKind>;

    struct Emitting
    {
        bool                 playing = true;
        fra::ParticleEmitter emitter {};
    };

    /// How long the exit visual lasts after the status ends, and when its emitter goes quiet.
    float ExitDuration(StatusEffectKind kind)
    {
        switch(kind)
        {
        case StatusEffectKind::Burn:   return 1.0f;
        case StatusEffectKind::Poison: return 0.6f;
        default:                       return 0.0f;
        }
    }

    float ExitEmitTime(StatusEffectKind kind)
    {
        switch(kind)
        {
        case StatusEffectKind::Burn:   return 0.4f; // flames out, smoke thins
        case StatusEffectKind::Poison: return 0.3f; // vapor drifts off
        default:                       return 0.0f;
        }
    }

    /// Where the visual sits relative to the Pokémon's feet.
    fra::Vec3 Offset(StatusEffectKind kind)
    {
        switch(kind)
        {
        case StatusEffectKind::Burn:   return {0.0f, 0.6f, 0.0f};
        case StatusEffectKind::Poison: return {0.0f, 0.3f, 0.0f};
        case StatusEffectKind::Stun:   return {0.0f, 1.45f, 0.0f};
        default:                       return {0.0f, 1.0f, 0.0f};
        }
    }

    fra::ParticleEmitter Make(fra::Vec3 velocity, fra::Vec3 jitter, float rate, float lifetime,
                              fra::Vec4 c0, fra::Vec4 c1, float s0, float s1,
                              fra::BillboardBlend blend, std::uint32_t maxParticles)
    {
        fra::ParticleEmitter e {};
        e.velocity       = velocity;
        e.velocityJitter = jitter;
        e.spawnRate      = rate;
        e.lifetime       = lifetime;
        e.color0         = c0;
        e.color1         = c1;
        e.size0          = s0;
        e.size1          = s1;
        e.blend          = blend;
        e.maxParticles   = maxParticles;
        return e;
    }

    /// Emitter for a status, active or leaving. Stun has none (the stars are drawn directly).
    Emitting Config(StatusEffectKind kind, bool leaving)
    {
        Emitting out;
        if(kind == StatusEffectKind::Burn)
        {
            if(leaving)
            {
                out.emitter = Make({0.0f, 0.6f, 0.0f}, fra::Vec3 {0.1f}, 10.0f, 0.8f,
                                   {0.4f, 0.4f, 0.4f, 0.6f}, {0.3f, 0.3f, 0.3f, 0.0f}, 0.1f,
                                   0.3f, fra::BillboardBlend::Alpha, 24);
            }
            else
            {
                out.emitter = Make({0.0f, 1.1f, 0.0f}, {0.2f, 0.3f, 0.2f}, 16.0f, 0.5f,
                                   {1.0f, 0.6f, 0.15f, 0.9f}, {1.0f, 0.2f, 0.05f, 0.0f}, 0.14f,
                                   0.03f, fra::BillboardBlend::Additive, 48);
                out.emitter.shape       = fra::EmitterShape::Sphere;
                out.emitter.shapeRadius = 0.22f;
            }
        }
        else if(kind == StatusEffectKind::Poison)
        {
            if(leaving)
            {
                out.emitter = Make({0.0f, 0.8f, 0.0f}, fra::Vec3 {0.05f}, 2.0f, 0.5f,
                                   {0.5f, 0.3f, 0.6f, 0.5f}, {0.5f, 0.3f, 0.6f, 0.0f}, 0.06f,
                                   0.12f, fra::BillboardBlend::Alpha, 12);
            }
            else
            {
                out.emitter = Make({0.0f, 0.5f, 0.0f}, {0.3f, 0.1f, 0.3f}, 3.0f, 1.2f,
                                   {0.6f, 0.25f, 0.8f, 0.8f}, {0.4f, 0.1f, 0.6f, 0.0f}, 0.08f,
                                   0.1f, fra::BillboardBlend::Alpha, 12);
                out.emitter.shape       = fra::EmitterShape::Sphere;
                out.emitter.shapeRadius = 0.25f;
            }
        }
        else if(kind == StatusEffectKind::AccuracyDown && !leaving)
        {
            out.emitter = Make({0.f, -0.35f, 0.f}, {0.28f, 0.1f, 0.28f}, 14.f, 0.48f,
                               {0.98f, 0.73f, 0.32f, 0.85f}, {0.67f, 0.41f, 0.15f, 0.f},
                               0.055f, 0.025f, fra::BillboardBlend::Alpha, 12);
            out.emitter.shape = fra::EmitterShape::Sphere;
            out.emitter.shapeRadius = 0.24f;
        }
        else if(!leaving)
        {
            // Reserved previews (kPreviewReserved): one cue per status.
            switch(kind)
            {
            case StatusEffectKind::Paralysis:
                out.emitter = Make(fra::Vec3 {0.0f}, fra::Vec3 {1.2f}, 12.0f, 0.12f, {1.0f, 0.9f, 0.3f, 1.0f},
                                   {1.0f, 0.8f, 0.0f, 0.0f}, 0.06f, 0.02f,
                                   fra::BillboardBlend::Additive, 24);
                break;
            case StatusEffectKind::Freeze:
                out.emitter = Make({0.0f, -0.4f, 0.0f}, fra::Vec3 {0.2f}, 6.0f, 1.0f,
                                   {0.7f, 0.9f, 1.0f, 0.9f}, {0.5f, 0.8f, 1.0f, 0.0f}, 0.07f,
                                   0.03f, fra::BillboardBlend::Alpha, 24);
                break;
            case StatusEffectKind::Sleep:
                out.emitter = Make({0.0f, 0.4f, 0.0f}, fra::Vec3 {0.05f}, 1.2f, 1.6f,
                                   {0.6f, 0.55f, 0.9f, 0.9f}, {0.45f, 0.4f, 0.7f, 0.0f}, 0.2f,
                                   0.05f, fra::BillboardBlend::Alpha, 8);
                break;
            case StatusEffectKind::Confusion:
                out.emitter = Make(fra::Vec3 {0.0f}, fra::Vec3 {0.8f}, 8.0f, 0.8f, {1.0f, 0.55f, 0.8f, 1.0f},
                                   {0.9f, 0.4f, 0.7f, 0.0f}, 0.07f, 0.02f,
                                   fra::BillboardBlend::Alpha, 24);
                break;
            case StatusEffectKind::Slow:
                out.emitter = Make({0.0f, -0.8f, 0.0f}, fra::Vec3 {0.05f}, 2.0f, 1.2f,
                                   {0.45f, 0.55f, 0.7f, 0.8f}, {0.45f, 0.55f, 0.7f, 0.0f}, 0.05f,
                                   0.05f, fra::BillboardBlend::Alpha, 12);
                break;
            case StatusEffectKind::Regeneration:
                out.emitter = Make({0.0f, 0.8f, 0.0f}, fra::Vec3 {0.2f}, 3.0f, 1.0f,
                                   {1.0f, 0.55f, 0.7f, 1.0f}, {1.0f, 0.55f, 0.7f, 0.0f}, 0.06f,
                                   0.03f, fra::BillboardBlend::Alpha, 12);
                break;
            default:
                out.playing = false;
                break;
            }
        }
        else
        {
            out.playing = false;
        }
        return out;
    }

    fg::ParticleEmitterComponent ToComponent(const Emitting &config)
    {
        fg::ParticleEmitterComponent component {};
        component.playing = config.playing;
        component.runtime = config.emitter;
        return component;
    }

    bool Wants(const std::vector<StatusEffectKind> &active, StatusEffectKind kind)
    {
        return std::find(active.begin(), active.end(), kind) != active.end();
    }
} // namespace

StatusFxSystem::StatusFxSystem(const skr::Arc<fr::Registry> &registry): fr::System(registry) {}

void StatusFxSystem::Update(float deltaTime)
{
    // Existing visuals, keyed by owner and status.
    std::map<Key, fr::Entity> existing;
    mRegistry->CreateMutation()->Each([&](fr::Entity entity, StatusFxInstance &fx) {
        existing[{fx.owner, fx.kind}] = entity;
    });

    struct Owner
    {
        fr::Entity                       entity = fr::NullEntity;
        bool                             knockedOut = false;
        std::vector<StatusEffectKind>    active;
    };
    std::vector<Owner> owners;
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, PokemonVitals &vitals, PokemonEffects &effects,
            PokemonStatus &status) {
            Owner owner;
            owner.entity     = entity;
            owner.knockedOut = vitals.knockedOut;
            for(const StatusEffectInstance &instance : effects.active)
            {
                owner.active.push_back(instance.kind);
            }
            if(status.stunTimer > 0.0f)
            {
                owner.active.push_back(StatusEffectKind::Stun);
            }
            if(kPreviewReserved)
            {
                for(const StatusEffectKind kind :
                    {StatusEffectKind::Paralysis, StatusEffectKind::Freeze, StatusEffectKind::Sleep,
                     StatusEffectKind::Confusion, StatusEffectKind::Slow,
                     StatusEffectKind::Regeneration})
                {
                    owner.active.push_back(kind);
                }
            }
            owners.push_back(std::move(owner));
        });

    std::vector<fr::Entity> toDestroy;
    std::vector<fr::Entity> reactivated;

    // Owners that left the field or were knocked out lose every visual at once.
    std::map<std::int64_t, const Owner *> byOwner;
    for(const Owner &owner : owners)
    {
        if(!owner.knockedOut)
        {
            byOwner[static_cast<std::int64_t>(owner.entity)] = &owner;
        }
    }

    for(const auto &[key, entity] : existing)
    {
        const auto it = byOwner.find(key.first);
        if(it == byOwner.end())
        {
            toDestroy.push_back(entity);
            continue;
        }
        const bool wanted = Wants(it->second->active, key.second);
        if(wanted)
        {
            mRegistry->TryGetComponents<StatusFxInstance>(entity, [&](StatusFxInstance &fx) {
                if(fx.leaveAge >= 0.0f)
                {
                    // Status came back before the exit finished: resume without a new burst.
                    fx.leaveAge = -1.0f;
                    reactivated.push_back(entity);
                }
            });
            continue;
        }

        // The status ended. Stun stops on the frame it ends; Burn and Poison leave a cue.
        const float exit = ExitDuration(key.second);
        if(exit <= 0.0f)
        {
            toDestroy.push_back(entity);
            continue;
        }
        mRegistry->TryGetComponents<StatusFxInstance>(entity, [&](StatusFxInstance &fx) {
            if(fx.leaveAge < 0.0f)
            {
                fx.leaveAge = 0.0f;
                const Emitting exitCue = Config(key.second, true);
                mRegistry->TryGetComponents<fg::ParticleEmitterComponent>(
                    entity, [&](fg::ParticleEmitterComponent &emitter) {
                        emitter.runtime = exitCue.emitter;
                        emitter.playing = true;
                    });
            }
        });
    }

    // Create the visuals that are missing.
    for(const Owner &owner : owners)
    {
        if(owner.knockedOut)
        {
            continue;
        }
        const auto ownerKey = static_cast<std::int64_t>(owner.entity);
        std::vector<StatusEffectKind> kinds = owner.active;
        std::sort(kinds.begin(), kinds.end());
        kinds.erase(std::unique(kinds.begin(), kinds.end()), kinds.end());
        for(const StatusEffectKind kind : kinds)
        {
            if(existing.contains({ownerKey, kind}))
            {
                continue;
            }
            const Emitting config = Config(kind, false);
            mRegistry->CreateEntity(
                fg::NameComponent {.name = "StatusFx"},
                fg::TransformComponent {.position = fg::TransformUtil::GetWorldPose(
                                            *mRegistry, owner.entity)
                                                            .position +
                                                        Offset(kind)},
                StatusFxInstance {.kind = kind, .owner = ownerKey, .age = 0.0f, .leaveAge = -1.0f},
                ToComponent(config));
        }
    }

    // Follow the owner, age the visuals, and remove the finished exits.
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, StatusFxInstance &fx, fg::TransformComponent &transform) {
            fx.age += deltaTime;
            if(fx.owner >= 0 && mRegistry->HasComponent<fg::TransformComponent>(
                                    static_cast<fr::Entity>(fx.owner)))
            {
                transform.position = fg::TransformUtil::GetWorldPose(
                                         *mRegistry, static_cast<fr::Entity>(fx.owner))
                                         .position +
                                     Offset(fx.kind);
                fg::TransformUtil::MarkDirty(*mRegistry, entity);
            }
            if(fx.leaveAge < 0.0f)
            {
                return;
            }
            fx.leaveAge += deltaTime;
            if(fx.leaveAge >= ExitDuration(fx.kind))
            {
                toDestroy.push_back(entity);
                return;
            }
            if(fx.leaveAge >= ExitEmitTime(fx.kind))
            {
                mRegistry->TryGetComponents<fg::ParticleEmitterComponent>(
                    entity, [&](fg::ParticleEmitterComponent &emitter) { emitter.playing = false; });
            }
        });

    // A status that came back gets its active emitter again.
    for(const fr::Entity entity : reactivated)
    {
        mRegistry->TryGetComponents<StatusFxInstance>(entity, [&](StatusFxInstance &fx) {
            const Emitting config = Config(fx.kind, false);
            mRegistry->TryGetComponents<fg::ParticleEmitterComponent>(
                entity, [&](fg::ParticleEmitterComponent &emitter) {
                    emitter.runtime = config.emitter;
                    emitter.playing = config.playing;
                });
        });
    }

    for(const fr::Entity entity : toDestroy)
    {
        if(mRegistry->HasComponent<StatusFxInstance>(entity))
        {
            mRegistry->DestroyEntity(entity);
        }
    }
}
