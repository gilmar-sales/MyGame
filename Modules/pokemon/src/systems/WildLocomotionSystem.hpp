#pragma once

#include <Frigga/Animation/AnimationController.hpp>
#include <Frigga/Physics/Physics.hpp>

#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

/// Per-frame integration of the wild AI's locomotion command (turn rate, acceleration,
/// braking). WildAISystem decides at a low rate and only publishes the command; this system
/// is the single writer of facing and planar velocity for wild Pokémon.
class WildLocomotionSystem: public fr::System
{
  public:
    WildLocomotionSystem(const skr::Arc<fr::Registry> &registry,
                         const skr::Arc<fg::Physics>  &physics,
                         const skr::Arc<fg::AnimationController> &animation);

    void Update(float deltaTime) override;

  private:
    skr::Arc<fg::Physics>             mPhysics;
    skr::Arc<fg::AnimationController> mAnimation;
};
