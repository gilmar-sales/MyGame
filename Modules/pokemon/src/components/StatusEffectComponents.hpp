#pragma once

#include "data/StatusEffectKind.hpp"

#include <cstdint>
#include <vector>

/// One active status on a Pokémon. Periodic effects (Burn, Poison) apply `intensity` damage
/// every `interval` seconds, once per stack.
struct StatusEffectInstance
{
    StatusEffectKind kind      = StatusEffectKind::Burn;
    float            duration  = 0.0f; // total seconds, for the radial mask in the HUD
    float            remaining = 0.0f; // seconds left
    float            interval  = 1.0f; // seconds between periodic applications (0 = none)
    float            tick      = 0.0f; // accumulator towards the next application
    float            intensity = 0.0f; // fraction of max HP per application, per stack
    std::int64_t     source    = -1;   // attacker entity, -1 when unknown
    std::int64_t     stacks    = 1;
    std::int64_t     maxStacks = 1;
};

/// Status effects on the Pokémon that is currently simulated (field) or stored in a party slot.
struct PokemonEffects
{
    std::vector<StatusEffectInstance> active;
};
