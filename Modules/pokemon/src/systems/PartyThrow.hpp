#pragma once

#include "components/Inventory.hpp"
#include "systems/CaptureSequence.hpp"
#include <Freyr/Freyr.hpp>
#include <Freya/Math/Math.hpp>
#include <algorithm>
#include <cmath>

// One press has one owner, even when recall transfers control before key-up.
struct PartyButton
{
    enum class Action { None, Wheel, Recall };
    bool wheelHeld = false;
    bool recallHeld = false;

    // The trainer opens the wheel; a Pokémon in control can only be recalled.
    Action update(bool wheelDown, bool recallDown, bool trainerControlled, bool bagOpen)
    {
        const bool wheel = wheelDown && !wheelHeld;
        const bool recall = recallDown && !recallHeld;
        wheelHeld = wheelDown;
        recallHeld = recallDown;
        if(bagOpen) return Action::None;
        if(trainerControlled) return wheel ? Action::Wheel : Action::None;
        return recall ? Action::Recall : Action::None;
    }
};

struct PartyThrow
{
    enum class Phase { Idle, Wheel, Aim, Charge, Windup, Flight, Resolving };
    Phase phase = Phase::Idle;
    int slot = -1;
    fra::Vec2 cursor {};
    Bag::Stack ball {};
    float wheelTime = 0.f;
    bool scrolled = false;
    bool wildTarget = false;
    CaptureSequence capture {};
    fr::EntityHandle captureTarget {};
    /// Wild the released Pokémon will challenge on landing (empty for a plain landing).
    fr::EntityHandle opponent {};
    fra::Vec3 targetScale {1.f};
    bool capturing() const { return slot < 0 && ball.count > 0; }
    bool showWheel() const { return scrolled || wheelTime >= .15f; }
    void wheelInput(float dt, fra::Vec2 delta, int scroll)
    {
        wheelTime += dt;
        if(scroll)
        {
            scrolled = true;
            slot = -1;
            cursor = {};
        }
        else if(!scrolled || fra::Length(delta) > .5f) point(delta);
    }

    float power = 0.f;
    float windupTime = 0.f;
    float progress = 0.f;
    /// The ball flies from origin to landing; a released Pokémon then stands at spawn, the
    /// floor under the landing (they differ when the throw ends in the air or on a wall).
    fra::Vec3 origin {}, landing {}, spawn {};
    bool valid = false;

    bool busy() const { return phase != Phase::Idle; }
    bool aiming() const { return phase == Phase::Aim || phase == Phase::Charge; }

    // Clockwise from twelve o'clock, in screen coordinates.
    static constexpr float sector = 3.14159265f / 3.f;
    void point(fra::Vec2 delta)
    {
        cursor += delta / 12.f;
        cursor /= std::max(1.f, fra::Length(cursor));
        slot = fra::Length(cursor) < .18f ? -1 :
            (6 + int(std::round(std::atan2(cursor.x, -cursor.y) / sector))) % 6;
    }

    // The fingers open between frames 5 and 6 of the 24 fps release clips.
    void advanceWindup(float dt, float clipTime)
    {
        windupTime += dt;
        if(clipTime >= .23f || windupTime >= .45f) phase = Phase::Flight;
    }

    float range() const { return 3.f + 47.f * power; }
    void charge(float dt) { power = std::clamp(power + dt / 1.2f, 0.f, 1.f); }

    fra::Vec3 position(float t) const
    {
        auto p = fra::Mix(origin, landing, t);
        // Low, nearly flat arc: peaks about 35 cm above the straight line.
        p.y += 4.f * t * (1.f - t) * .35f;
        return p;
    }

    /// Fast flight: 0.2 s at no charge up to 0.3 s at full charge.
    float flightTime() const { return .2f + .1f * power; }
};
