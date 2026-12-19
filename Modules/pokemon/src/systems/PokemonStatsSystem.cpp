#include "systems/PokemonStatsSystem.hpp"

#include "components/PokemonComponents.hpp"
#include "data/Experience.hpp"
#include "data/PokemonCatalog.hpp"
#include "data/StatFormulas.hpp"
#include "systems/PokemonStatCalc.hpp"

#include <algorithm>

PokemonStatsSystem::PokemonStatsSystem(const skr::Arc<fr::Registry> &registry)
    : fr::System(registry)
{
}

void PokemonStatsSystem::Update(float)
{
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity, PokemonIdentity &identity, PokemonIVs &ivs, PokemonStats &stats,
            PokemonTypes &types, PokemonVitals &vitals) {
            if(!stats.dirty && vitals.initialized)
            {
                return;
            }

            identity.experience = Experience::Normalize(identity.level, identity.experience);
            const SpeciesDef *species = PokemonStatCalc::Recalculate(identity, ivs, stats, types);
            if(species == nullptr)
            {
                return;
            }

            const int level = static_cast<int>(std::clamp<std::int64_t>(identity.level, 1, 100));
            const float newMaxHp = static_cast<float>(stats.hp);
            const float newMaxStamina = CalcMaxStamina(species->baseStamina, level);
            if(!vitals.initialized)
            {
                vitals.maxHp      = newMaxHp;
                vitals.hp         = newMaxHp;
                vitals.maxStamina = newMaxStamina;
                vitals.stamina    = newMaxStamina;
                vitals.initialized = true;
                vitals.knockedOut  = false;
            }
            else
            {
                const float hpRatio =
                    vitals.maxHp > 0.0f ? vitals.hp / vitals.maxHp : 1.0f;
                const float staminaRatio =
                    vitals.maxStamina > 0.0f ? vitals.stamina / vitals.maxStamina : 1.0f;
                vitals.maxHp      = newMaxHp;
                vitals.maxStamina = newMaxStamina;
                vitals.hp         = std::clamp(newMaxHp * hpRatio, 0.0f, newMaxHp);
                vitals.stamina =
                    std::clamp(newMaxStamina * staminaRatio, 0.0f, newMaxStamina);
            }
        });
}
