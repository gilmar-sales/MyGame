#include "MapArt.hpp"

#include "systems/OceanStyle.hpp"

#include <Frigga/ECS/Components/MaterialComponent.hpp>
#include <Frigga/ECS/Components/MeshComponent.hpp>
#include <Frigga/ECS/Components/RigidBodyComponent.hpp>
#include <Frigga/ECS/Components/TerrainComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace map
{
    namespace
    {
        constexpr int   kGroundSide = 2048;
        constexpr float kMargin     = 200.f; ///< Sea around the terrain
        constexpr int   kFogSide    = 256;

        struct Image
        {
            int                       width = 0, height = 0;
            std::vector<std::uint8_t> pixels;

            Image(int w, int h): width(w), height(h), pixels(static_cast<std::size_t>(w) * h * 4) {}

            void Set(int x, int y, fra::Vec3 color, float alpha = 1.f)
            {
                auto *p = &pixels[(static_cast<std::size_t>(y) * width + x) * 4];
                p[0]    = static_cast<std::uint8_t>(std::clamp(color.x, 0.f, 1.f) * 255.f + .5f);
                p[1]    = static_cast<std::uint8_t>(std::clamp(color.y, 0.f, 1.f) * 255.f + .5f);
                p[2]    = static_cast<std::uint8_t>(std::clamp(color.z, 0.f, 1.f) * 255.f + .5f);
                p[3]    = static_cast<std::uint8_t>(std::clamp(alpha, 0.f, 1.f) * 255.f + .5f);
            }

            void Blend(int x, int y, fra::Vec3 color, float amount)
            {
                if(x < 0 || y < 0 || x >= width || y >= height) return;
                const auto *p = &pixels[(static_cast<std::size_t>(y) * width + x) * 4];
                const fra::Vec3 under {p[0] / 255.f, p[1] / 255.f, p[2] / 255.f};
                Set(x, y, under + (color - under) * amount);
            }

            void Disc(fra::Vec2 c, float radius, fra::Vec3 color, float amount = 1.f)
            {
                for(int y = int(c.y - radius) - 1; y <= int(c.y + radius) + 1; ++y)
                    for(int x = int(c.x - radius) - 1; x <= int(c.x + radius) + 1; ++x)
                    {
                        const float d = std::hypot(x + .5f - c.x, y + .5f - c.y);
                        const float cover = std::clamp(radius - d + .5f, 0.f, 1.f);
                        if(cover > 0.f) Blend(x, y, color, cover * amount);
                    }
            }

            void Stroke(fra::Vec2 a, fra::Vec2 b, float radius, fra::Vec3 color)
            {
                const float length = std::hypot(b.x - a.x, b.y - a.y);
                const int   steps  = std::max(1, int(length / std::max(radius * .5f, .5f)));
                for(int i = 0; i <= steps; ++i) Disc(a + (b - a) * (float(i) / steps), radius, color);
            }
        };

        /// Map colours by terrain layer name: flat and readable rather than photographic.
        fra::Vec3 LayerColor(std::string name, fra::Vec3 tint)
        {
            for(char &c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            const auto has = [&](const char *word) { return name.find(word) != std::string::npos; };
            if(has("path") || has("road")) return {.92f, .84f, .66f};
            if(has("dry")) return {.82f, .81f, .55f};
            if(has("meadow")) return {.66f, .83f, .52f};
            if(has("grass")) return {.55f, .76f, .48f};
            if(has("moss")) return {.62f, .70f, .52f};
            if(has("sand")) return {.94f, .87f, .66f};
            if(has("dirt") || has("mud")) return {.79f, .66f, .49f};
            if(has("rock") || has("cliff")) return {.70f, .67f, .62f};
            if(has("snow") || has("ice")) return {.94f, .96f, .98f};
            return tint * .8f;
        }

        /// Coverage of a glyph at a point of the [-1, 1] square, y down.
        bool Inside(Glyph glyph, float x, float y)
        {
            const auto polygon = [x, y](const auto &points) {
                bool inside = false;
                for(std::size_t i = 0, j = points.size() - 1; i < points.size(); j = i++)
                {
                    const fra::Vec2 a = points[i], b = points[j];
                    if((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x)
                        inside = !inside;
                }
                return inside;
            };
            const float r = std::hypot(x, y);
            switch(glyph)
            {
            case Glyph::Arrow:
                return polygon(std::array<fra::Vec2, 4> {{{0.f, -.95f}, {.72f, .8f}, {0.f, .42f}, {-.72f, .8f}}});
            case Glyph::Flag:
                return (x > -.55f && x < -.35f && y > -.85f && y < .9f) ||
                       polygon(std::array<fra::Vec2, 3> {{{-.4f, -.85f}, {.75f, -.45f}, {-.4f, -.02f}}});
            case Glyph::Star:
            {
                std::array<fra::Vec2, 10> points;
                for(int i = 0; i < 10; ++i)
                {
                    const float a = i * .628318531f, length = i % 2 ? .4f : .95f;
                    points[i] = {std::sin(a) * length, -std::cos(a) * length + .06f};
                }
                return polygon(points);
            }
            case Glyph::Danger:
                return polygon(std::array<fra::Vec2, 3> {{{0.f, -.9f}, {.95f, .75f}, {-.95f, .75f}}}) &&
                       !(std::abs(x) < .12f && ((y > -.35f && y < .22f) || (y > .38f && y < .6f)));
            case Glyph::Item:
                return std::abs(x) + std::abs(y) < .92f && std::abs(x) + std::abs(y) > .2f;
            case Glyph::Pokemon:
                return r < .9f && r > .28f && !(std::abs(y) < .11f);
            case Glyph::House:
                return polygon(std::array<fra::Vec2, 3> {{{0.f, -.9f}, {.95f, -.05f}, {-.95f, -.05f}}}) ||
                       (std::abs(x) < .65f && y >= -.05f && y < .8f && !(std::abs(x) < .18f && y > .3f));
            case Glyph::Cross:
                return (std::abs(x) < .28f && std::abs(y) < .85f) || (std::abs(y) < .28f && std::abs(x) < .85f);
            case Glyph::Town: return r < .85f && (r > .55f || r < .3f);
            default: return false;
            }
        }
    } // namespace

    void MapArt::retire(fra::TextureHandle &handle)
    {
        if(handle.IsValid()) mRetired.push_back({handle, 6});
        handle = {};
    }

    void MapArt::Collect()
    {
        for(auto &[handle, frames] : mRetired) --frames;
        while(mPool && !mRetired.empty() && mRetired.front().second <= 0)
        {
            mPool->Destroy(mRetired.front().first);
            mRetired.pop_front();
        }
    }

    fra::TextureHandle MapArt::Icon(Glyph glyph)
    {
        auto &handle = mIcons[static_cast<std::size_t>(glyph)];
        if(handle.IsValid() || !mPool) return handle;

        constexpr int kSide = 64, kSamples = 4;
        Image         image(kSide, kSide);
        for(int py = 0; py < kSide; ++py)
            for(int px = 0; px < kSide; ++px)
            {
                float cover = 0.f;
                for(int j = 0; j < kSamples; ++j)
                    for(int i = 0; i < kSamples; ++i)
                    {
                        const float x = (px + (i + .5f) / kSamples) / kSide * 2.f - 1.f;
                        const float y = (py + (j + .5f) / kSamples) / kSide * 2.f - 1.f;
                        if(glyph == Glyph::Cone)
                        {
                            // 70 degree view wedge from the centre, fading outwards.
                            const float r = std::hypot(x, y);
                            if(y < 0.f && std::abs(x) < -y * .70f && r < 1.f) cover += (1.f - r) * .9f;
                        }
                        else if(Inside(glyph, x, y))
                            cover += 1.f;
                    }
                image.Set(px, py, fra::Vec3 {1.f, 1.f, 1.f}, cover / (kSamples * kSamples));
            }
        handle = mPool->CreateTextureFromMemory(image.pixels.data(), kSide, kSide, 4, 0);
        return handle;
    }

    float MapArt::Height(float x, float z) const
    {
        if(mHeightSide < 2) return 0.f;
        const fra::Vec2 uv = mTerrain.Uv({x, z});
        if(uv.x < 0.f || uv.y < 0.f || uv.x > 1.f || uv.y > 1.f) return 0.f;
        return mHeights[static_cast<std::size_t>(uv.y * (mHeightSide - 1)) * mHeightSide +
                        static_cast<std::size_t>(uv.x * (mHeightSide - 1))];
    }

    void MapArt::PaintFog(const Exploration &explored)
    {
        if(!mPool) return;
        Image image(kFogSide, kFogSide);
        for(int y = 0; y < kFogSide; ++y)
            for(int x = 0; x < kFogSide; ++x)
            {
                const fra::Vec2 p = mArea.min + mArea.Size() *
                    fra::Vec2 {(x + .5f) / kFogSide, (y + .5f) / kFogSide};
                image.Set(x, y, {.80f, .82f, .87f}, explored.Seen(p.x, p.y) ? 0.f : .97f);
            }
        retire(mFog);
        mFog = mPool->CreateTextureFromMemory(image.pixels.data(), kFogSide, kFogSide, 4, 0);
    }

    bool MapArt::Update(fr::Registry &registry)
    {
        fr::Entity    entity   = fr::NullEntity;
        std::uint64_t revision = 0;
        registry.CreateMutation()->Each([&](fr::Entity found, fg::TerrainComponent &terrain) {
            if(entity != fr::NullEntity) return;
            entity   = found;
            revision = terrain.data.Revision();
        });
        if(entity == fr::NullEntity || !mPool) return false;
        if(revision == mRevision && mGround.IsValid()) return true;

        float sea = -1e9f;
        registry.CreateMutation()->Each([&](fr::Entity water, ocean::OceanStyle &style) {
            if(style.enabled) sea = fg::TransformUtil::GetWorldPose(registry, water).position.y;
        });
        const fra::Vec3 origin = fg::TransformUtil::GetWorldPose(registry, entity).position;

        registry.TryGetComponents<fg::TerrainComponent>(entity, [&](fg::TerrainComponent &terrain) {
            const auto     &data = terrain.data;
            const auto     &desc = data.Desc();
            const fra::Vec2 centre {origin.x, origin.z};
            const fra::Vec2 half {desc.width * .5f, desc.depth * .5f};
            mTerrain = {centre - half, centre + half};
            const float     side = std::max(desc.width, desc.depth) * .5f + kMargin;
            mArea                = {centre - fra::Vec2 {side, side}, centre + fra::Vec2 {side, side}};

            mHeightSide = 257;
            mHeights.resize(static_cast<std::size_t>(mHeightSide) * mHeightSide);
            for(int j = 0; j < mHeightSide; ++j)
                for(int i = 0; i < mHeightSide; ++i)
                    mHeights[static_cast<std::size_t>(j) * mHeightSide + i] =
                        origin.y + data.SampleHeight(
                                       {-half.x + desc.width * i / (mHeightSide - 1),
                                        -half.y + desc.depth * j / (mHeightSide - 1)});

            std::array<fra::Vec3, fra::kTerrainMaxLayers> colors {};
            for(std::size_t i = 0; i < colors.size(); ++i)
                colors[i] = i < terrain.layers.size()
                                ? LayerColor(terrain.layers[i].name, terrain.layers[i].tint)
                                : fra::Vec3 {.55f, .76f, .48f};

            Image       image(kGroundSide, kGroundSide);
            const float metersPerPixel = mArea.Size().x / kGroundSide;
            const auto  samples        = desc.resolution - 1;
            for(int y = 0; y < kGroundSide; ++y)
            {
                for(int x = 0; x < kGroundSide; ++x)
                {
                    const fra::Vec2 world = mArea.min + fra::Vec2 {x + .5f, y + .5f} * metersPerPixel;
                    const fra::Vec2 local = world - centre;
                    const fra::Vec3 deep {kSea.x, kSea.y, kSea.z};
                    if(!data.Contains(local) || data.IsHole(local))
                    {
                        image.Set(x, y, deep);
                        continue;
                    }
                    const float height = origin.y + data.SampleHeight(local);
                    if(height < sea)
                    {
                        const float depth = std::clamp((sea - height) / 12.f, 0.f, 1.f);
                        const fra::Vec3 shallow {.66f, .87f, .93f};
                        image.Set(x, y, shallow + (deep - shallow) * depth);
                        continue;
                    }
                    const auto sx = static_cast<std::uint32_t>(
                        std::clamp((local.x + half.x) / desc.width, 0.f, 1.f) * samples);
                    const auto sz = static_cast<std::uint32_t>(
                        std::clamp((local.y + half.y) / desc.depth, 0.f, 1.f) * samples);
                    const auto weights = data.Weights(sx, sz);
                    fra::Vec3  color {0.f, 0.f, 0.f};
                    float      total = 0.f;
                    for(std::size_t i = 0; i < weights.size(); ++i)
                    {
                        color += colors[i] * static_cast<float>(weights[i]);
                        total += weights[i];
                    }
                    color = total > 0.f ? color / total : colors[0];
                    // Hill shading with the light from the north west, plus a beach line.
                    const fra::Vec3 n = data.SampleNormal(local);
                    const float shade = std::clamp(1.f + (-n.x - n.z) * .45f, .72f, 1.18f);
                    if(height - sea < .5f) color = {.95f, .90f, .72f};
                    image.Set(x, y, color * shade);
                }
            }

            const auto toPixel = [&](fra::Vec2 world) { return (world - mArea.min) / metersPerPixel; };

            // Vegetation: trees as canopies, bushes smaller; grass and flowers are ground.
            for(const auto &plant : terrain.foliage)
            {
                if(plant.type >= terrain.foliageTypes.size()) continue;
                const auto &type = terrain.foliageTypes[plant.type];
                if(type.kind != fg::TerrainFoliageKind::Prefab) continue;
                const auto has = [&](const char *word) { return type.asset.find(word) != std::string::npos; };
                const bool tree = has("Carvalho") || has("Arvore") || has("Cipreste") ||
                                  has("Pinheiro") || has("Macieira");
                if(!tree && !has("Arbusto") && !has("Sebe")) continue;
                const float radius = (tree ? 2.2f : .9f) * plant.scale / metersPerPixel;
                const auto  at     = toPixel(centre + fra::Vec2 {plant.x, plant.z});
                image.Disc(at + fra::Vec2 {radius * .3f, radius * .3f}, radius, {.20f, .36f, .30f}, .35f);
                image.Disc(at, radius, has("Pinheiro") || has("Cipreste") ? fra::Vec3 {.28f, .52f, .40f}
                                                                           : fra::Vec3 {.38f, .63f, .39f});
            }

            // Fences, hedges and bridges drawn along their splines.
            for(const auto &spline : terrain.splines)
            {
                const bool  bridge = spline.suspended;
                const float radius = std::max((bridge ? 3.f : .5f) / metersPerPixel, .8f);
                const auto  count  = spline.points.size();
                for(std::size_t i = 0; i + 1 < count + (spline.closed ? 1 : 0); ++i)
                {
                    image.Stroke(toPixel(centre + spline.points[i]),
                                 toPixel(centre + spline.points[(i + 1) % count]), radius,
                                 bridge ? fra::Vec3 {.74f, .55f, .37f} : fra::Vec3 {.55f, .46f, .36f});
                }
            }

            // Large static boxes are built roads and decks.
            registry.CreateMutation()->Each([&](fr::Entity box, fg::MeshComponent &,
                                                fg::RigidBodyComponent &body) {
                if(body.motion != fg::BodyMotionType::Static || body.shape != fg::ColliderShape::Box)
                    return;
                const auto pose = fg::TransformUtil::GetWorldPose(registry, box);
                if(std::min(pose.scale.x, pose.scale.z) < 3.f || pose.position.y + pose.scale.y * .5f < sea ||
                   pose.scale.y > 3.f)
                    return;
                const auto from = toPixel({pose.position.x - pose.scale.x * .5f, pose.position.z - pose.scale.z * .5f});
                const auto to   = toPixel({pose.position.x + pose.scale.x * .5f, pose.position.z + pose.scale.z * .5f});
                for(int y = std::max(0, int(from.y)); y <= std::min(kGroundSide - 1, int(to.y)); ++y)
                    for(int x = std::max(0, int(from.x)); x <= std::min(kGroundSide - 1, int(to.x)); ++x)
                    {
                        const bool edge = x - from.x < 1.5f || to.x - x < 1.5f ||
                                          y - from.y < 1.5f || to.y - y < 1.5f;
                        image.Set(x, y, edge ? fra::Vec3 {.62f, .55f, .45f} : fra::Vec3 {.93f, .88f, .76f});
                    }
            });

            retire(mGround);
            mGround = mPool->CreateTextureFromMemory(image.pixels.data(), kGroundSide, kGroundSide, 4, 0);
            mRevision = revision;
        });
        retire(mFog); // Sized to the area: repainted by the owner.
        return mGround.IsValid();
    }
} // namespace map
