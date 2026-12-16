#pragma once

#include <Frigga/Macro.hpp>
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

/// Simulation side of combat visuals. Drains MoveFxBus, creates one MoveFxInstance entity per
/// visual (with an optional particle emitter), follows its owner, and removes it when done or
/// when the owner is knocked out. Drawing lives in MoveFxRenderSystem.
class MoveFxSystem: public fr::System
{
  public:
    MoveFxSystem(const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::AssetRegistry> &assets);

    void Update(float deltaTime) override;

  private:
    skr::Arc<fg::AssetRegistry> mAssets;
};
