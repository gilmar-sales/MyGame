#pragma once

#include <Freya/Math/Math.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>

/// Every status a Pokémon can carry. Only effects marked `implemented` in the table below
/// change gameplay; the others are reserved ids that the HUD can already display.
/// Leech Seed keeps its link state in PokemonStatus (see LeechSeedFxSystem); the enum entry
/// exists so the HUD and the table treat it like the other effects.
enum class StatusEffectKind : std::uint8_t
{
    Burn,
    Poison,
    Stun,
    LeechSeed,
    Paralysis,
    Freeze,
    Sleep,
    Confusion,
    Slow,
    Regeneration,
    AccuracyDown,
    Count,
};

struct StatusEffectInfo
{
    std::string_view name;
    std::string_view abbrev;
    fra::Vec4        color;
    /// Relative to Resources/. Missing files fall back to a solid chip in the HUD.
    std::string_view iconPath;
    /// Timers stop while the Pokémon waits in the party (it is not simulated there).
    bool keepsInReserve;
    /// The effect is removed when the Pokémon leaves the field.
    bool clearsOnSwitch;
    /// Gameplay behaviour exists for this effect.
    bool implemented;
};

[[nodiscard]] inline const StatusEffectInfo &StatusEffectInfoFor(StatusEffectKind kind)
{
    static const StatusEffectInfo kInfo[] = {
        // Burn: periodic damage and a cut to physical attack.
        {"Burn", "BRN", {0.93f, 0.42f, 0.13f, 1.0f}, "Textures/UI/Status/burn.png", true, false, true},
        // Poison: periodic damage.
        {"Poison", "PSN", {0.63f, 0.31f, 0.80f, 1.0f}, "Textures/UI/Status/poison.png", true, false, true},
        // Stun: short lock on actions. The lock itself lives in PokemonStatus::stunTimer.
        {"Stun", "STN", {0.98f, 0.82f, 0.20f, 1.0f}, "Textures/UI/Status/stun.png", false, true, true},
        // Leech Seed: drains the target and heals the caster. Link state is in PokemonStatus.
        {"Leech Seed", "LS", {0.35f, 0.75f, 0.35f, 1.0f}, "Textures/UI/Status/leech_seed.png", false, true, true},
        {"Paralysis", "PAR", {0.95f, 0.85f, 0.25f, 1.0f}, "Textures/UI/Status/paralysis.png", true, false, false},
        {"Freeze", "FRZ", {0.55f, 0.85f, 0.95f, 1.0f}, "Textures/UI/Status/freeze.png", true, false, false},
        {"Sleep", "SLP", {0.45f, 0.45f, 0.60f, 1.0f}, "Textures/UI/Status/sleep.png", true, false, false},
        {"Confusion", "CNF", {0.90f, 0.45f, 0.70f, 1.0f}, "Textures/UI/Status/confusion.png", true, false, false},
        {"Slow", "SLW", {0.40f, 0.50f, 0.70f, 1.0f}, "Textures/UI/Status/slow.png", true, false, false},
        {"Regeneration", "RGN", {0.95f, 0.50f, 0.65f, 1.0f}, "Textures/UI/Status/regeneration.png", true, false, false},
        {"Accuracy Down", "ACC-", {0.91f, 0.71f, 0.36f, 1.f}, "", false, true, true},
    };
    static_assert(sizeof(kInfo) / sizeof(kInfo[0]) == static_cast<std::size_t>(StatusEffectKind::Count),
                  "StatusEffectInfo table must cover every StatusEffectKind");
    return kInfo[static_cast<std::size_t>(kind)];
}
