#pragma once

#include "components/Locomotion.hpp"
#include "MovementStamina.hpp"

namespace Locomotion
{
    struct SprintDash
    {
        static constexpr float duration = 0.16f;
        static constexpr float speed = 18.f;

        float timeLeft = 0.f;
        fra::Vec2 direction {0.f};

        // Sample button edges, never held frames. Capture world-space input on the press.
        float Step(bool pressed, Mode mode, fra::Vec2 intent, float dt, MovementStamina &budget)
        {
            if(mode != Mode::Ground)
            {
                timeLeft = 0.f;
                return 0.f;
            }
            if(pressed && timeLeft <= 0.f && HasLength(intent) &&
               budget.available >= MovementStamina::dashCost)
            {
                budget.spent += MovementStamina::dashCost;
                direction = fra::Normalize(intent);
                timeLeft = duration;
            }
            if(timeLeft <= 0.f || dt <= 0.f)
                return 0.f;

            // Only spend the remaining fraction of the last physics tick at dash speed.
            const float fraction = std::min(timeLeft, dt) / dt;
            timeLeft = std::max(0.f, timeLeft - dt);
            budget.dashing = true;
            return fraction;
        }
    };
}
