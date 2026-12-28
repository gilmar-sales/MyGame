#include "systems/MoveFxSystem.hpp"

#include "components/MoveFxComponents.hpp"
#include "components/PokemonComponents.hpp"
#include "data/PokemonCatalog.hpp"
#include "systems/MoveFxBus.hpp"

#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/BillboardComponent.hpp>
#include <Frigga/ECS/Components/ParticleEmitterComponent.hpp>
#include <Frigga/ECS/Components/LightComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <Freya/Core/ParticleEmitter.hpp>
#include <Freya/Asset/Pose.hpp>
#include <Frigga/ECS/Components/AnimatorComponent.hpp>

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include "systems/ElementColor.hpp"
#include <Frigga/ECS/Components/BillboardTextComponent.hpp>
#include <random>
#include <vector>

namespace
{
    // Plain particle burst: @p emitter runs until `emitUntil` and the entity lives `duration`.
    struct Visual
    {
        MoveFxKind    kind      = MoveFxKind::ScratchSlash;
        fra::Vec3     origin {0.0f};
        fra::Vec3     dir {0.0f, 0.0f, 1.0f};
        fra::Vec3     end {0.0f};
        fra::Vec3     normal {0.0f, 1.0f, 0.0f};
        float         duration  = 0.3f;
        float         emitUntil = 0.0f;
        fr::Entity    owner     = fr::NullEntity;
        bool          follow    = false;
        fra::Vec3     followOffset {0.0f};
        float         length    = 0.0f;
        float         beamWidth = 0.0f;
        bool          hit       = false;
        bool          hasEmitter = false;
        fra::ParticleEmitter emitter {};
        std::string_view moveId {};
    };

    fg::ParticleEmitterComponent ToComponent(const fra::ParticleEmitter &emitter, bool playing)
    {
        fg::ParticleEmitterComponent component {};
        component.playing = playing;
        component.runtime = emitter;
        return component;
    }

    [[nodiscard]] bool Alive(fr::Registry &registry, fr::Entity entity)
    {
        if(entity == fr::NullEntity || !registry.HasComponent<PokemonVitals>(entity))
        {
            return false;
        }
        bool alive = false;
        registry.TryGetComponents<PokemonVitals>(entity,
                                                 [&](PokemonVitals &v) { alive = !v.knockedOut; });
        return alive;
    }

    [[nodiscard]] fra::Vec3 WorldPos(fr::Registry &registry, fr::Entity entity)
    {
        return fg::TransformUtil::GetWorldPose(registry, entity).position;
    }

    fr::Entity Spawn(fr::Registry &registry, const Visual &v)
    {
        MoveFxInstance instance;
        instance.kind       = v.kind;
        instance.moveId     = v.moveId;
        instance.owner      = v.owner == fr::NullEntity ? -1 : static_cast<std::int64_t>(v.owner);
        instance.follow     = v.follow && v.owner != fr::NullEntity;
        instance.followOffset = v.followOffset;
        instance.origin     = v.origin;
        instance.dir        = v.dir;
        instance.end        = v.end;
        instance.normal     = v.normal;
        instance.length     = v.length;
        instance.beamWidth  = v.beamWidth;
        instance.duration   = v.duration;
        instance.emitUntil  = v.emitUntil;
        instance.hit        = v.hit;
        if(v.kind == MoveFxKind::VineWhip)
        {
            static thread_local std::mt19937 rng {std::random_device {}()};
            std::uniform_real_distribution<float> phase(0.0f, 6.2831853f);
            instance.vinePhases = {phase(rng), phase(rng)};
        }

        fg::ParticleEmitterComponent emitter {};
        if(v.hasEmitter)
        {
            emitter = ToComponent(v.emitter, v.emitUntil > 0.0f);
        }
        if(v.kind == MoveFxKind::FlameBeam)
        {
            return registry.CreateEntity(
                fg::NameComponent {.name = "MoveFx"}, fg::TransformComponent {.position = v.origin},
                instance, fg::LightComponent {.color = {1.f, 0.29f, 0.045f}, .radius = 4.f,
                                              .intensity = 0.f, .castShadows = false});
        }
        return registry.CreateEntity(fg::NameComponent {.name = "MoveFx"},
                                     fg::TransformComponent {.position = v.origin}, instance,
                                     emitter);
    }

