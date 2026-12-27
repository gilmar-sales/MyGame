#pragma once

#include "systems/CharacterMotorSystem.hpp"

/// Direct control of the Pokémon on the field: walk, sprint, dash, jump and swimming, with the
/// species' physical limits and transition clips. No crouch and no throwing.
class PokemonMovementSystem final: public CharacterMotorSystem
{
  public:
    PokemonMovementSystem(const skr::Arc<fr::Registry> &registry,
                          const skr::Arc<fg::Input> &input,
                          const skr::Arc<fg::Physics> &physics,
                          const skr::Arc<fg::AnimationController> &animation,
                          const skr::Arc<fg::AssetRegistry> &assets,
                          const skr::Arc<fg::Scene> &scene)
        : CharacterMotorSystem(registry, input, physics, animation, assets, scene)
    {
    }

  private:
    [[nodiscard]] std::optional<Command>
    CommandFor(fr::Entity entity, const fg::NameComponent &name, const Command &input) override;

    [[nodiscard]] const LocomotionSpeeds &Speeds() const override { return kPokemonSpeeds; }
    [[nodiscard]] const Swimming::Proportions &SwimProportions() const override
    {
        return Swimming::kPokemon;
    }
    [[nodiscard]] bool CanDash() const override { return true; }

    void ShapeStep(fr::Entity entity, const CharacterControllerComponent &controller,
                   Locomotion::Settings &settings, Locomotion::Input &in) override;
};
