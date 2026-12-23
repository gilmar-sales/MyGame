#pragma once

#include "MovementStamina.hpp"
#include <Freyr/Freyr.hpp>

struct CharacterControllerComponent
{
    float maxSlopeDegrees = 45.0f;
    /// When true, locomotion systems skip WASD / AI drive.
    bool locomotionLocked = false;
    bool throwAiming = false;
    Locomotion::MovementStamina movementStamina {};
    bool throwReleasing = false;
};