    // Native scene billboards persist between fixed simulation steps. Contact art
    // is centered inside the target, so it must remain visible over its mesh.
    void SpawnContact(fr::Registry &registry, fg::AssetRegistry *assets, const Visual &v)
    {
        const bool pop = v.kind == MoveFxKind::BubblePop;
        const char *file = pop ? "Textures/VFX/splash.png" : "Textures/VFX/tackle.png";
        fg::BillboardComponent art;
        art.depthTest = false;
        if(assets)
        {
            if(auto image = assets->LoadTexture(file))
                art.textureId = image->textureId;
        }
        if(!art.textureId)
            art.color = pop ? fra::Vec4(0.3f, 0.85f, 1, 1) : fra::Vec4(1, 0.8f, 0.25f, 1);

        MoveFxInstance fx;
        fx.kind = v.kind;
        fx.origin = v.origin;
        fx.normal = v.normal;
        fx.duration = v.duration;
        fx.emitUntil = v.emitUntil;
        art.size = fra::Vec2(0.74f);
        registry.CreateEntity(fg::NameComponent {.name = "MoveContact"},
                              fg::TransformComponent {.position = v.origin}, fx, art,
                              ToComponent(v.emitter, v.hasEmitter));
    }

    // --- Presets ---------------------------------------------------------------------------

