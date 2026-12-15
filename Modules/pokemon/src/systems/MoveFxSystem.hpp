#pragma once

#include <Frigga/Macro.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

/// Simulation side of combat visuals. Drains MoveFxBus, creates one MoveFxInstance entity per
/// visual (with an optional particle emitter), follows its owner, and removes it when done or
/// when the owner is knocked out. Drawing lives in MoveFxRenderSystem.
class MoveFxSystem: public fr::System
{
  public:
    explicit MoveFxSystem(const skr::Arc<fr::Registry> &registry);

    void Update(float deltaTime) override;
};
