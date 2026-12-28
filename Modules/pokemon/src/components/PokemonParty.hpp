#pragma once

#include "systems/PartyThrow.hpp"
#include "components/PokemonComponents.hpp"
#include "components/StatusEffectComponents.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

/// Lifecycle of one party position.
///   Empty        no Pokémon in this position
///   Available    stored in the party and ready to be summoned
///   Active       on the field, controlled by the player (its live data is on the entity)
///   KnockedOut   stored with zero HP until healed at a machine
///   Switching    being prepared for a summon/switch; new requests are rejected meanwhile
enum class PartySlotState : std::uint8_t
{
    Empty,
    Available,
    Active,
    KnockedOut,
    Switching,
};

/// A stored Pokémon. Reuses the component structs so the same data drives the entity and the
/// reserve. Only the field entity is simulated; reserves keep their numbers and effects.
struct PartyMember
{
    PartySlotState state = PartySlotState::Empty;
    PokemonIdentity identity;
    PokemonIVs      ivs;
    PokemonStats    stats;
    PokemonTypes    types;
    PokemonVitals   vitals;
    PokemonMoveset  moveset;
    PokemonEffects  effects;
};


/// Six fixed positions owned by the trainer.
struct PokemonParty
{
    static constexpr std::size_t kSlotCount = 6;

    std::array<PartyMember, kSlotCount> slots {};
    /// Position currently on the field, -1 when the trainer is in control.
    std::int64_t activeSlot = -1;

    PartyThrow launch;

    /// The player drives the field Pokémon; otherwise it follows the trainer.
    bool controllingPokemon = false;

    bool trainerControlled() const { return !controllingPokemon; }
    bool pokemonOut() const { return activeSlot >= 0; }

    bool hasRoom() const
    {
        return std::ranges::any_of(slots, [](const PartyMember &m) {
            return m.state == PartySlotState::Empty;
        });
    }

    void confirmWheelCenter()
    {
        if(trainerControlled() && launch.ball.count && hasRoom())
        {
            launch.phase = PartyThrow::Phase::Aim;
            return;
        }
        if(trainerControlled())
        {
            notice = launch.ball.count ? "Equipe cheia." : "Sem bolas para capturar.";
            noticeTimer = 2.f;
        }
        launch = {};
    }

    /// Minimum time between two party commands (summon, switch or recall).
    float switchCooldown = 0.6f;
    float switchTimer    = 0.0f;
    /// Seconds a knocked-out field Pokémon stays on the ground before it is recalled.
    float koRecallDelay  = 8.0f;
    bool nearHealingMachine = false;
    /// Countdown started when the field Pokémon faints; 0 when not counting.
    float koTimer        = 0.0f;

    /// Short feedback line shown under the party list.
    std::string notice;
    float       noticeTimer = 0.0f;
};
