#pragma once

#include "Locomotion.hpp"

/// Optional per-entity physical locomotion multipliers (species profile for a controlled
/// Pokémon). Without it the shared defaults apply. Only physical limits live here; AI
/// preferences stay on the wild AI component.
struct LocomotionTuning
{
    float accelMul = 1.0f;
    float brakeMul = 1.0f;
    float turnMul  = 1.0f;

    [[nodiscard]] Locomotion::Profile Profile() const { return {accelMul, brakeMul, turnMul}; }
};