    fra::ParticleEmitter BurstEmitter(fra::Vec3 velocity, fra::Vec3 jitter, float rate,
                                      float lifetime, fra::Vec4 c0, fra::Vec4 c1, float s0,
                                      float s1, fra::BillboardBlend blend)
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
        e.maxParticles   = static_cast<std::uint32_t>(std::clamp(rate * lifetime * 1.5f, 8.0f, 128.0f));
        return e;
    }

    /// Beam of water / fire / grass: starts at the caster, follows it, fixed aim and length.
    Visual BeamVisual(const MoveDef &def, const MoveFxEvent &e, fr::Entity caster, float length,
                      bool hit)
    {
        Visual v;
        v.kind      = FxId(def.id) =="flamethrower" ? MoveFxKind::FlameBeam
                      : FxId(def.id) =="solar_beam" ? MoveFxKind::SolarBeam
                                               : MoveFxKind::WaterBeam;
        v.owner     = caster;
        v.follow    = true;
        v.followOffset = fra::Vec3 {0.0f, 0.9f, 0.0f} + e.dir * 0.4f;
        v.origin    = e.origin;
        v.dir       = e.dir;
        v.length    = length;
        v.beamWidth = e.beamWidth;
        v.hit       = hit;
        v.duration  = v.kind == MoveFxKind::FlameBeam ? 0.5f : 0.3f;
        return v;
    }

    /// Foam / dust where a beam reached a foe. Outlives the caster and draws nothing itself.
    Visual BeamImpact(const MoveDef &def, const MoveFxEvent &e)
    {
        Visual v;
        v.kind       = MoveFxKind::Impact;
        v.origin     = e.end;
        v.normal     = e.normal;
        v.duration   = 0.3f;
        v.emitUntil  = 0.25f;
        v.hasEmitter = true;
        // Water foam; a solar beam's impact reads as green dust.
        const bool grass = FxId(def.id) =="solar_beam";
        v.emitter = BurstEmitter(e.normal * 1.5f, fra::Vec3 {1.2f}, 40.0f, 0.3f,
                                 grass ? fra::Vec4 {0.7f, 1.0f, 0.5f, 0.9f}
                                       : fra::Vec4 {0.85f, 0.95f, 1.0f, 0.9f},
                                 grass ? fra::Vec4 {0.3f, 0.7f, 0.2f, 0.0f}
                                       : fra::Vec4 {0.3f, 0.6f, 1.0f, 0.0f},
                                 0.12f, 0.02f, fra::BillboardBlend::Alpha);
        return v;
    }

    void HandleStart(fr::Registry &registry, const MoveFxEvent &e, const MoveDef &def)
    {
        if(def.id == "earthquake" || def.id == "quick_attack" || def.id == "take_down" ||
           def.id == "glare" || def.id == "body_slam")
        {
            const float duration = def.id == "earthquake" ? def.chargeSec :
                                   std::max(0.18f, def.lungeDuration);
            Spawn(registry, Visual {.kind = MoveFxKind::MoveArt, .origin = e.origin, .dir = e.dir,
                                    .duration = duration, .owner = e.author, .follow = true,
                                    .followOffset = {0, 0.6f, 0}, .moveId = def.id});
            return;
        }
        if(FxId(e.moveId) =="sand_attack")
        {
            Spawn(registry, Visual {.kind = MoveFxKind::SandBurst,
                                    .origin = e.origin - fra::Vec3 {0, 0.38f, 0} + e.dir * 0.32f,
                                    .duration = 0.42f});
        }
        else if(FxId(e.moveId) =="gust")
        {
            Spawn(registry, Visual {.kind = MoveFxKind::WindRing,
                                    .origin = e.origin + e.dir * 0.4f - fra::Vec3 {0, 0.48f, 0},
                                    .normal = {0, 1, 0}, .duration = 0.2f});
        }
        else if(FxId(e.moveId) =="peck" || FxId(e.moveId) =="wing_attack")
        {
            const bool jab = FxId(e.moveId) =="peck";
            Spawn(registry, Visual {.kind = jab ? MoveFxKind::BeakJab : MoveFxKind::WingSweep,
                                    .origin = e.origin, .dir = e.dir, .duration = jab ? 0.15f : 0.28f,
                                    .owner = e.author, .follow = true, .followOffset = {0, 0.55f, 0}});
        }
        else if(FxId(e.moveId) =="tackle")
        {
            Visual v;
            v.kind        = MoveFxKind::TackleDust;
            v.owner       = e.author;
            v.follow      = true;
            v.followOffset = fra::Vec3 {0.0f, 0.1f, 0.0f};
            v.origin      = e.origin;
            v.dir         = e.dir;
            v.duration    = 0.6f;
            v.emitUntil   = 0.16f; // dust stops as the recoil begins
            v.hasEmitter  = true;
            v.emitter     = BurstEmitter(-e.dir * 1.2f + fra::Vec3 {0.0f, 0.15f, 0.0f},
                                         fra::Vec3 {0.3f}, 36.0f, 0.35f, {0.78f, 0.72f, 0.6f, 0.7f},
                                         {0.6f, 0.55f, 0.45f, 0.0f}, 0.12f, 0.3f,
                                         fra::BillboardBlend::Alpha);
            Spawn(registry, v);
        }
        else if(FxId(e.moveId) =="vine_whip")
        {
            Visual v;
            v.kind        = MoveFxKind::VineWhip;
            v.owner       = e.author;
            v.follow      = true;
            // Midpoint of Bulbasaur's 0.78-unit model, measured from the feet.
            v.followOffset = fra::Vec3 {0.0f, 0.39f, 0.0f};
            v.origin      = WorldPos(registry, e.author) + v.followOffset;
            v.dir         = e.dir;
            v.duration    = 1.0f; // safety end if no resolution arrives; ReleaseWhip extends it
            Spawn(registry, v);
        }
        else if(FxId(e.moveId) =="solar_beam")
        {
            // Converging motes: slow particles hovering around the caster during the charge.
            Visual v;
            v.kind        = MoveFxKind::SolarCharge;
            v.owner       = e.author;
            v.follow      = true;
            v.followOffset = fra::Vec3 {0.0f, 0.9f, 0.0f};
            v.origin      = e.origin;
            v.duration    = 1.0f;
            v.emitUntil   = 0.8f;
            v.hasEmitter  = true;
            v.emitter     = BurstEmitter({0.0f, 0.0f, 0.0f}, fra::Vec3 {0.6f}, 30.0f, 0.6f,
                                         {0.75f, 1.0f, 0.5f, 1.0f}, {0.3f, 0.8f, 0.2f, 0.0f},
                                         0.1f, 0.02f, fra::BillboardBlend::Additive);
            v.emitter.shape       = fra::EmitterShape::Sphere;
            v.emitter.shapeRadius = 0.9f;
            v.emitter.drag        = 2.0f;
            Spawn(registry, v);
        }
    }

    void ReleaseWhip(fr::Registry &registry, fr::Entity author, const fra::Vec3 &end, bool hit)
    {
        registry.CreateMutation()->Each([&](fr::Entity, MoveFxInstance &inst) {
            if(inst.kind != MoveFxKind::VineWhip || inst.owner != static_cast<std::int64_t>(author) ||
               inst.releaseAge >= 0.0f)
            {
                return;
            }
            inst.releaseAge = inst.age;
            inst.end        = end;
            inst.hit        = hit;
            // 40 ms hold at full extension, then a 160 ms retract.
            inst.duration = inst.age + 0.2f + 0.02f;
        });
    }

    void HandleContact(fr::Registry &registry, fg::AssetRegistry *assets, const MoveFxEvent &e, const MoveDef &def)
    {
        if(def.delivery == MoveDelivery::Beam)
        {
            const float length = fra::Length(e.end - e.origin);
            Spawn(registry, BeamVisual(def, e, e.author, std::max(0.5f, length), true));
            if(FxId(def.id) !="flamethrower")
                Spawn(registry, BeamImpact(def, e));
            return;
        }

        Visual v;
        v.origin = e.end;
        v.normal = e.normal;
        v.dir    = e.dir;

        if(!def.fxId.empty() && def.delivery == MoveDelivery::Melee)
        {
            v.kind     = MoveFxKind::MoveArt;
            v.moveId   = def.id;
            v.hit      = true;
            v.duration = def.id == "earthquake" ? 0.68f : 0.32f;
            Spawn(registry, v);
            return;
        }
        if(FxId(def.id) =="sand_attack")
        {
            Spawn(registry, Visual {.kind = MoveFxKind::SandBurst, .origin = e.end,
                                    .duration = 0.62f, .hit = true});
            return;
        }
        if(FxId(def.id) =="gust" || FxId(def.id) =="wing_attack")
        {
            v.kind = MoveFxKind::WindRing;
            if(FxId(def.id) =="gust")
                v.normal = {0, 1, 0};
            v.duration = 0.32f;
            v.hit = true;
        }
        else if(FxId(def.id) =="peck")
        {
            v.kind = MoveFxKind::TackleStar;
            v.duration = 0.21f;
        }
        else if(FxId(def.id) =="scratch")
        {
            v.kind     = MoveFxKind::ScratchSlash;
            v.duration = 0.29f;
        }
        else if(FxId(def.id) =="tackle")
        {
            v.kind     = MoveFxKind::TackleStar;
            v.duration = 0.32f;
        }
        else if(FxId(def.id) =="headbutt")
        {
            v.kind        = MoveFxKind::HeadbuttRing;
            v.duration    = 0.3f;
            v.hasEmitter  = true;
            v.emitUntil   = 0.05f; // radial fragments in the first frames of the push
            v.emitter     = BurstEmitter({0.0f, 0.0f, 0.0f}, fra::Vec3 {2.5f}, 90.0f, 0.25f,
                                         {1.0f, 1.0f, 0.85f, 1.0f}, {1.0f, 0.8f, 0.3f, 0.0f},
                                         0.08f, 0.02f, fra::BillboardBlend::Additive);
            v.emitter.shape       = fra::EmitterShape::Sphere;
            v.emitter.shapeRadius = 0.15f;
        }
        else if(FxId(def.id) =="orb")
        {
            v.moveId = def.id;
            v.hit = true;
            const fra::Vec4 tint = ElementColor(def.element);
            v.kind        = MoveFxKind::MoveArt;
            v.duration    = 0.35f;
            v.emitUntil   = 0.08f;
            v.hasEmitter  = true;
            v.emitter     = BurstEmitter(e.normal * 1.2f, fra::Vec3 {1.4f}, 60.0f, 0.3f, tint,
                                         {tint.x, tint.y, tint.z, 0.0f}, 0.1f, 0.02f,
                                         fra::BillboardBlend::Additive);
        }
        else if(FxId(def.id) =="bubble")
        {
            v.kind        = MoveFxKind::BubblePop;
            v.duration    = 0.6f;
            v.hasEmitter  = true;
            v.emitUntil   = 0.05f; // three to five droplets
            v.emitter     = BurstEmitter({0.0f, 0.0f, 0.0f}, fra::Vec3 {0.6f}, 60.0f, 0.5f,
                                         {0.7f, 0.9f, 1.0f, 0.9f}, {0.3f, 0.6f, 1.0f, 0.0f},
                                         0.05f, 0.03f, fra::BillboardBlend::Alpha);
            v.emitter.gravity = {0.0f, -6.0f, 0.0f};
        }
        else if(FxId(def.id) =="razor_leaf")
        {
            v.kind        = MoveFxKind::LeafBurst;
            v.duration    = 0.3f;
            v.hasEmitter  = true;
            v.emitUntil   = 0.05f;
            v.emitter     = BurstEmitter(e.normal * 1.0f, fra::Vec3 {2.8f}, 145.0f, 0.25f,
                                         {0.35f, 1.0f, 0.15f, 1.0f}, {0.15f, 0.5f, 0.1f, 0.0f},
                                         0.06f, 0.01f, fra::BillboardBlend::Alpha);
        }
        else if(FxId(def.id) =="leech_seed")
        {
            // The seed's arrival pulses at the victim's feet.
            v.kind     = MoveFxKind::LeechPulse;
            v.owner    = e.target;
            v.follow   = e.target != fr::NullEntity;
            v.followOffset = fra::Vec3 {0.0f, 0.05f, 0.0f};
            v.duration = 0.35f;
        }
        else if(FxId(def.id) =="ember")
        {
            v.kind        = MoveFxKind::EmberBurst;
            v.duration    = 0.5f;
            v.hasEmitter  = true;
            v.emitUntil   = 0.1f; // fan of sparks, then they fade in the air
            v.emitter     = BurstEmitter(e.normal * 1.5f, fra::Vec3 {1.8f}, 70.0f, 0.35f,
                                         {1.0f, 0.9f, 0.35f, 1.0f}, {1.0f, 0.4f, 0.08f, 0.0f},
                                         0.1f, 0.02f, fra::BillboardBlend::Additive);
        }
        else if(FxId(def.id) =="poison_sting")
        {
            v.kind        = MoveFxKind::PoisonBurst;
            v.duration    = 0.7f;
            v.hasEmitter  = true;
            v.emitUntil   = 0.1f;
            v.emitter     = BurstEmitter({0.0f, 0.2f, 0.0f}, fra::Vec3 {1.0f}, 40.0f, 0.6f,
                                         {0.65f, 0.3f, 0.8f, 0.9f}, {0.35f, 0.1f, 0.5f, 0.0f},
                                         0.1f, 0.04f, fra::BillboardBlend::Alpha);
        }
        else
        {
            return;
        }
        if(v.kind == MoveFxKind::TackleStar ||
           v.kind == MoveFxKind::BubblePop)
            SpawnContact(registry, assets, v);
        else
            Spawn(registry, v);
    }

    void HandleMiss(fr::Registry &registry, const MoveFxEvent &e, const MoveDef &def)
    {
        if(def.delivery == MoveDelivery::Beam)
        {
            Spawn(registry, BeamVisual(def, e, e.author, fra::Length(e.end - e.origin), false));
            return;
        }
        if(def.fxId == "scratch")
        {
            Spawn(registry, Visual {.kind = MoveFxKind::MoveArt, .origin = e.origin + e.dir * 0.54f,
                                    .dir = e.dir, .duration = 0.18f, .moveId = def.id});
        }
        else if(FxId(def.id) =="scratch")
        {
            // Only the short arc in front of the hand.
            Visual v;
            v.kind     = MoveFxKind::ScratchMiss;
            v.origin   = e.origin + e.dir * 0.3f;
            v.normal   = e.dir;
            v.dir      = e.dir;
            v.duration = 0.2f;
            Spawn(registry, v);
        }
        else if(FxId(def.id) =="vine_whip")
        {
            ReleaseWhip(registry, e.author, e.end, false);
        }
    }

    void HandlePulse(fr::Registry &registry, const MoveFxEvent &e)
    {
        if(!Alive(registry, e.target))
        {
            return;
        }
        Visual v;
        v.owner        = e.target;
        v.follow       = true;
        v.followOffset = fra::Vec3 {0.0f, 0.6f, 0.0f};
        v.origin       = WorldPos(registry, e.target) + v.followOffset;
        v.hasEmitter   = true;
        v.duration     = 0.5f;
        v.emitUntil    = 0.15f;

        if(FxId(e.moveId) =="burn")
        {
            v.kind    = MoveFxKind::BurnPulse;
            v.emitter = BurstEmitter({0.0f, 1.2f, 0.0f}, fra::Vec3 {0.3f}, 40.0f, 0.5f,
                                     {1.0f, 0.7f, 0.2f, 1.0f}, {1.0f, 0.25f, 0.05f, 0.0f},
                                     0.12f, 0.03f, fra::BillboardBlend::Additive);
        }
        else if(FxId(e.moveId) =="poison")
        {
            v.kind    = MoveFxKind::PoisonPulse;
            v.emitter = BurstEmitter({0.0f, 0.6f, 0.0f}, fra::Vec3 {0.3f}, 20.0f, 0.9f,
                                     {0.7f, 0.35f, 0.9f, 0.9f}, {0.4f, 0.1f, 0.6f, 0.0f},
                                     0.1f, 0.12f, fra::BillboardBlend::Alpha);
        }
        else if(FxId(e.moveId) =="leech_seed")
        {
            v.kind        = MoveFxKind::LeechPulse;
            v.followOffset = fra::Vec3 {0.0f, 0.05f, 0.0f};
            v.origin       = WorldPos(registry, e.target) + v.followOffset;
            v.duration     = 0.35f;
            v.hasEmitter   = false;
        }
        else
        {
            return;
        }
        Spawn(registry, v);
    }

    void HandleHeal(fr::Registry &registry, const MoveFxEvent &e)
    {
        // Only a real recovery lights the receiver.
        if(e.value <= 0.0f || !Alive(registry, e.target))
        {
            return;
        }
        Visual v;
        v.kind         = MoveFxKind::HealFlash;
        v.owner        = e.target;
        v.follow       = true;
        v.followOffset = fra::Vec3 {0.0f, 0.6f, 0.0f};
        v.origin       = WorldPos(registry, e.target) + v.followOffset;
        v.duration     = 0.4f;
        v.emitUntil    = 0.15f;
        v.hasEmitter   = true;
        v.emitter      = BurstEmitter({0.0f, 0.8f, 0.0f}, fra::Vec3 {0.2f}, 20.0f, 0.5f,
                                      {0.6f, 1.0f, 0.6f, 1.0f}, {0.3f, 0.9f, 0.4f, 0.0f}, 0.1f,
                                      0.03f, fra::BillboardBlend::Additive);
        Spawn(registry, v);
    }

    void ShowDamage(fr::Registry &registry, const MoveFxEvent &e)
    {
        const bool direct = e.phase == MoveFxPhase::Contact;
        if(e.value <= 0.f || (!direct && e.phase != MoveFxPhase::Pulse))
            return;

        const auto target = static_cast<std::int64_t>(e.target);
        const auto source = static_cast<std::int64_t>(e.author);
        const auto moveKey = std::hash<std::string> {}(e.moveId);
        bool merged = false;
        int lane = 0;
        registry.CreateMutation()->Each([&](fr::Entity, MoveFxInstance &fx) {
            if(fx.kind != MoveFxKind::DamageNumber || fx.damageTarget != target)
                return;
            ++lane;
            if(!merged && fx.age < 0.16f && fx.damageMove == moveKey && fx.damageSource == source)
            {
                fx.damage += e.value;
                fx.critical = fx.critical || e.critical;
                merged = true;
            }
        });
        if(merged)
            return;

        const MoveDef *move = FindMove(e.moveId);
        const auto type = move ? move->element : FxId(e.moveId) =="burn" ? ElementType::Fire
                                                                   : ElementType::Poison;
        const auto pos = direct ? e.end : WorldPos(registry, e.target) + fra::Vec3 {0.f, 0.6f, 0.f};
        MoveFxInstance fx;
        fx.kind = MoveFxKind::DamageNumber;
        fx.origin = pos;
        fx.duration = 0.82f;
        fx.hit = direct;
        fx.damage = e.value;
        fx.critical = e.critical;
        fx.damageMove = moveKey;
        fx.damageTarget = target;
        fx.damageSource = source;
        fg::BillboardTextComponent label;
        label.color = FxId(e.moveId) =="razor_leaf" ? fra::Vec4 {0.43f, 1.f, 0.22f, 1.f}
                                              : fra::Mix(ElementColor(type), fra::Vec4(1.f), 0.38f);
        label.borderWidth = 0.85f;
        label.align = fra::BillboardAlign::Screen;
        label.offset.y = 0.92f + 0.32f * (lane % 3);
        registry.CreateEntity(fg::NameComponent {.name = "Damage"}, fg::TransformComponent {.position = pos},
                              fx, label);
    }

    void Handle(fr::Registry &registry, fg::AssetRegistry *assets, const MoveFxEvent &e)
    {
        switch(e.phase)
        {
        case MoveFxPhase::Start:
            if(const MoveDef *def = FindMove(e.moveId); def != nullptr)
            {
                HandleStart(registry, e, *def);
            }
            break;
        case MoveFxPhase::Contact:
            if(const MoveDef *def = FindMove(e.moveId); def != nullptr)
            {
                if(FxId(e.moveId) =="vine_whip")
                {
                    ReleaseWhip(registry, e.author, e.end, true);
                }
                else
                {
                    HandleContact(registry, assets, e, *def);
                }
            }
            break;
        case MoveFxPhase::Miss:
            if(const MoveDef *def = FindMove(e.moveId); def != nullptr)
            {
                HandleMiss(registry, e, *def);
            }
            break;
        case MoveFxPhase::Expire:
            if(FxId(e.moveId) =="bubble")
            {
                Visual v;
                v.kind     = MoveFxKind::BubbleFade;
                v.origin   = e.end;
                v.normal   = {0.0f, 1.0f, 0.0f};
                v.duration = 0.2f;
                Spawn(registry, v);
            }
            break;
        case MoveFxPhase::Pulse:
            HandlePulse(registry, e);
            break;
        case MoveFxPhase::Heal:
            HandleHeal(registry, e);
            break;
        }
    }
} // namespace

