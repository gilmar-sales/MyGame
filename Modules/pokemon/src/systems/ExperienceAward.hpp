#pragma once

#include "components/PokemonComponents.hpp"
#include "components/PokemonParty.hpp"
#include "components/TrainerComponents.hpp"
#include "data/Experience.hpp"
#include "data/PokemonCatalog.hpp"
#include "data/StatFormulas.hpp"
#include "systems/PokemonStatCalc.hpp"

#include <Freyr/Freyr.hpp>

#include <algorithm>
#include <cstdint>
#include <string>

/// Grants battle experience to the player's field Pokémon when it knocks out a wild one.
namespace ExperienceAward
{
    /// Adds @p amount to one Pokémon and, on level up, recalculates its stats. Like the main
    /// series, the max HP / stamina gained on level up is also added to the current values.
    /// Returns the number of levels gained.
    inline int Apply(PokemonIdentity &identity, const PokemonIVs &ivs, PokemonStats &stats,
                     PokemonTypes &types, PokemonVitals &vitals, std::int64_t amount)
    {
        const Experience::Gain gain = Experience::Add(identity.level, identity.experience, amount);
        identity.experience = gain.experience;
        if(gain.levelsUp == 0)
        {
            return 0;
        }

        identity.level = gain.level;
        const SpeciesDef *species = PokemonStatCalc::Recalculate(identity, ivs, stats, types);
        if(species == nullptr)
        {
            stats.dirty = true;
            return gain.levelsUp;
        }
        const float maxHp      = static_cast<float>(stats.hp);
        const float maxStamina = CalcMaxStamina(species->baseStamina, static_cast<int>(gain.level));
        if(!vitals.knockedOut)
        {
            vitals.hp      = std::clamp(vitals.hp + (maxHp - vitals.maxHp), 0.f, maxHp);
            vitals.stamina = std::clamp(vitals.stamina + (maxStamina - vitals.maxStamina), 0.f, maxStamina);
        }
        vitals.maxHp      = maxHp;
        vitals.maxStamina = maxStamina;
        return gain.levelsUp;
    }

    [[nodiscard]] inline std::string NameOf(const PokemonIdentity &identity)
    {
        if(!identity.nickname.empty()) return identity.nickname;
        const SpeciesDef *species = FindSpecies(identity.speciesId);
        return species && !species->displayName.empty() ? species->displayName : identity.speciesId;
    }

    /// Credits the knockout of @p defeated to @p attacker. Only the player's living field
    /// Pokémon earns experience (the trainer and other wild Pokémon do not). Must run serially.
    inline void OnKnockout(fr::Registry &registry, fr::Entity defeated, fr::Entity attacker)
    {
        if(attacker == fr::NullEntity || !registry.HasComponent<PlayerTag>(attacker) ||
           !registry.HasComponent<PokemonIdentity>(attacker) ||
           !registry.HasComponent<PokemonIdentity>(defeated))
        {
            return;
        }

        std::int64_t amount = 0;
        registry.TryGetComponents<PokemonIdentity>(defeated, [&](PokemonIdentity &foe) {
            const SpeciesDef *species = FindSpecies(foe.speciesId);
            amount = Experience::Yield(species ? species->baseExp : 64, foe.level);
        });

        std::string notice;
        registry.TryGetComponents<PokemonIdentity, PokemonIVs, PokemonStats, PokemonTypes, PokemonVitals>(
            attacker, [&](PokemonIdentity &identity, PokemonIVs &ivs, PokemonStats &stats,
                          PokemonTypes &types, PokemonVitals &vitals) {
                if(vitals.knockedOut) return;
                const int levels = Apply(identity, ivs, stats, types, vitals, amount);
                notice = NameOf(identity) +
                         (levels > 0 ? " subiu para o Lv." + std::to_string(identity.level) + "!"
                                     : " ganhou " + std::to_string(amount) + " EXP.");
            });
        if(notice.empty()) return;

        const auto trainer = registry.CreateQuery()->First<TrainerTag>();
        if(!trainer.has_value()) return;
        registry.TryGetComponents<PokemonParty>(trainer.value(), [&](PokemonParty &party) {
            party.notice      = std::move(notice);
            party.noticeTimer = 2.5f;
        });
    }
} // namespace ExperienceAward
