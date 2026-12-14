#pragma once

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

#include <array>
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
                     const skr::Arc<fra::MeshPool> &meshes,
                     const skr::Arc<fg::AssetRegistry> &assets,
                     const skr::Arc<fg::SceneSimulationState> &simulation,
                     const skr::Arc<fg::Input> &input,
                     const skr::Arc<skr::ServiceProvider> &services);

    void Update(float deltaTime) override;

  private:
    void ensureIcons();
    void syncWorldHealthBars();
    void drawHud(float deltaTime);

    [[nodiscard]] fra::TextureHandle iconForElement(std::int64_t element) const;
    /// Portrait for a species: catalog file, then generated snapshot, then a colour chip.
    [[nodiscard]] fra::TextureHandle speciesImage(const std::string &speciesId, const glm::vec4 &color);

    skr::Arc<fg::Scene> mScene;
    skr::Arc<fra::TexturePool> mTextures;
    skr::Arc<fra::MeshPool> mMeshes;
    skr::Arc<fg::AssetRegistry> mAssets;
    skr::Arc<fg::SceneSimulationState> mSimulation;
    skr::Arc<fg::Input> mInput;

    bool mIconsReady = false;
    bool mPortraitsBound = false;
    std::array<fra::TextureHandle, 15> mElementIcons {};
    HudTextureCache mPortraits;
    PortraitRenderer mPortraitRenderer;
    bool mPortraitRendererBound = false;
    skr::Arc<skr::ServiceProvider> mServices;
};
