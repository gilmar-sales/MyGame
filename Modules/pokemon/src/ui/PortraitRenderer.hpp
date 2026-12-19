#pragma once

#include "ui/PortraitStudio.hpp"
#include <Freya/Asset/TexturePool.hpp>
#include <Skirnir/Skirnir.hpp>

#include <deque>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

/// Queue each model once. Only the HUD thread uploads and reads texture handles.
class PortraitRenderer
{
  public:
    ~PortraitRenderer();
    void Bind(const skr::Arc<fra::TexturePool> &pool, std::filesystem::path root,
              const skr::Arc<fg::Scene> &scene, const skr::Arc<fr::Registry> &registry,
              const skr::Arc<fg::AssetRegistry> &assets);
    [[nodiscard]] std::optional<fra::TextureHandle> Get(const std::string &id);
    void Tick();

  private:
    skr::Arc<fra::TexturePool> mPool;
    std::filesystem::path mRoot;
    std::unordered_map<std::string, std::optional<fra::TextureHandle>> mEntries;
    std::deque<std::string> mQueue;
    std::future<std::vector<std::uint8_t>> mPending;
    // Prototype: the trainer is rendered by Freya's UiModelPreview, the CPU path is the fallback.
    PortraitStudio mStudio;
    std::deque<std::string> mStudioQueue;
    std::string mStudioId;
};
