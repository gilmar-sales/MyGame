#pragma once

#include <algorithm>

namespace Locomotion
{
    // Movement runs before stamina regeneration and combat. Reserve costs here
    // and settle them against the owner's vitals before moves are checked.
    struct MovementStamina
    {
        static constexpr float sprintRate = 12.f;
        static constexpr float dashCost = 15.f;
        float available = 0.f;
        float spent = 0.f;
        bool exhausted = false;
        bool dashing = false;

        bool Sprint(float dt)
        {
            if(exhausted || available <= spent || dt <= 0.f)
                return false;
            spent = std::min(available, spent + sprintRate * dt);
            exhausted = spent >= available;
            return true;
        }

        void Settle(float &stamina, float maximum, float regen, float dt)
        {
            if(spent > 0.f)
                stamina = std::max(0.f, stamina - spent);
            else if(!dashing)
                stamina = std::min(maximum, stamina + regen * dt);
            available = stamina;
            spent = 0.f;
            dashing = false;
            if(stamina <= 0.f)
                exhausted = true;
            else if(stamina >= std::min(maximum, dashCost))
                exhausted = false;
        }
    };
}
