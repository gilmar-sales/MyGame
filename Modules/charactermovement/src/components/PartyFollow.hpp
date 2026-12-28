#pragma once

#include "LocomotionSpeeds.hpp"

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>

/// The party Pokémon walking behind the trainer while the trainer is in control.
namespace PartyFollow
{
    /// Entity name of the Pokémon while it follows; the controlled body is "Player".
    inline constexpr std::string_view kName = "Follower";

    /// Collision layer of party Pokémon, so camera and throw queries can look past them.
    inline constexpr std::uint8_t  kLayer     = 2;
    inline constexpr std::uint16_t kQueryMask = static_cast<std::uint16_t>(~(1u << kLayer));

    inline constexpr float kDistance    = 2.0f;  ///< Wanted gap to the trainer; stands once this close.
    inline constexpr float kStart       = 2.2f;  ///< Starts moving again beyond this.
    inline constexpr float kSprintStart = kDistance + .5f; ///< Runs when this far behind.
    inline constexpr float kSprintStop  = kDistance + .3f;
    inline constexpr float kKeepPace    = 1.6f; ///< Keeps walking down to this while the trainer walks.
    inline constexpr float kLeaderMoves = 0.3f; ///< units/s above which the trainer is on the move.
    inline constexpr float kLost        = 30.0f; ///< Too far behind: reappear by the trainer.
    inline constexpr float kStuckTime   = 2.0f;  ///< Seconds pushing without getting anywhere.
    /// Ground to cover within that time; scraping along a hedge covers less.
    inline constexpr float kProgress    = 1.5f;

    struct State
    {
        bool      moving    = false;
        bool      sprinting = false;
        float     stuckTime = 0.f;
        fra::Vec2 anchor {0.f};
    };

    struct Step
    {
        fra::Vec2 heading {0.f}; ///< World XZ direction, zero to stand.
        bool      sprint   = false;
        bool      teleport = false;
        float     pace     = 1.f; ///< Fraction of the walk speed, when not sprinting.
    };

    /// Walks towards @p waypoint; @p distance is what is left to the trainer along the route,
    /// so a wall in between counts as far even when the straight line is short.
    inline Step Follow(State &state, fra::Vec2 follower, fra::Vec2 waypoint, float distance,
                       float dt, float leaderSpeed = 0.f)
    {
        // While the trainer moves, match them instead of catching up, stopping and restarting.
        const bool  together = leaderSpeed > kLeaderMoves;
        const float walk     = kPokemonSpeeds.walk;
        const bool      wasMoving = state.moving;
        state.moving    = distance > (together ? (state.moving ? kKeepPace : kDistance)
                                               : (state.moving ? kDistance : kStart));
        state.sprinting = state.moving && (distance > (state.sprinting ? kSprintStop : kSprintStart) ||
                                           leaderSpeed > walk + .3f);

        if(!state.moving || !wasMoving || fra::Length(follower - state.anchor) > kProgress)
        {
            state.anchor    = follower;
            state.stuckTime = 0.f;
        }
        else
        {
            state.stuckTime += dt;
        }

        if(distance > kLost || state.stuckTime >= kStuckTime)
        {
            state = {};
            return {.teleport = true};
        }
        if(!state.moving)
        {
            return {};
        }
        const fra::Vec2 to     = waypoint - follower;
        const float     length = fra::Length(to);
        return {.heading = length > 1e-4f ? to / length : fra::Vec2 {0.f},
                .sprint  = state.sprinting,
                // A little faster than the trainer when behind, a little slower when close.
                .pace    = together ? std::clamp((leaderSpeed + distance - kDistance) / walk, .4f, 1.f)
                                    : 1.f};
    }

    /// Straight line to the trainer.
    inline Step Follow(State &state, fra::Vec2 follower, fra::Vec2 leader, float dt)
    {
        return Follow(state, follower, leader, fra::Length(leader - follower), dt);
    }
} // namespace PartyFollow
