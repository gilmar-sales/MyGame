#pragma once

#include "components/PokemonComponents.hpp"
#include "data/PokemonCatalog.hpp"

#include <Frigga/Macro.hpp>

#include <Freyr/Freyr.hpp>

#include <Freya/Math/Math.hpp>

#include <cstdint>
#include <string>

// Runtime VFX for scripted moves (Leech Seed anchor + drain orbs, ...)
struct LeechSeedAnchor
{
    std::int64_t target = -1;
    std::int64_t source = -1;
    /// Previous leechSeedTick sample used to detect the drain pulse.
    float orbTimer = 0.0f;
    float pulse    = 0.0f;
};

/// Transient homing orb: flies victim -> caster, purely visual.
/// Damage/heal is applied by the DoT owner (StatusEffectSystem); this only shows it.
struct LeechDrainOrb
{
    std::int64_t caster = -1;
    std::int64_t victim = -1;
    float        t      = 0.0f;
    float        duration = 0.45f;
};

/// Kind of a transient combat effect (MoveFxSystem creates it, MoveFxRenderSystem draws it).
enum class MoveFxKind : std::uint8_t
{
    ScratchSlash,
    ScratchMiss,
    TackleDust,
    TackleStar,
    HeadbuttRing,
    BubblePop,
    BubbleFade,
    LeafBurst,
    LeechPulse,
    EmberBurst,
    PoisonBurst,
    WaterBeam,
    FlameBeam,
    SolarCharge,
    SolarBeam,
    VineWhip,
    BurnPulse,
    PoisonPulse,
    HealFlash,
    /// Particles only (beam splash); nothing is drawn by MoveFxRenderSystem.
    Impact,
    DamageNumber,
    BeakJab,
    WingSweep,
    WindRing,
    SandBurst,
    MoveArt,
};

/// Lifetime-bound combat effect. Its entity may also carry a ParticleEmitterComponent that
/// stops at `emitUntil` while the entity lives until `duration`.
struct MoveFxInstance
{
    MoveFxKind kind      = MoveFxKind::ScratchSlash;
    /// Entity whose death cancels the effect. -1 = none.
    std::int64_t owner   = -1;
    /// When true the origin is re-read from `owner` every frame (plus `followOffset`).
    bool       follow    = false;
    fra::Vec3  followOffset {0.0f};
    fra::Vec3  origin {0.0f};
    fra::Vec3  dir {0.0f, 0.0f, 1.0f};
    fra::Vec3  end {0.0f};
    fra::Vec3  normal {0.0f, 1.0f, 0.0f};
    /// Beam length from origin along dir (beams only).
    float      length     = 0.0f;
    float      beamWidth  = 0.0f;
    float      age        = 0.0f;
    float      duration   = 0.3f;
    float      emitUntil  = 0.0f;
    /// Vine whip: age when the whip resolved (contact or miss). Negative while still winding up.
    float      releaseAge = -1.0f;
    fra::Vec2  vinePhases {0.0f}; // Independent, stable phase per vine for this cast.
    bool       hit        = false;
    // Damage labels live independently of the victim, including on knockout.
    std::int64_t damageTarget = -1;
    std::int64_t damageSource = -1;
    std::size_t damageMove = 0;
    float damage = 0.f;
    bool critical = false;
    // Only catalog ids (static storage), never a view into the event queue.
    std::string_view moveId {};
};

/// Persistent status visual on a Pokémon (Burn, Poison, Stun, reserved previews).
/// Owned by StatusFxSystem and removed when the status ends or the owner is knocked out.
struct StatusFxInstance
{
    StatusEffectKind kind     = StatusEffectKind::Burn;
    std::int64_t     owner    = -1;
    float            age      = 0.0f;
    /// Seconds since the status ended; negative while the status is active.
    float            leaveAge = -1.0f;
};
