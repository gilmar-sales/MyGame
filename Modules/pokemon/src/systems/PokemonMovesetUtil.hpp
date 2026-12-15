#pragma once

#include "components/PokemonComponents.hpp"
#include "data/PokemonCatalog.hpp"

#include <string_view>

/// Shared rules for attack slots, used by player, wild and party spawns and by scene entities.
namespace PokemonMovesets
{
    /// Fills only the empty slots of @p moves from the species' default moves. Slots that name
    /// a move are kept, so scene and party data authored by hand survive. Unknown species leave
    /// the moveset untouched.
    inline void FillEmpty(PokemonMoveset &moves, std::string_view speciesId)
    {
        std::string *slots[4] = {&moves.move0, &moves.move1, &moves.move2, &moves.move3};
        const bool anyEmpty = slots[0]->empty() || slots[1]->empty() || slots[2]->empty() ||
                              slots[3]->empty();
        if(!anyEmpty)
        {
            return; // Cheap exit: this runs every frame for scene-placed Pokémon.
        }
        const SpeciesDef *species = FindSpecies(speciesId);
        if(species == nullptr)
        {
            return;
        }
        for(std::size_t i = 0; i < 4; ++i)
        {
            if(slots[i]->empty())
            {
                *slots[i] = species->moves[i];
            }
        }
    }

    /// Fresh moveset for @p speciesId with every slot set to its species default.
    [[nodiscard]] inline PokemonMoveset ForSpecies(std::string_view speciesId)
    {
        PokemonMoveset moves {};
        FillEmpty(moves, speciesId);
        return moves;
    }
} // namespace PokemonMovesets
