#pragma once

#include <Frigga/Asset/AssetRegistry.hpp>
#include <Freyr/Freyr.hpp>
#include <Frigga/Scene/Scene.hpp>

#include <Freya/Asset/TexturePool.hpp>
#include <Freya/Core/PostProcess.hpp>
#include <Freya/Core/UiModelPreview.hpp>
#include <Skirnir/Skirnir.hpp>

#include <Freya/Math/Math.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/// Renders a model's head into a snapshot with Freya's UiModelPreview. The preview owns its
/// scene, lights and look, so the game camera, lighting and post effects cannot reach it.
/// One portrait at a time: Begin, then call Tick every frame until it returns a handle.
class PortraitStudio
{
  public:
    ~PortraitStudio();
    void Bind(const skr::Arc<fg::Scene> &scene, const skr::Arc<fr::Registry> &registry,
              const skr::Arc<fra::TexturePool> &pool,
              const skr::Arc<fg::AssetRegistry> &assets);

    [[nodiscard]] bool Idle() const { return !mBusy; }
    /// `prefab` supplies the materials and the visual transform of a species. Without one the
    /// model's own submeshes and materials are used (the trainer). False when the model or its
    /// head cannot be framed.
    /// `frame` overrides the visible world height around the face when positive.
    bool Begin(const std::string &model, const std::string &prefab = {},
               const std::string &idleClip = "Idle", float frame = 0.f);
    /// Valid once the snapshot is captured. Empty while the preview renders.
    [[nodiscard]] std::optional<fra::TextureHandle> Tick();

  private:
    void Setup();
    void AddSceneEffects();
    void Clear();
    // Adds the skinned instances once the animation system has allocated the Idle palette.
    bool Populate();

    skr::Arc<fg::Scene> mScene;
    skr::Arc<fr::Registry> mRegistry;
    skr::Arc<fra::TexturePool> mPool;
    skr::Arc<fg::AssetRegistry> mAssets;
    std::unique_ptr<fra::UiModelPreview> mPreview;
    std::vector<skr::Arc<fra::PostProcess>> mEffects;
    struct Part
    {
        std::uint32_t mesh = 0, material = 0;
        fra::Mat4 world {1.f};
        bool skinned = true;
    };
    std::vector<Part> mParts;
    std::vector<fra::Scene::InstanceId> mInstances;
    // Holds the Idle pose: AnimationSystem fills the bone palette the preview instances read.
    fr::Entity mPose = fr::NullEntity;
    const fg::ModelAsset *mModel = nullptr;
    bool mBusy = false;
    bool mPopulated = false;
    int mAge = 0;
};
