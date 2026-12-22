#pragma once

#include <Freya/Asset/TexturePool.hpp>

#include <Freya/Math/Math.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>

/// Textures for the HUD, created once and reused.
///
/// Files come from Resources/ (PNG through the Freya texture pool). Missing files are remembered
/// so the disk is not checked every frame. Solid colours are the placeholders used when neither a
/// file nor a generated portrait is available.
class HudTextureCache
{
  public:
    void Bind(const skr::Arc<fra::TexturePool> &pool, std::filesystem::path resourcesRoot);

    /// Texture for a Resources-relative path, or nullopt when the file is missing.
    [[nodiscard]] std::optional<fra::TextureHandle> File(const std::string &relativePath);

    /// Solid colour texture for @p color (cached per colour).
    [[nodiscard]] fra::TextureHandle Solid(const fra::Vec4 &color);

  private:
    skr::Arc<fra::TexturePool>                                          mPool;
    std::filesystem::path                                               mRoot;
    std::unordered_map<std::string, std::optional<fra::TextureHandle>> mFiles;
    std::unordered_map<std::uint32_t, fra::TextureHandle>               mSolids;
};