MoveFxSystem::MoveFxSystem(const skr::Arc<fr::Registry> &registry,
                           const skr::Arc<fg::AssetRegistry> &assets)
    : fr::System(registry), mAssets(assets) {}

void MoveFxSystem::Update(float deltaTime)
{
    // The GPU skins the body, but a child light needs the tail joint in model space.
    if(mAssets)
    {
        mRegistry->CreateMutation()->Each(
            [&](fr::Entity entity, fg::LightComponent &light,
                fg::TransformComponent &transform, fg::NameComponent &name) {
                if(name.name != "CharmanderTailFlame")
                    return;
                const auto parent = mRegistry->GetParent(entity);
                if(parent == fr::NullEntity)
                    return;
                mRegistry->TryGetComponents<fg::AnimatorComponent>(parent, [&](fg::AnimatorComponent &anim) {
                    const auto *model = mAssets->FindModel(anim.modelSource);
                    if(!model)
                        return;
                    const auto &names = model->skeleton.names;
                    const auto joint = std::find(names.begin(), names.end(), "TailA01");
                    const auto clip = std::find_if(model->clips.begin(), model->clips.end(),
                        [&](const auto &c) { return c.name == anim.clipName; });
                    if(joint == names.end() || clip == model->clips.end())
                        return;

                    static thread_local fra::LocalPose local;
                    static thread_local std::vector<fra::Mat4> global;
                    fra::SampleClipInto(model->skeleton, *clip, anim.timeSec, local, anim.loop);
                    fra::LocalToGlobalInto(model->skeleton, local, global);
                    transform.position = fra::Vec3(global[joint - names.begin()][3]);
                    fg::TransformUtil::MarkDirty(*mRegistry, entity);

                    const float flicker = std::sin(anim.timeSec * 21.f) + 0.5f * std::sin(anim.timeSec * 37.f);
                    light.intensity = 0.48f + 0.055f * flicker;
                });
            });
    }

    // Create visuals first: consumers in this frame see the new instances.
    for(const MoveFxEvent &event : MoveFxBus::Drain())
    {
        ShowDamage(*mRegistry, event);
        Handle(*mRegistry, mAssets.get(), event);
    }

    std::vector<fr::Entity> toDestroy;
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, MoveFxInstance &inst, fg::TransformComponent &transform) {
            inst.age += deltaTime;
            if(inst.kind == MoveFxKind::DamageNumber)
            {
                const float t = std::clamp(inst.age / inst.duration, 0.f, 1.f);
                if(t >= 1.f)
                {
                    toDestroy.push_back(entity);
                    return;
                }
                transform.position.y = inst.origin.y + 0.78f * t * (2.f - t);
                fg::TransformUtil::MarkDirty(*mRegistry, entity);
                mRegistry->TryGetComponents<fg::BillboardTextComponent>(entity, [&](auto &label) {
                    label.text = inst.damage < 1.f ? std::format("-{:.1f}", inst.damage)
                                                  : std::format("-{:.0f}", inst.damage);
                    if(inst.critical)
                        label.text += "!";
                    const float pop = std::sin(3.14159f * std::min(1.f, t * 4.f));
                    label.heightMeters = (inst.hit ? 0.36f : 0.28f) + 0.12f * pop +
                                         (inst.critical ? 0.14f : 0.f);
                    label.borderColor.w = label.color.w = std::min(1.f, (1.f - t) * 3.5f);
                });
                return;
            }
            mRegistry->TryGetComponents<fg::BillboardComponent>(entity, [&](fg::BillboardComponent &art) {
                const float t = std::clamp(inst.age / inst.duration, 0.0f, 1.0f);
                const bool pop = inst.kind == MoveFxKind::BubblePop;
                const float size = pop ? 1.05f : 1.48f;
                art.size = fra::Vec2(size * (0.62f + 0.38f * std::min(1.0f, t * 4)));
                art.color.w = std::min(1.0f, (1 - t) * 1.8f);
            });

            // Owner gone or knocked out: the effect ends now. Contact visuals have no owner
            // and finish on their own.
            if(inst.owner >= 0)
            {
                const auto owner = static_cast<fr::Entity>(inst.owner);
                if(!Alive(*mRegistry, owner))
                {
                    toDestroy.push_back(entity);
                    return;
                }
                if(inst.follow)
                {
                    transform.position = WorldPos(*mRegistry, owner) + inst.followOffset;
                    fg::TransformUtil::MarkDirty(*mRegistry, entity);
                }
            }
            if(inst.kind == MoveFxKind::FlameBeam)
            {
                // Keep the jet anchored at the muzzle while the light follows its hot center.
                if(inst.follow)
                    inst.origin = transform.position;
                const float t = std::clamp(inst.age / 0.075f, 0.f, 1.f);
                const float reach = inst.length * t * t * (3.f - 2.f * t);
                transform.position = inst.origin + inst.dir * (0.56f * reach);
                fg::TransformUtil::MarkDirty(*mRegistry, entity);
                mRegistry->TryGetComponents<fg::LightComponent>(entity, [&](fg::LightComponent &light) {
                    const float fade = std::clamp((inst.duration - inst.age) / 0.12f, 0.f, 1.f);
                    light.radius = 2.f + 0.48f * reach;
                    light.intensity = (5.f + reach) * t * fade * (1.f + 0.08f * std::sin(inst.age * 34.f));
                });
            }
            else
                inst.origin = transform.position;

            if(inst.age >= inst.emitUntil)
            {
                mRegistry->TryGetComponents<fg::ParticleEmitterComponent>(
                    entity, [&](fg::ParticleEmitterComponent &emitter) { emitter.playing = false; });
            }
            if(inst.age >= inst.duration)
            {
                toDestroy.push_back(entity);
            }
        });

    for(const fr::Entity entity : toDestroy)
    {
        if(mRegistry->HasComponent<MoveFxInstance>(entity))
        {
            mRegistry->DestroyEntity(entity);
        }
    }
}
