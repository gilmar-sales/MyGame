#pragma once

#include <Frigga/Macro.hpp>
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Freya/Asset/TexturePool.hpp>
#include <Frigga/Scene/Scene.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

/// Render side of combat visuals (Render pipeline). Draws the MoveFxInstance strips, rings,
/// vine ropes and StatusFxInstance stun stars. Particle emitters are ticked by the engine.
class MoveFxRenderSystem: public fr::System
{
  public:
    MoveFxRenderSystem(const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::Scene> &scene,
                       const skr::Arc<fra::TexturePool> &textures,
                       const skr::Arc<fg::AssetRegistry> &assets);

    void PostUpdate(float deltaTime) override;

  private:
    skr::Arc<fg::Scene> mScene;
    std::uint32_t mFlameTexture = 0;
};
