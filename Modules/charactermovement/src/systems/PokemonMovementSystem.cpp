#include "systems/PokemonMovementSystem.hpp"

#include "components/LocomotionTuning.hpp"

std::optional<CharacterMotorSystem::Command>
PokemonMovementSystem::CommandFor(fr::Entity entity, const fg::NameComponent &name,
                                  const Command &input)
{
    if(name.name != "Player" || !mRegistry->HasComponent<LocomotionClips>(entity))
    {
        return std::nullopt;
    }
    return input;
}

void PokemonMovementSystem::ShapeStep(fr::Entity entity, const CharacterControllerComponent &,
                                      Locomotion::Settings &settings, Locomotion::Input &)
{
    // Species profile (physical limits only); resolved at control switch, not from JSON.
    mRegistry->TryGetComponents<LocomotionTuning>(entity, [&](LocomotionTuning &tuning) {
        settings = Locomotion::Scale(settings, tuning.Profile());
    });
}
