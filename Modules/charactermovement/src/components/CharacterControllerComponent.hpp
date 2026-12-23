#pragma once

#include "MovementStamina.hpp"
#include <Freyr/Freyr.hpp>
#include <Freya/Math/Math.hpp>

struct CharacterControllerComponent
{
    float maxSlopeDegrees = 45.0f;
    /// When true, locomotion systems skip WASD / AI drive.
    bool locomotionLocked = false;
    bool throwAiming = false;
    Locomotion::MovementStamina movementStamina {};
    bool throwReleasing = false;
    /// Confirmed horizontal throw direction, only until the ball leaves the hand.
    fra::Vec2 throwFacing {0.f};
};
