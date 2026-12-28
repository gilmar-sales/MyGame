#pragma once

#include "components/PartyFollow.hpp"
#include "systems/CharacterMotorSystem.hpp"
#include "WildBehavior.hpp"
#include "WildNav.hpp"

#include <Frigga/Navigation/NavigationController.hpp>

/// Also walks it behind the trainer while the trainer is the one controlled.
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
                          const skr::Arc<fg::Scene> &scene,
                          const skr::Arc<fg::NavigationController> &navigation)
        : CharacterMotorSystem(registry, input, physics, animation, assets, scene),
          mNavigation(navigation)
    {
    }

    void Update(float deltaTime) override;

  private:
    /// Command that keeps @p entity behind the controlled trainer.
    [[nodiscard]] Command FollowTrainer(fr::Entity entity);

    /// Keeps the navmesh route from @p from to @p to fresh and says where to head on it.
    [[nodiscard]] WildNav::Heading Route(const fra::Vec3 &from, const fra::Vec3 &to);

    /// Bends @p command around the other characters, the way wild Pokémon pass each other.
    void Avoid(fr::Entity self, fr::Entity leader, const fra::Vec3 &position, Command &command);

    WildBehavior::AgentGrid            mNeighbours;
    skr::Arc<fg::NavigationController> mNavigation;
    WildNav::Route                     mRoute {};
    fr::Entity                         mFollower = fr::NullEntity;

    PartyFollow::State mFollow {};
    float              mDeltaTime = 0.f;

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
