#pragma once

// Pure animation-sync math shared by the player (TrainerMovementSystem / PokemonMovementSystem) and the wild
// Pokémon (WildLocomotionSystem). Freya math/<cmath> only, so it is unit-testable.

#include <algorithm>
#include <cmath>

namespace LocomotionAnim
{
    /// Playback-rate window for stride-synchronised cycles (Walk / Run / Crouch_Walk).
    /// Outside it the feet slide rather than the clip looking slow-motion or frantic.
    constexpr float kMinRate = 0.75f;
    constexpr float kMaxRate = 1.35f;

    /// Heading error (rad) above which a stationary body plays a turn clip, and below which it
    /// leaves it. Different values so the clip does not flicker around one threshold.
    constexpr float kTurnEnterRad = 1.04719755f; // 60°
    constexpr float kTurnExitRad  = 0.26179939f; // 15°

    /// Intent must be held this long (s) before a Start clip may play, and released this long
    /// before a Stop clip may play, so a one-frame tap or a quick direction change is ignored.
    constexpr float kStartIntentSeconds = 0.08f;
    constexpr float kStopReleaseSeconds = 0.08f;

    /// Rate for a cycle authored for @p referenceSpeed (visual stride length / cycle time),
    /// played while the body moves at @p effectiveSpeed (measured/commanded XZ speed).
    /// Non-finite or non-positive input yields 1 (the authored rate).
    [[nodiscard]] inline float PlaybackRate(float effectiveSpeed, float referenceSpeed,
                                            float minRate = kMinRate, float maxRate = kMaxRate)
    {
        if(!std::isfinite(effectiveSpeed) || !std::isfinite(referenceSpeed) ||
           !(referenceSpeed > 1e-4f) || effectiveSpeed < 0.0f)
        {
            return 1.0f;
        }
        return std::clamp(effectiveSpeed / referenceSpeed, minRate, maxRate);
    }

    /// Side of a turn-in-place: 0 none, +1 positive heading error (yaw increasing), -1 negative.
    /// @p active is the side currently playing (0 if none). Entering needs |error| > enter;
    /// once active the side never flips (so crossing ±180° cannot swap clips) until |error| drops
    /// below exit, which returns 0.
    [[nodiscard]] inline int TurnSide(int active, float signedErrorRad, bool eligible,
                                      float enterRad = kTurnEnterRad,
                                      float exitRad  = kTurnExitRad)
    {
        if(!eligible || !std::isfinite(signedErrorRad))
        {
            return 0;
        }
        const float mag = std::abs(signedErrorRad);
        if(active != 0)
        {
            return mag < exitRad ? 0 : active;
        }
        if(mag > enterRad)
        {
            return signedErrorRad < 0.0f ? -1 : 1;
        }
        return 0;
    }
} // namespace LocomotionAnim
