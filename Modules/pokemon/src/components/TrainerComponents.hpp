#pragma once

#include <Freyr/Freyr.hpp>

#include <cstdint>
#include <string>

/// Marks the trainer entity: the character that owns the party and the inventory. It stays
/// the same entity while Pokémon are summoned, switched and recalled.
struct TrainerTag
{
};

struct TrainerIdentity
{
    std::string  name     = "Red";
    /// Relative to Resources/. A missing file falls back to a placeholder portrait.
    std::string  portrait = "Textures/UI/Trainers/red.png";
    std::int64_t level    = 1;
};

/// Trainer health is independent from the Pokémon on the field. Damage and defeat rules for
/// the trainer are not implemented yet; the HUD only displays these values.
struct TrainerVitals
{
    float hp    = 100.0f;
    float maxHp = 100.0f;
    float stamina = 100.f;
    float maxStamina = 100.f;
};
