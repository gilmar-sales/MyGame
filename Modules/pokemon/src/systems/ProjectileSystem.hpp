#pragma once

#include <Frigga/Macro.hpp>
#include <Frigga/Animation/AnimationController.hpp>
#include <Frigga/Physics/Physics.hpp>

#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

class ProjectileSystem: public fr::System
{
  public:
    ProjectileSystem(const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::Physics> &physics,
                     const skr::Arc<fg::AnimationController> &animation);

    void Update(float deltaTime) override;

  private:
    skr::Arc<fg::Physics>             mPhysics;
    skr::Arc<fg::AnimationController> mAnimation;
};
