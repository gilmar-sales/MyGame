#pragma once

#include "systems/CharacterMotorSystem.hpp"

/// The trainer's own controls: walk, sprint, crouch, jump, ball throwing and swimming. No
/// dash. While a Pokémon is out the trainer stands (or treads water) on its own.
class TrainerMovementSystem final: public CharacterMotorSystem
{
  public:
    TrainerMovementSystem(const skr::Arc<fr::Registry> &registry,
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
    void ReadExtraInput(Command &command) override;

    [[nodiscard]] const LocomotionSpeeds &Speeds() const override { return kTrainerSpeeds; }
    [[nodiscard]] const Swimming::Proportions &SwimProportions() const override
    {
        return Swimming::kTrainer;
    }

    void ShapeStep(fr::Entity entity, const CharacterControllerComponent &controller,
                   Locomotion::Settings &settings, Locomotion::Input &in) override;
    /// Throw poses run on an upper-body layer, so the legs keep following the locomotion.
    void UpdateOverlay(fr::Entity animator, const Frame &frame) override;
    void StopOverlay() override;

    fr::Entity  mThrowAnimator = fr::NullEntity; ///< Owner of the active throw layer.
    std::string mThrowClip;
};
