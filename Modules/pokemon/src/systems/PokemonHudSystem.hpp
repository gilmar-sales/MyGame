#pragma once

#include "ui/FpsCounter.hpp"
#include "ui/HudTextureCache.hpp"
#include "ui/PortraitRenderer.hpp"

#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/Input/Input.hpp>
#include <Frigga/Macro.hpp>
#include <Frigga/Scene/Scene.hpp>
#include <Frigga/Scene/SceneSimulationState.hpp>

#include <Freya/Asset/TexturePool.hpp>

#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

#include <cstdint>

/// Draws the trainer panel, the party list, the field Pokémon's panel and its ability bar, plus
/// the health bars above entities in the world. Freya is the only renderer.
class PokemonHudSystem: public fr::System
{
  public:
    /// Only singleton / Scene-held services — Freyr Update uses an unseeded scope, so
    /// Scoped Freya types (Renderer / Window / FreyaOptions) must come from Scene.
    PokemonHudSystem(const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::Scene> &scene,
                     const skr::Arc<fra::TexturePool> &textures,
                     const skr::Arc<fg::AssetRegistry> &assets,
                     const skr::Arc<fg::SceneSimulationState> &simulation,
                     const skr::Arc<fg::Input> &input,
                     const skr::Arc<skr::ServiceProvider> &services);

    void Update(float deltaTime) override;

  private:
    void syncWorldHealthBars();
    void drawHud(float deltaTime);

    /// Use the catalog file or a colour chip while the runtime portrait is pending.
    [[nodiscard]] fra::TextureHandle speciesImage(const std::string &speciesId, const fra::Vec4 &color);

    skr::Arc<fg::Scene> mScene;
    skr::Arc<fra::TexturePool> mTextures;
    skr::Arc<fg::AssetRegistry> mAssets;
    skr::Arc<fg::SceneSimulationState> mSimulation;
    skr::Arc<fg::Input> mInput;

    bool mPortraitsBound = false;
    HudTextureCache mPortraits;
    PortraitRenderer mPortraitRenderer;
    FpsCounter mFps;
    skr::Arc<skr::ServiceProvider> mServices;
};
