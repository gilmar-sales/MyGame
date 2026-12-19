#pragma once

#include <Frigga/Macro.hpp>
#include <Frigga/Input/Input.hpp>
#include <Frigga/Physics/Physics.hpp>
#include <Frigga/Scene/SceneSimulationState.hpp>

#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

class ThirdPersonCameraSystem: public fr::System
{
  public:
    ThirdPersonCameraSystem(const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::Input> &input,
                            const skr::Arc<fg::Physics> &physics,
                            const skr::Arc<fg::SceneSimulationState> &simulation);
    ~ThirdPersonCameraSystem() override = default;

    void Update(float deltaTime) override;

  private:
    skr::Arc<fg::Input>   mInput;
    skr::Arc<fg::Physics> mPhysics;
    skr::Arc<fg::SceneSimulationState> mSimulation;
};
