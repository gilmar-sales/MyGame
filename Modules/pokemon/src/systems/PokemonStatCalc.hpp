#pragma once

#include "components/PokemonComponents.hpp"
#include "data/PokemonCatalog.hpp"
#include "data/StatFormulas.hpp"

#include <algorithm>

namespace PokemonStatCalc
{
    /// Derives stats and types from species, level and IVs. Shared by PokemonStatsSystem (field
    /// entities) and the party (stored members, which have no entity to tick).
    /// Returns the species, or nullptr when the species is not in the catalog.
    [[nodiscard]] inline const SpeciesDef *Recalculate(const PokemonIdentity &identity,
                                                       const PokemonIVs &ivs, PokemonStats &stats,
                                                       PokemonTypes &types)
    {
        const SpeciesDef *species = FindSpecies(identity.speciesId);
        if(species == nullptr)
        {
            return nullptr;
        }

        const int level = static_cast<int>(std::clamp<std::int64_t>(identity.level, 1, 100));
        stats.hp        = CalcHp(species->baseHp, static_cast<int>(ivs.hp), level);
        stats.attack    = CalcOther(species->baseAtk, static_cast<int>(ivs.attack), level);
        stats.defense   = CalcOther(species->baseDef, static_cast<int>(ivs.defense), level);
        stats.spAttack  = CalcOther(species->baseSpAtk, static_cast<int>(ivs.spAttack), level);
        stats.spDefense = CalcOther(species->baseSpDef, static_cast<int>(ivs.spDefense), level);
        stats.speed     = CalcOther(species->baseSpeed, static_cast<int>(ivs.speed), level);
        stats.dirty     = false;

        types.primary   = static_cast<std::int64_t>(species->primary);
        types.secondary = static_cast<std::int64_t>(species->secondary);
        return species;
    }
} // namespace PokemonStatCalc
