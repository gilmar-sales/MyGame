#pragma once

#include "MapModel.hpp"

#include <Freya/Asset/TexturePool.hpp>
#include <Freyr/Freyr.hpp>

#include <array>
#include <cstdint>
#include <deque>
#include <vector>

/// The textures of the map, painted on the CPU: the ground seen from above, the fog over
/// unexplored areas and the icon glyphs.
namespace map
{
    enum class Glyph : std::uint8_t
    {
        Arrow,
        Cone,
        Flag,
        Star,
        Danger,
        Item,
        Pokemon,
        House,
        Cross,
        Town,
        Count,
    };

    /// World rectangle covered by the ground and fog textures.
    struct Bounds
    {
        fra::Vec2 min {-1.f, -1.f};
        fra::Vec2 max {1.f, 1.f};

        [[nodiscard]] fra::Vec2 Size() const { return max - min; }
        /// Texture coordinates of a world XZ point.
        [[nodiscard]] fra::Vec2 Uv(fra::Vec2 point) const { return (point - min) / Size(); }
    };

    /// Colour of deep water, also used around the map.
    inline constexpr fra::Vec4 kSea {0.43f, 0.69f, 0.85f, 1.f};

    class MapArt
    {
      public:
        void Bind(fra::TexturePool *pool) { mPool = pool; }

        /// Paints the ground of the loaded scene when it changed. False while there is no terrain.
        bool Update(fr::Registry &registry);
        /// Repaints the fog. Call when the explored ground changed.
        void PaintFog(const Exploration &explored);
        /// Frees replaced textures once no frame in flight can use them. Call every frame.
        void Collect();

        [[nodiscard]] const Bounds      &Area() const { return mArea; }
        [[nodiscard]] fra::TextureHandle Ground() const { return mGround; }
        [[nodiscard]] fra::TextureHandle Fog() const { return mFog; }
        [[nodiscard]] fra::TextureHandle Icon(Glyph glyph);
        /// Height of the terrain at a world XZ point, 0 outside it.
        [[nodiscard]] float Height(float x, float z) const;

      private:
        void retire(fra::TextureHandle &handle);

        fra::TexturePool  *mPool = nullptr;
        Bounds             mArea;
        fra::TextureHandle mGround {};
        fra::TextureHandle mFog {};
        std::array<fra::TextureHandle, static_cast<std::size_t>(Glyph::Count)> mIcons {};
        std::deque<std::pair<fra::TextureHandle, int>>                         mRetired;
        std::uint64_t      mRevision = 0;
        std::vector<float> mHeights; ///< Coarse copy for queries
        int                mHeightSide = 0;
        Bounds             mTerrain;
    };
} // namespace map
