#pragma once

#include "components/StatusEffectComponents.hpp"

#include <Freyr/Freyr.hpp>

#include <algorithm>

namespace StatusEffects
{
    [[nodiscard]] inline StatusEffectInstance *Find(PokemonEffects &effects, StatusEffectKind kind)
    {
        for(auto &instance : effects.active)
        {
            if(instance.kind == kind)
            {
                return &instance;
            }
        }
        return nullptr;
    }

    [[nodiscard]] inline bool Has(PokemonEffects &effects, StatusEffectKind kind)
    {
        return Find(effects, kind) != nullptr;
    }

    [[nodiscard]] inline bool Has(fr::Registry &registry, fr::Entity entity, StatusEffectKind kind)
    {
        bool found = false;
        registry.TryGetComponents<PokemonEffects>(
            entity, [&](PokemonEffects &effects) { found = Has(effects, kind); });
        return found;
    }

    /// Adds @p incoming, or refreshes the matching effect: duration is extended, one stack is
    /// added up to `maxStacks`, and the newest source and intensity are kept.
    inline void Apply(PokemonEffects &effects, const StatusEffectInstance &incoming)
    {
        if(StatusEffectInstance *current = Find(effects, incoming.kind))
        {
            current->duration  = std::max(current->duration, incoming.duration);
            current->remaining = std::max(current->remaining, incoming.duration);
            current->stacks    = std::min(current->maxStacks, current->stacks + 1);
            current->intensity = incoming.intensity;
            current->interval  = incoming.interval;
            current->source    = incoming.source;
            return;
        }

        StatusEffectInstance added = incoming;
        added.remaining            = incoming.duration;
        added.tick                 = 0.0f;
        added.stacks               = std::max<std::int64_t>(1, incoming.stacks);
        effects.active.push_back(added);
    }

    inline void Apply(fr::Registry &registry, fr::Entity entity, const StatusEffectInstance &incoming)
    {
        registry.TryGetComponents<PokemonEffects>(
            entity, [&](PokemonEffects &effects) { Apply(effects, incoming); });
    }

    inline void Remove(PokemonEffects &effects, StatusEffectKind kind)
    {
        effects.active.erase(
            std::remove_if(effects.active.begin(), effects.active.end(),
                           [&](const StatusEffectInstance &e) { return e.kind == kind; }),
            effects.active.end());
    }
} // namespace StatusEffects
