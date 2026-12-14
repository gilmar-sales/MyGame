#include "ui/HudTextureCache.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace
{
    std::uint32_t PackColor(const glm::vec4 &c)
    {
        const auto byte = [](float v) {
            return static_cast<std::uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
        };
        return byte(c.r) | (byte(c.g) << 8) | (byte(c.b) << 16) | (byte(c.a) << 24);
    }
} // namespace

void HudTextureCache::Bind(const skr::Arc<fra::TexturePool> &pool, std::filesystem::path resourcesRoot)
{
    mPool = pool;
    mRoot = std::move(resourcesRoot);
}

std::optional<fra::TextureHandle> HudTextureCache::File(const std::string &relativePath)
{
    if(relativePath.empty() || !mPool)
    {
        return std::nullopt;
    }
    if(const auto cached = mFiles.find(relativePath); cached != mFiles.end())
    {
        return cached->second;
    }

    std::optional<fra::TextureHandle> loaded;
    const std::filesystem::path       path = mRoot / relativePath;
    std::error_code                   ec;
    if(std::filesystem::exists(path, ec) && !ec)
    {
        loaded = mPool->CreateTextureFromFile(path.string());
    }
    mFiles.emplace(relativePath, loaded);
    return loaded;
}

fra::TextureHandle HudTextureCache::Solid(const glm::vec4 &color)
{
    const std::uint32_t key = PackColor(color);
    if(const auto cached = mSolids.find(key); cached != mSolids.end())
    {
        return cached->second;
    }

    constexpr std::uint32_t kSize = 8;
    std::vector<std::uint8_t> pixels(kSize * kSize * 4);
    const std::array<std::uint8_t, 4> rgba {
        static_cast<std::uint8_t>(key & 0xff),
        static_cast<std::uint8_t>((key >> 8) & 0xff),
        static_cast<std::uint8_t>((key >> 16) & 0xff),
        static_cast<std::uint8_t>((key >> 24) & 0xff),
    };
    for(std::uint32_t i = 0; i < kSize * kSize; ++i)
    {
        for(std::size_t c = 0; c < 4; ++c)
        {
            pixels[i * 4 + c] = rgba[c];
        }
    }

    const fra::TextureHandle handle =
        mPool->CreateTextureFromMemory(pixels.data(), kSize, kSize, 4, 1);
    mSolids.emplace(key, handle);
    return handle;
}
