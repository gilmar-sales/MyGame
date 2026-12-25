#pragma once

#include "components/PokemonComponents.hpp"
#include "systems/MoveTerrain.hpp"

#include <CharacterControllerComponent.hpp>

#include <Frigga/Physics/Physics.hpp>

#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

#include <cstdint>
#include <optional>

namespace MoveTerrain
{
    /// Floor sampler over the physics world that looks through Pokémon and trainers.
    inline auto Probe(fr::Registry &registry, const skr::Arc<fg::Physics> &physics)
    {
        return [&registry, &physics](const fra::Vec3 &point) -> std::optional<float> {
            if(!physics)
                return std::nullopt;
            fra::Vec3       origin = point + fra::Vec3 {0.f, 1.5f, 0.f};
            float           depth  = 8.f;
            fg::QueryFilter filter {};
            for(int tries = 0; tries < 4 && depth > 0.f; ++tries)
            {
                const auto hit = physics->Raycast(origin, {0.f, -1.f, 0.f}, depth, filter);
                if(!hit.hit)
                    break;
                const auto entity = static_cast<fr::Entity>(hit.entityId);
                if(!registry.HasComponent<PokemonVitals>(entity) &&
                   !registry.HasComponent<CharacterControllerComponent>(entity))
                    return hit.point.y;
                filter.ignoreEntity = hit.entityId;
                depth -= origin.y - hit.point.y;
                origin.y = hit.point.y;
            }
            return std::nullopt;
        };
    }
} // namespace MoveTerrain
