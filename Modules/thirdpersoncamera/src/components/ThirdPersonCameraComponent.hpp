#pragma once

#include <Frigga/ECS/Components/EntityRef.hpp>
#include <Freyr/Freyr.hpp>
#include <Freya/Math/Math.hpp>

#include <string>

struct ThirdPersonCameraComponent
{
    fg::EntityRef target {};
    fra::Vec3     pivotOffset {0.0f, 1.4f, 0.0f};

    float distance    = 6.0f;
    float minDistance = 1.5f;
    float maxDistance = 14.0f;
    /// Signed fraction of zoom distance. Positive places the camera on the right.
    float shoulderRatio    = 0.0f;
    float aimShoulderRatio = 0.15f;
    bool  inputBlocked = false;
    bool  aiming           = false;
    float aimBlend         = 0.0f;

    float yaw      = 0.0f;
    float pitch    = 18.0f;
    float minPitch = -35.0f;
    float maxPitch = 70.0f;

    /// Probe radius for physics SphereCast (keeps the lens out of geometry).
    float collisionRadius  = 0.25f;
    bool  collideWithWorld = true;

    std::string lookXAxis = "LookX";
    std::string lookYAxis = "LookY";
    std::string zoomAxis  = "Zoom";
};
