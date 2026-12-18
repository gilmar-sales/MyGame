#pragma once

#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>

struct PartyThrow
{
    enum class Phase { Idle, Wheel, Aim, Charge, Windup, Flight };
    Phase phase = Phase::Idle;
    int slot = -1;
    glm::vec2 cursor {};
    float power = 0.f;
    float windupTime = 0.f;
    float progress = 0.f;
    glm::vec3 origin {}, landing {};
    bool valid = false;

    bool busy() const { return phase != Phase::Idle; }
    bool aiming() const { return phase == Phase::Aim || phase == Phase::Charge; }

    // Clockwise from twelve o'clock, in screen coordinates.
    static constexpr float sector = 3.14159265f / 3.f;
    void point(glm::vec2 delta)
    {
        cursor += delta / 12.f;
        cursor /= std::max(1.f, glm::length(cursor));
        slot = glm::length(cursor) < .18f ? -1 :
            (6 + int(std::round(std::atan2(cursor.x, -cursor.y) / sector))) % 6;
    }

    // The fingers open between frames 5 and 6 of the 24 fps release clips.
    void advanceWindup(float dt, float clipTime)
    {
        windupTime += dt;
        if(clipTime >= .23f || windupTime >= .45f) phase = Phase::Flight;
    }

    float range() const { return 2.f + 14.f * power; }
    void charge(float dt) { power = std::clamp(power + dt / 1.2f, 0.f, 1.f); }

    glm::vec3 position(float t) const
    {
        auto p = glm::mix(origin, landing, t);
        p.y += 4.f * t * (1.f - t) * (1.f + 2.f * power);
        return p;
    }
};
