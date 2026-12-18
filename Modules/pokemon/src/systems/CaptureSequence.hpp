#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

struct CaptureSequence
{
    enum class Stage { Open, Close, Shake, Success, Escape, Finished };
    Stage stage = Stage::Open;
    float chance = 0.f;
    float time = 0.f;
    int passed = 0;

    const char *clip() const
    {
        switch(stage)
        {
        case Stage::Open:
        case Stage::Escape: return "Open";
        case Stage::Close: return "Close";
        case Stage::Shake: return "Catch Shake";
        case Stage::Success: return "Catch Success";
        default: return "";
        }
    }

    // Durations in the supplied 30 fps Pokeball.glb, excluding the first key.
    float duration() const
    {
        switch(stage)
        {
        case Stage::Close: return 14.f / 30.f;
        case Stage::Shake: return 26.f / 30.f;
        case Stage::Success: return 37.f / 30.f;
        default: return 18.f / 30.f;
        }
    }

    float visibility() const
    {
        const float t = std::clamp(time / duration() * 2.f - 1.f, 0.f, 1.f);
        if(stage == Stage::Open) return 1.f - t;
        if(stage == Stage::Escape) return t;
        return 0.f;
    }

    template<class Roll>
    void advance(float dt, Roll roll)
    {
        time += dt;
        while(stage != Stage::Finished && time >= duration())
        {
            time -= duration();
            switch(stage)
            {
            case Stage::Open: stage = Stage::Close; break;
            case Stage::Close: stage = Stage::Shake; break;
            case Stage::Shake:
                // Three independent checks multiply back to the displayed probability.
                if(roll() >= std::cbrt(chance)) stage = Stage::Escape;
                else if(++passed == 3) stage = Stage::Success;
                break;
            default: stage = Stage::Finished; break;
            }
        }
    }
};
