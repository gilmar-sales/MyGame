#pragma once

#include <Frigga/Asset/AssetRegistry.hpp>

#include <Freya/Asset/MeshPool.hpp>
#include <Freya/Asset/TexturePool.hpp>
#include <Freya/Core/Renderer.hpp>
#include <Freya/Core/UiModelPreview.hpp>

#include <Skirnir/Skirnir.hpp>

#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

/// Turns each species' GLB into a square portrait texture with UiModelPreview.
///
/// Captures run one at a time: the species model is placed in the preview scene, the preview is
/// recorded for a couple of frames, then the snapshot is copied into the texture pool and cached.
/// Failures (unknown species, missing model) are cached too, so they are not retried every frame.
class PortraitRenderer
{
  public:
    PortraitRenderer() = default;
    ~PortraitRenderer();

    PortraitRenderer(const PortraitRenderer &)            = delete;
    PortraitRenderer &operator=(const PortraitRenderer &) = delete;

    void Bind(const skr::Arc<skr::ServiceProvider> &services,
              const skr::Arc<fra::TexturePool> &pool, const skr::Arc<fg::AssetRegistry> &assets,
              const skr::Arc<fra::Renderer> &renderer, const skr::Arc<fra::MeshPool> &meshPool);

    /// Portrait for a species once its capture is done. The first call queues the capture.
    /// Returns nullopt while pending or when the species cannot be rendered.
    [[nodiscard]] std::optional<fra::TextureHandle> Get(const std::string &speciesId);

    /// Advances the capture state machine by at most one step. Call once per frame.
    void Tick();

  private:
    enum class State : std::uint8_t
    {
        Pending,
        Ready,
        Failed,
    };

    struct Entry
    {
        State                      state = State::Pending;
        std::optional<fra::TextureHandle> handle;
    };

    void ensurePreview();
    /// Points the preview camera at the model's head, sized from the mesh bounds.
    void frameFace(const std::vector<std::uint32_t> &meshIds);
    void beginCapture(const std::string &speciesId);
    void finishCapture();
    void fail(const std::string &speciesId);

    skr::Arc<skr::ServiceProvider> mServices;
    skr::Arc<fra::TexturePool>     mPool;
    skr::Arc<fg::AssetRegistry>    mAssets;
    skr::Arc<fra::Renderer>        mRenderer;
    skr::Arc<fra::MeshPool>        mMeshPool;

    std::unordered_map<std::string, Entry> mEntries;
    std::deque<std::string>                mQueue;

    std::unique_ptr<fra::UiModelPreview> mPreview;
    std::string                          mActiveId;
    bool                                 mActive = false;
    std::uint32_t                        mFrames = 0;
};
