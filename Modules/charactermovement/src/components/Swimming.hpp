#pragma once

// Pure swimming rules: when a body starts/stops swimming and how it floats. "Submersion" is
// the depth of the body origin (its feet) below the water surface.

#include <algorithm>

namespace Swimming
{
    struct Profile
    {
        float enterDepth; ///< Wading turns into swimming at this submersion.
        float exitDepth;  ///< Standing on the bottom at or above this depth walks again.
        float idleImmersion; ///< Floating submersion while treading water (upright pose).
        float moveImmersion; ///< Floating submersion while swimming (horizontal pose).
    };

    /// The same depths as fractions of the body height, so they follow any change of size.
    struct Proportions
    {
        float enter;
        float exit;
        float idle;
        float move;
    };

    /// Humanoid: treads water at the shoulders and swims with the neck out. The depths are
    /// high so that treading water never happens where the feet reach the bottom too soon.
    inline constexpr Proportions kTrainer {
        .enter = 0.72f, .exit = 0.66f, .idle = 0.72f, .move = 0.47f};

    /// Controlled Pokémon (round body).
    inline constexpr Proportions kPokemon {
        .enter = 0.65f, .exit = 0.5f, .idle = 0.5f, .move = 0.45f};

    /// Depths in metres for a body whose top is @p height above its origin (its feet).
    [[nodiscard]] constexpr Profile ForHeight(const Proportions &p, float height)
    {
        return {.enterDepth    = p.enter * height,
                .exitDepth     = p.exit * height,
                .idleImmersion = p.idle * height,
                .moveImmersion = p.move * height};
    }

    /// Below this submersion the body is out of the water, whatever it stands on.
    constexpr float kClearDepth = 0.1f;
    /// A body rising faster than this is jumping out and does not start swimming again yet.
    constexpr float kMaxEntryRise = 1.0f;

    constexpr float kSpring  = 5.0f;  ///< (m/s) per metre of float error.
    constexpr float kMaxRise = 3.0f;
    constexpr float kMaxSink = 2.0f;
    constexpr float kDrag    = 20.0f; ///< m/s^2 toward the wanted speed; absorbs dives.

    [[nodiscard]] inline bool Update(bool swimming, float submersion, bool grounded,
                                     float verticalSpeed, const Profile &p)
    {
        if(swimming)
        {
            return submersion >= kClearDepth && !(grounded && submersion <= p.exitDepth);
        }
        return submersion >= p.enterDepth && verticalSpeed <= kMaxEntryRise;
    }

    /// New vertical velocity for a floating body.
    [[nodiscard]] inline float FloatVelocity(float verticalSpeed, float submersion,
                                             float immersion, float dt)
    {
        const float wanted = std::clamp((submersion - immersion) * kSpring, -kMaxSink, kMaxRise);
        const float step   = kDrag * std::max(dt, 0.0f);
        return verticalSpeed + std::clamp(wanted - verticalSpeed, -step, step);
    }
} // namespace Swimming
