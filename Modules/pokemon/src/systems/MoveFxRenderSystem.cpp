#include "systems/MoveFxRenderSystem.hpp"

#include "components/MoveFxComponents.hpp"
#include "systems/MoveGeometry.hpp"
#include "systems/MoveTrajectory.hpp"
#include "systems/MoveTerrainProbe.hpp"
#include "systems/PokemonCombatUtil.hpp"

#include <Frigga/ECS/Components/CameraComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/LightComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/Components/WorldTransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <Freya/Core/BillboardDraw.hpp>
#include <Freya/Builders/PostProcessBuilder.hpp>
#include <Freya/Core/RendererAdvanced.hpp>
#include <Freya/EngineOptions.hpp>
#include <Freya/WindowOptions.hpp>
#include <filesystem>
#include <cstdio>
#include <exception>
#include <Freya/Core/SplineRope.hpp>

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <Frigga/ECS/Components/BillboardTextComponent.hpp>

namespace
{
    // Matches the push constants in Resources/Shaders/Post/tail_heat.frag.
    struct TailHeat
    {
        fra::Vec4 camera {};
        fra::Vec4 clock {};
        std::array<fra::Vec4, 6> zones {};
    };
    static_assert(sizeof(TailHeat) == 128);

    constexpr std::uint32_t kFireSize = 128;
    constexpr float kTwoPi = 6.2831853f;

    float Clamp01(float v)
    {
        return std::clamp(v, 0.0f, 1.0f);
    }

    float Smooth(float t)
    {
        t = Clamp01(t);
        return t * t * (3.0f - 2.0f * t);
    }

    fra::Vec4 WithAlpha(fra::Vec4 color, float alpha)
    {
        color.w *= Clamp01(alpha);
        return color;
    }

    /// Horizontal vector perpendicular to @p n (falls back to world X for vertical input).
    fra::Vec3 Side(const fra::Vec3 &n)
    {
        fra::Vec3 side = fra::Cross(fra::Vec3 {0.0f, 1.0f, 0.0f}, n);
        if(fra::Dot(side, side) < 1e-6f)
        {
            return {1.0f, 0.0f, 0.0f};
        }
        return fra::Normalize(side);
    }

    /// Camera-facing ring around @p center, lying in the plane whose normal is @p n.
    void DrawRing(fra::BillboardDraw &bb, const fra::Vec3 &center, const fra::Vec3 &n,
                  float radius, float width, const fra::Vec4 &color, fra::BillboardBlend blend,
                  const fra::Vec3 &right, const fra::Vec3 &up)
    {
        const fra::Vec3 u = Side(n);
        const fra::Vec3 v = fra::Normalize(fra::Cross(n, u));
        std::vector<fra::StripPoint> points;
        points.reserve(25);
        for(int k = 0; k <= 24; ++k)
        {
            const float t = static_cast<float>(k) / 24.0f * kTwoPi;
            fra::StripPoint p;
            p.pos   = center + (std::cos(t) * u + std::sin(t) * v) * radius;
            p.width = width;
            p.color = color;
            p.u     = static_cast<float>(k) / 24.0f;
            points.push_back(p);
        }
        fra::StripStyle style;
        style.blend = blend;
        bb.Strip(points, style, right, up);
    }

    // Headbutt moves the caster itself. Sweep its body from the feet position,
    // then mark the corridor and the predicted center at the end of the dash.
    void DrawDash(fra::BillboardDraw &bb, fr::Registry &registry, const skr::Arc<fg::Physics> &physics,
                  fr::Entity owner, const fra::Vec3 &origin, const fra::Vec3 &forward,
                  float radius, float distance, const fra::Vec4 &color,
                  const fra::Vec3 &right, const fra::Vec3 &up)
    {
        constexpr fra::Vec3 vertical {0, 1, 0};
        const auto side = Side(forward);
        const auto start = origin + vertical * 0.06f;
        bool blocked = false;
        const auto ground = MoveTerrain::Probe(registry, physics);
        fg::QueryFilter filter {};
        filter.ignoreEntity = static_cast<std::uint64_t>(owner);
        // Sweep above the feet so a walkable rise does not read as a wall.
        const auto body = vertical * (radius + 0.25f);
        std::vector<fra::Vec3> path {start};
        float travelled = 0.f;
        while(!blocked && travelled < distance - 1e-3f)
        {
            float step = std::min(MoveTerrain::kSample, distance - travelled);
            const auto from = path.back();
            auto next = from + forward * step;
            next.y += MoveTerrain::Follow(ground, from, next);
            const float length = fra::Distance(from, next);
            if(physics)
            {
                const auto unit = (next - from) / length;
                const auto hit = physics->SphereCast(from + body, unit, radius, length, filter);
                if(hit.hit)
                {
                    next = from + unit * std::clamp(hit.distance, 0.f, length);
                    blocked = true;
                }
            }
            travelled += step;
            path.push_back(next);
        }

        const auto end = path.back();
        const auto tip = blocked ? fra::Vec4 {1.f, 0.55f, 0.15f, 1.f} : color;
        fra::StripStyle style;
        style.blend = fra::BillboardBlend::Alpha;
        auto line = [&](fra::Vec3 a, fra::Vec3 b, float width, fra::Vec4 tint) {
            if(fra::Distance(a, b) < 0.001f)
                return;
            std::array<fra::StripPoint, 2> points {};
            points[0].pos = a;
            points[1].pos = b;
            points[1].u = 1.f;
            for(auto &point : points)
            {
                point.width = width;
                point.color = tint;
            }
            bb.Strip(points, style, right, up);
        };
        const float arrow = std::min(0.42f, fra::Distance(start, end) * 0.4f);
        for(std::size_t i = 1; i < path.size(); ++i)
        {
            line(path[i - 1], path[i], 0.07f, color);
            for(float sign : {-1.f, 1.f})
            {
                const auto offset = side * sign * radius;
                line(path[i - 1] + offset, path[i] + offset, 0.05f, WithAlpha(color, 0.75f));
            }
        }
        for(float sign : {-1.f, 1.f})
        {
            line(end, end - forward * arrow + side * sign * arrow, 0.09f, tip);
        }
        DrawRing(bb, end, vertical, radius, 0.055f, tip, style.blend, right, up);
    }

    void DrawAim(fra::BillboardDraw &bb, fr::Registry &registry, const skr::Arc<fg::Physics> &physics,
                 fr::Entity owner, const MoveDef &move, const fra::Vec3 &origin,
                 const fra::Vec4 &tintColor, const fra::Vec3 &forward, const fra::Vec3 &right, const fra::Vec3 &up)
    {
        const bool shot = move.projectileCount > 0;
        const bool leaf = shot && move.projectileStyle == ProjectileStyle::Leaf;
        const bool ember = shot && move.projectileStyle == ProjectileStyle::Ember;
        const bool bubble = shot && move.projectileStyle == ProjectileStyle::Bubble;
        // Random volleys show their center and cone limits without consuming gameplay RNG.
        const int lanes = !shot || move.projectileSpread <= 0 ? 1
                          : ember || bubble ? move.projectileCount : 3;
        const float radius = shot ? move.projectileRadius : move.radius;
        const float reach = move.lungeDistance + (move.chargeSpeed > 0 ? 0.f : move.range);
        const float life = move.projectileLife > 0 ? move.projectileLife : 1.f;
        fg::QueryFilter filter {};
        filter.ignoreEntity = static_cast<std::uint64_t>(owner);
        fra::StripStyle style;
        style.blend = fra::BillboardBlend::Alpha;
        std::vector<fra::StripPoint> path;
        // Shots are sampled: ballistic ones for their arc, straight ones to follow the floor.
        const int steps = shot ? 32 : 1;
        const bool hugsFloor = shot && !MoveTrajectory::IsBallistic(move.projectileStyle);
        const auto ground = MoveTerrain::Probe(registry, physics);
        const float spawnLift = shot
            ? MoveTerrain::Follow(ground, origin, MoveTrajectory::Spawn(origin, forward)) : 0.f;
        const auto beam = shot ? forward : MoveTerrain::AimBeam(ground, origin, forward, move.range);
        path.reserve(steps + 1);
        for(int i = 0; i < lanes; ++i)
        {
            const float lane = lanes == 1 ? 0.f : 2.f * i / (lanes - 1) - 1.f;
            const auto dir = leaf ? forward : MoveTrajectory::LaneDirection(move, forward, lane);
            fra::Vec3 start = shot ? MoveTrajectory::Spawn(origin, forward)
                : origin + fra::Vec3 {0, 0.6f, 0} + forward * (move.lungeDistance > 0 ? 0.35f : 0.4f);
            start.y += spawnLift;
            if(leaf)
                start += fra::Vec3 {forward.z, 0, -forward.x} * (lane * MoveTrajectory::kLeafRadius);
            if(bubble)
                start += MoveTrajectory::BubbleOffset(dir, lane);

            const bool central = std::abs(lane) < 0.001f;
            const auto color = WithAlpha(tintColor, central ? 0.95f : 0.5f);
            path.clear();
            bool contact = false;
            for(int j = 0; j <= steps; ++j)
            {
                fra::StripPoint point;
                point.u = float(j) / steps;
                point.width = central ? 0.065f : 0.035f;
                point.color = color;
                point.pos = start + (shot ? MoveTrajectory::Flight(move, dir, life * point.u)
                                          : beam * (reach * point.u));
                if(hugsFloor && j > 0)
                {
                    // Same stepwise follow as ProjectileSystem.
                    const auto from = path.back().pos;
                    point.pos = from + MoveTrajectory::Flight(move, dir, life * point.u) -
                                MoveTrajectory::Flight(move, dir, life * path.back().u);
                    point.pos.y += MoveTerrain::Follow(ground, from, point.pos);
                }
                if(physics && j > 0)
                {
                    const auto from = path.back().pos;
                    const auto delta = point.pos - from;
                    const float distance = fra::Length(delta);
                    if(distance > 1e-5f)
                    {
                        const auto unit = delta / distance;
                        const auto hit = physics->SphereCast(from, unit, radius, distance, filter);
                        if(hit.hit)
                        {
                            point.pos = from + unit * hit.distance;
                            contact = true;
                        }
                    }
                }
                path.push_back(point);
                if(contact)
                    break;
            }
            if(fra::Distance(start, path.back().pos) > 0.001f)
            {
                bb.Strip(path, style, right, up);
                if(FxId(move.id) == "water_gun")
                {
                    for(auto &point : path)
                    {
                        point.width = 2.f * radius;
                        point.color.w = 0.18f;
                    }
                    bb.Strip(path, style, right, up);
                }
            }
            if(central || ember || bubble)
            {
                const auto tint = contact ? fra::Vec4 {1.f, 0.75f, 0.2f, color.w} : color;
                DrawRing(bb, path.back().pos, {0, 1, 0}, ember ? MoveTrajectory::kScorchRadius : radius,
                         0.045f, tint, style.blend, right, up);
            }
        }
    }

    void FaceCamera(fra::BillboardDraw &bb, std::uint32_t texture, const fra::Vec3 &center,
                    const fra::Vec3 &right, const fra::Vec3 &up, float diameter, float opacity,
                    fra::Vec3 tint = fra::Vec3 {1.f})
    {
        if(!texture || diameter <= 0.f || opacity <= 0.f)
            return;
        const auto x = right * (0.5f * diameter);
        const auto y = up * (0.5f * diameter);
        fra::ConnectedBillboard quad {};
        quad.c0 = center - x + y;
        quad.c1 = center - x - y;
        quad.c2 = center + x + y;
        quad.c3 = center + x - y;
        quad.textureIndex = texture;
        quad.color0 = quad.color1 = {tint.x, tint.y, tint.z, opacity};
        bb.ConnectedQuads({&quad, 1});
    }

    void Sprite(fra::BillboardDraw &bb, std::uint32_t texture, fra::Vec3 pos,
                float size, float opacity, float angle = 0.0f)
    {
        if(!texture || opacity <= 0 || size <= 0)
            return;
        fra::Billboard sprite;
        sprite.textureIndex = texture;
        sprite.worldPos = pos;
        sprite.size = fra::Vec2(size);
        sprite.color.w = Clamp01(opacity);
        sprite.rotation = angle;
        bb.Quad(sprite);
    }

    void DrawStream(fra::BillboardDraw &bb, std::uint32_t texture, fra::Vec3 start,
                    fra::Vec3 end, float width, float opacity, const fra::Vec3 &right,
                    const fra::Vec3 &up)
    {
        if(!texture || fra::Distance(start, end) < 0.001f)
            return;
        std::array<fra::StripPoint, 2> points {};
        for(int i = 0; i < 2; ++i)
        {
            points[i].pos = i ? end : start;
            points[i].width = width;
            points[i].color = fra::Vec4(1, 1, 1, opacity);
            points[i].u = static_cast<float>(i);
        }
        fra::StripStyle style;
        style.blend = fra::BillboardBlend::Alpha;
        style.textureIndex = texture;
        bb.Strip(points, style, right, up);
    }

    void DrawProjectileTrail(fra::BillboardDraw &bb, const PokemonProjectile &shot,
                             const fra::Vec3 &head, const fra::Vec3 &right, const fra::Vec3 &up)
    {
        const fra::Vec3 velocity {shot.velX, shot.velY, shot.velZ};
        const float duration = MoveTrajectory::TrailDuration(velocity, shot.flightTime);
        if(duration <= 0.f)
            return;

        const bool fire = FxId(shot.moveId) =="ember";
        const fra::Vec4 tail = fire ? fra::Vec4 {1.f, 0.12f, 0.01f, 0.f}
                                    : fra::Vec4 {1.f, 1.f, 1.f, 0.f};
        const fra::Vec4 front = fire ? fra::Vec4 {1.f, 0.78f, 0.18f, 0.9f}
                                     : fra::Vec4 {1.f, 1.f, 1.f, 0.85f};
        std::array<fra::StripPoint, 11> points {};
        for(std::size_t i = 0; i < points.size(); ++i)
        {
            const float u = static_cast<float>(i) / (points.size() - 1);
            auto &point = points[i];
            point.u = u;
            point.pos = head + MoveTrajectory::TrailOffset(velocity, duration * (1.f - u));
            point.width = (fire ? 0.19f : 0.22f) * (0.05f + 0.95f * u);
            point.color = fra::Mix(tail, front, Smooth(u));
        }
        fra::StripStyle style;
        style.blend = fra::BillboardBlend::Alpha;
        bb.Strip(points, style, right, up);
    }

    void DrawBeam(fra::BillboardDraw &bb, const fra::Vec3 &origin,
                  const fra::Vec3 &dir, float length, bool hit, float age, float duration,
                  const fra::Vec4 &core, const fra::Vec4 &outer, const fra::Vec3 &right,
                  const fra::Vec3 &up, float widthScale = 1.f)
    {
        const float alpha = 1.0f - Clamp01(age / duration);
        if(alpha <= 0.0f || length <= 0.0f)
        {
            return;
        }
        // The jet grows out of the muzzle over the first 50 ms, then holds its line.
        const float     grow = Smooth(age / 0.05f);
        const float     reach = length * grow;
        const fra::Vec3 side = Side(dir);
        constexpr int   kSamples = 8;

        auto sample = [&](int k, float lateral, float width, const fra::Vec4 &color) {
            const float s = static_cast<float>(k) / static_cast<float>(kSamples);
            fra::StripPoint p;
            p.pos = origin + dir * (reach * s) + side * (lateral * widthScale);
            // Taper the tip when the beam met nothing, so it fades out instead of ending square.
            const bool tip = k == kSamples && !hit;
            p.width = widthScale * width * (tip ? 0.2f : 1.f);
            p.color = color;
            p.u     = s;
            return p;
        };

        std::vector<fra::StripPoint> coreLine;
        std::vector<fra::StripPoint> outerLine;
        for(int k = 0; k <= kSamples; ++k)
        {
            coreLine.push_back(sample(k, 0.0f, 0.08f, WithAlpha(core, alpha)));
            outerLine.push_back(sample(k, 0.0f, 0.22f, WithAlpha(outer, alpha * 0.5f)));
        }
        fra::StripStyle outerStyle;
        outerStyle.blend = fra::BillboardBlend::Alpha;
        bb.Strip(outerLine, outerStyle, right, up);
        fra::StripStyle coreStyle;
        coreStyle.blend = fra::BillboardBlend::Additive;
        bb.Strip(coreLine, coreStyle, right, up);

        // Two thin strands that ripple along the jet.
        for(int strand = 0; strand < 2; ++strand)
        {
            std::vector<fra::StripPoint> line;
            for(int k = 0; k <= kSamples; ++k)
            {
                const float s       = static_cast<float>(k) / static_cast<float>(kSamples);
                const float lateral = 0.07f * std::sin(s * 10.0f - age * 16.0f +
                                                       static_cast<float>(strand) * 3.14159f);
                line.push_back(sample(k, lateral, 0.03f, WithAlpha(outer, alpha)));
            }
            bb.Strip(line, outerStyle, right, up);
        }
    }

    void DrawWaterJet(fra::BillboardDraw &bb, const MoveFxInstance &fx, std::uint32_t texture,
                      const fra::Vec3 &towardCamera)
    {
        const float grow = Smooth(fx.age / 0.05f);
        const float sustain = Smooth((fx.duration - fx.age) / 0.09f);
        const float reach = fx.length * grow;
        if(reach < 0.01f || sustain <= 0.0f || fra::Dot(fx.dir, fx.dir) < 1e-6f)
        {
            return;
        }

        const auto axis = fra::Normalize(fx.dir);
        const auto side = Side(axis);
        const auto vertical = fra::Cross(axis, side);
        const float spread = 0.5f * fx.beamWidth;
        const float radius = std::min(reach * 0.55f, spread * std::sqrt(grow * sustain));
        constexpr int steps = 36;
        constexpr int sides = 10;
        struct Section
        {
            fra::Vec3 core[sides];
            fra::Vec3 edge[sides];
            fra::Vec4 heat;
            float u[sides / 2];
        };
        Section prev {};
        std::vector<fra::ConnectedBillboard> quads;
        quads.reserve(steps * (sides + sides / 2) + 64);
        for(int k = 0; k <= steps; ++k)
        {
            const float t = static_cast<float>(k) / steps;
            const float wave = 12.0f * t - 32.0f * fx.age;
            constexpr float sway = 0.035f;
            const auto center = fx.origin + axis * (reach * t)
                                + radius * t * (vertical * (sway * std::sin(wave))
                                                + side * (sway * std::cos(1.3f * wave)));
            const float profile = 0.23f + 0.55f * t;
            const float cap = Smooth((1.f - t) / 0.04f);
            const float coreRadius = radius * profile * std::sqrt(cap) * Smooth(t / 0.03f);
            Section cur {};
            cur.heat = fra::Vec4 {0.08f, 0.63f, 1.f, 0.78f};
            cur.heat.w *= sustain;
            for(int j = 0; j < sides; ++j)
            {
                const float phase = kTwoPi * j / sides;
                const float angle = phase + t * (0.7f + 0.26f * std::sin(wave + phase));
                const auto radial = side * std::cos(angle) + vertical * std::sin(angle);
                const float ripple = std::sin(wave + 3.f * phase)
                                     + 0.45f * std::cos(1.7f * wave - 2.f * phase);
                cur.core[j] = center + radial * (coreRadius * (1.f + 0.045f * ripple));
                const float envelope = profile * 1.45f;
                cur.edge[j] = center + radial * (radius * envelope * (1.f + 0.14f * t * ripple));
                if(j < sides / 2)
                    cur.u[j] = t + 0.23f * t * (1.f - t) * std::cos(wave + phase * 2.f);
            }
            if(k > 0)
            {
                for(int j = 0; j < sides; ++j)
                {
                    const int next = (j + 1) % sides;
                    auto &q = quads.emplace_back();
                    q.c0 = prev.core[j];
                    q.c1 = prev.core[next];
                    q.c2 = cur.core[j];
                    q.c3 = cur.core[next];
                    q.color0 = prev.heat;
                    q.color1 = cur.heat;
                    if(j % 5 == 1)
                        q.color0 = q.color1 = {0.58f, 1.f, 1.f, 0.88f * sustain};
                }
                // Span opposite edges with twisting sheets of flowing texture.
                for(int j = 0; j < sides / 2; ++j)
                {
                    const int opposite = j + sides / 2;
                    auto &q = quads.emplace_back();
                    q.c0 = prev.edge[j];
                    q.c1 = prev.edge[opposite];
                    q.c2 = cur.edge[j];
                    q.c3 = cur.edge[opposite];
                    q.textureIndex = texture;
                    q.uvRect = {prev.u[j], 0.f, cur.u[j], 1.f};
                    q.color0 = q.color1 = {1.f, 1.f, 1.f, 0.48f * sustain};
                }
            }
            prev = cur;
        }

        // Stagger particle births analytically so motion is independent of frame rate.
        for(int i = 0; i < 32; ++i)
        {
            const float cycle = fx.age / 0.14f + i * 0.618034f;
            const float life = cycle - std::floor(cycle);
            const float angle = i * 2.4f + life * 0.65f;
            const auto radial = side * std::cos(angle) + vertical * std::sin(angle);
            const auto tangent = fra::Cross(axis, radial);
            const bool foam = fx.hit && grow >= 1.f && i % 2 == 0;
            const float t = foam ? 1.f - life * 0.055f : 0.24f + 0.76f * life;
            const float offset = foam ? 0.42f + life * 1.5f : 0.25f + life * 1.12f;
            const auto pos = fx.origin + axis * (reach * t) + radial * (radius * offset)
                             + vertical * (radius * life * life * -0.48f);
            const float size = radius * std::sin(kTwoPi * 0.5f * life)
                               * (foam ? 0.19f : 0.068f);
            const auto along = (foam ? radial : axis) * size;
            const auto across = tangent * (size * 0.56f);
            const auto bend = radial * (size * 0.65f);
            const auto color = fra::Vec4 {0.76f, 1.f, 1.f, sustain};
            // Two tapered halves form a curved droplet.
            for(float sign : {-1.f, 1.f})
            {
                auto &q = quads.emplace_back();
                q.c0 = pos - across;
                q.c1 = pos + across;
                q.c2 = q.c3 = pos + along * (1.6f * sign) + bend;
                q.color0 = q.color1 = color;
            }
        }

        // Connected alpha quads are submitted in draw order.
        auto depth = [&](const fra::ConnectedBillboard &q) {
            return fra::Dot(q.c0 + q.c1 + q.c2 + q.c3, towardCamera);
        };
        std::sort(quads.begin(), quads.end(), [&](const auto &a, const auto &b) {
            return depth(a) < depth(b);
        });
        bb.ConnectedQuads(quads);
    }

    void DrawVineWhip(fra::BillboardDraw &bb, const MoveFxInstance &fx,
                      const fra::Vec3 &right, const fra::Vec3 &up)
    {
        const fra::Vec3 flat {fx.dir.x, 0.0f, fx.dir.z};
        const fra::Vec3 dir = fra::Dot(flat, flat) > 1e-6f ? fra::Normalize(flat)
                                                           : fra::Vec3 {0.0f, 0.0f, 1.0f};
        const bool released = fx.releaseAge >= 0.0f;
        const float elapsed = fx.age - fx.releaseAge;
        const float charge = Smooth((released ? fx.releaseAge : fx.age) / 0.2f);
        const float strike = released ? Smooth(elapsed / 0.04f) : 0.0f;
        const float retract = released ? Smooth((elapsed - 0.04f) / 0.16f) : 0.0f;
        const fra::Vec3 reach = fra::Mix(dir * (1.1f * charge), fx.end - fx.origin, strike)
                                * (1.0f - retract);
        const float length = fra::Length(reach);
        if(length < 0.05f)
        {
            return;
        }

        const fra::Vec3 side = Side(reach / length);
        constexpr fra::Vec3 vertical {0.0f, 1.0f, 0.0f};
        const float spread = std::min(0.85f, length * 0.65f);
        fra::SplineRope rope;
        rope.baseRadius = 0.035f;
        rope.tipRadius  = 0.022f;
        rope.color0     = {0.22f, 0.62f, 0.16f, 1.0f};
        rope.color1     = {0.42f, 0.85f, 0.28f, 1.0f};
        rope.blend      = fra::BillboardBlend::Alpha;
        rope.segments   = 40;
        constexpr int steps = 16;
        rope.controlPoints.reserve(steps + 1);
        for(int i = 0; i < 2; ++i)
        {
            const float sign = i == 0 ? -1.0f : 1.0f;
            const float phase = fx.vinePhases[i];
            const float speed = 18.0f + 4.0f * std::cos(phase);
            rope.controlPoints.clear();
            for(int k = 0; k <= steps; ++k)
            {
                const float t = static_cast<float>(k) / steps;
                // Open wide, then cross. Fade the traveling wave at both ends.
                const float envelope = 4.0f * t * (1.0f - t);
                const float wave = kTwoPi * 1.35f * t - speed * fx.age + phase;
                const float arc = std::sin(kTwoPi * 0.73f * t);
                const float lateral = sign * arc * (1.0f - 0.65f * strike * t)
                                      + 0.3f * envelope * std::sin(wave);
                const float lift = envelope * (0.16f + 0.24f * std::cos(wave) + sign * 0.08f);
                rope.controlPoints.push_back(fx.origin + reach * t +
                                             spread * (side * lateral + vertical * lift));
            }
            rope.Submit(bb, right, up);
        }
    }
    using MoveTile = MoveGeometry::Tile;

    struct MovePainter
    {
        fra::BillboardDraw &bb;
        fra::Vec3 right, up;
        std::uint32_t atlas, dust;
        const fra::Vec3 vertical {0, 1, 0};

        void Tile(MoveTile tile, fra::Vec3 center, fra::Vec3 x, fra::Vec3 y, float alpha) const
        {
            if(alpha <= 0.f)
                return;
            fra::ConnectedBillboard quad {};
            quad.c0 = center - x + y;
            quad.c1 = center - x - y;
            quad.c2 = center + x + y;
            quad.c3 = center + x - y;
            quad.textureIndex = atlas;
            quad.color0 = quad.color1 = {1, 1, 1, alpha};
            if(atlas)
                quad.uvRect = MoveGeometry::TileRect(tile);
            else
            {
                // Use a tapered streak or a tinted puff on renderers without compute.
                if(tile == MoveTile::Bolt)
                {
                    Stroke(center - x, center + x, 0.08f, {2, 1.6f, 0.2f, alpha});
                    return;
                }
                const std::array<fra::Vec3, 8> colors {{
                    {2, 1.6f, 0.2f}, {0.2f, 0.7f, 1.8f}, {1, 0.2f, 1.6f}, {2, 0.45f, 0.03f},
                    {2, 0.1f, 0.03f}, {2, 0.45f, 1.1f}, {1.5f, 0.65f, 0.1f}, {0.3f, 0.15f, 0.1f}
                }};
                quad.textureIndex = dust;
                quad.color0 = quad.color1 = fra::Vec4(colors[static_cast<int>(tile)], alpha);
            }
            bb.ConnectedQuads({&quad, 1});
        }

        void Stamp(MoveTile tile, fra::Vec3 center, float size, float alpha) const
        {
            Tile(tile, center, right * size, up * size, alpha);
        }

        void Ring(fra::Vec3 center, fra::Vec3 axis, float radius, fra::Vec4 color) const
        {
            DrawRing(bb, center, axis, radius, 0.036f, color, fra::BillboardBlend::Additive, right, up);
        }

        void Stroke(fra::Vec3 a, fra::Vec3 b, float width, fra::Vec4 color) const
        {
            if(fra::Distance(a, b) < 0.001f)
                return;
            std::array<fra::StripPoint, 2> line {};
            line[0].pos = a;
            line[1].pos = b;
            line[1].u = 1.f;
            line[0].width = width;
            line[1].width = width * 0.15f;
            line[0].color = line[1].color = color;
            bb.Strip(line, fra::StripStyle {}, right, up);
        }

        // A spinning six-sided stone with two uneven caps. Submit only the
        // camera-facing triangles since translucent quads do not write depth.
        void Rock(fra::Vec3 center, float size, float angle, float alpha) const
        {
            const auto view = fra::Cross(right, up);
            const auto light = fra::Normalize(fra::Vec3 {-0.45f, 1, 0.3f});
            std::array<fra::ConnectedBillboard, 12> faces {};
            std::size_t count = 0;
            for(const auto &triangle : MoveGeometry::Rock(angle))
            {
                if(fra::Dot(triangle.normal, view) <= 0.f)
                    continue;
                const float shade = 0.26f + 0.74f * std::max(0.f, fra::Dot(triangle.normal, light));
                auto &face = faces[count++];
                face.c0 = center + triangle.a * size;
                face.c1 = center + triangle.b * size;
                face.c2 = face.c3 = center + triangle.tip * size;
                face.color0 = face.color1 = {0.54f * shade, 0.36f * shade, 0.23f * shade, alpha};
            }
            bb.ConnectedQuads({faces.data(), count});
        }

        void Flight(const PokemonProjectile &shot, fra::Vec3 head, float size) const
        {
            const auto &id = shot.moveId;
            const float t = shot.flightTime;
            const float phase = 14.f * t + shot.wavePhase;
            const float fade = Smooth(shot.life / 0.065f);
            const fra::Vec3 velocity {shot.velX, 0, shot.velZ};
            const auto dir = fra::Length(velocity) > 0.001f ? fra::Normalize(velocity) : right;
            const auto side = Side(dir);
            const auto tail = head - velocity * std::min(t, 0.105f);
            const fra::Vec4 violet {1.2f, 0.24f, 1.8f, fade};
            if(id == "rock_throw")
            {
                Rock(head, size, phase, fade);
                Sprite(bb, dust, tail, size * 1.4f, fade * 0.45f, phase);
            }
            else if(id == "thunder" || id == "thundershock" || id == "thunder_wave")
            {
                const int count = id == "thunder" ? 3 : 1;
                for(int i = 0; i < count; ++i)
                {
                    const auto offset = side * ((i == 1 ? -1.f : 1.f) * i * 0.22f);
                    const auto start = tail + offset - dir * 0.12f;
                    Tile(MoveTile::Bolt, (head + start) * 0.5f, (head - start) * 0.56f,
                         (i == 1 ? side : vertical) * (size * 1.9f), fade);
                }
                Ring(head, id == "thunder_wave" ? dir : fra::Cross(right, up),
                     size * (id == "thunder_wave" ? 1.8f : 0.46f), {2, 1.5f, 0.1f, fade});
            }
            else if(id == "psywave" || id == "psychic")
            {
                const bool focus = id == "psychic";
                for(int i = 0; i < 3; ++i)
                {
                    const float a = phase + i * 2.1f;
                    const auto axis = focus ? dir + side * std::cos(a) + vertical * std::sin(a) : dir;
                    Ring(fra::Mix(head, tail, focus ? 0.f : i * 0.42f), fra::Normalize(axis),
                         size * (1.f + 0.28f * std::sin(a)), WithAlpha(violet, 1.f - i * 0.2f));
                }
            }
            else if(id == "string_shot")
            {
                std::array<fra::StripPoint, 25> thread {};
                for(int i = 0; i < 25; ++i)
                {
                    auto &p = thread[i];
                    p.u = i / 24.f;
                    const float a = p.u * 24.f - phase;
                    p.pos = head - velocity * (std::min(t, 0.28f) * p.u)
                          + (side * std::cos(a) + vertical * std::sin(a)) * (0.12f * (1.f - p.u));
                    p.color = {1, 1, 0.86f, fade * (1.f - p.u)};
                    p.width = 0.052f;
                }
                bb.Strip(thread, fra::StripStyle {}, right, up);
            }
            else if(id == "glare")
                Stamp(MoveTile::Eye, head, 0.36f, fade);
            else if(id == "sing" || id == "stun_spore")
            {
                const bool song = id == "sing";
                if(song)
                    Ring(head, dir, 0.29f, {1.f, 0.35f, 0.76f, fade});
                for(int i = 0; i < (song ? 3 : 9); ++i)
                {
                    const float a = phase + i * 2.4f;
                    const auto offset = (side * std::cos(a) + vertical * std::sin(a)) * 0.17f;
                    Stamp(song ? MoveTile::Note : MoveTile::Spore,
                          fra::Mix(head, tail, i * (song ? 0.35f : 0.09f)) + offset,
                          song ? 0.2f : 0.09f, fade);
                }
            }
            else
            {
                const bool fire = id == "fire_blast";
                const bool acid = id == "acid";
                const auto tile = fire ? MoveTile::Fire : acid ? MoveTile::Acid : MoveTile::Water;
                const auto color = fire ? fra::Vec4 {2, 0.45f, 0.03f, fade} :
                                   acid ? violet : fra::Vec4 {0.22f, 0.76f, 1.6f, fade};
                Stroke(head, tail, size * 1.4f, color);
                for(int i = 3; i >= 0; --i)
                {
                    const float u = i * 0.25f;
                    const auto p = fra::Mix(head, tail, u) + vertical * (size * u * std::sin(phase + i));
                    Stamp(tile, p, size * (1.45f - u), fade * (1.f - u));
                }
            }
        }

        void Jaws(std::string_view id, fra::Vec3 center, float t, float fade) const
        {
            const bool bug = id == "bug_bite";
            const bool fang = id == "hyper_fang";
            const auto x = bug ? up : right;
            const auto y = bug ? right : up;
            const float gap = 0.085f + 0.34f * (1.f - Smooth(t * 2.7f));
            for(float sign : {-1.f, 1.f})
            {
                const auto base = center + y * (sign * gap);
                for(int i = -2; i <= 2; ++i)
                {
                    if(bug && std::abs(i) != 1)
                        continue;
                    const auto root = base + x * (i * 0.135f) + y * (sign * (0.08f - 0.022f * i * i));
                    const float length = bug || (fang && std::abs(i) == 2) ? 0.34f : 0.15f;
                    fra::ConnectedBillboard tooth {};
                    tooth.c0 = root - x * 0.065f;
                    tooth.c1 = root + x * 0.065f;
                    tooth.c2 = tooth.c3 = root - y * (length * sign) - x * (i * 0.026f);
                    tooth.color0 = bug ? fra::Vec4 {0.4f, 0.85f, 0.09f, fade} :
                                         fra::Vec4 {0.75f, 0.28f, 0.25f, fade};
                    tooth.color1 = {1.9f, 1.7f, 1.3f, fade};
                    bb.ConnectedQuads({&tooth, 1});
                }
            }
        }

        void Impact(const MoveFxInstance &fx, fra::Vec3 center, float t) const
        {
            const auto id = fx.moveId;
            const float fade = 1.f - Smooth(t);
            const float spread = 1.f - (1.f - t) * (1.f - t);
            const auto view = fra::Cross(right, up);
            const auto ground = fx.origin - vertical * 0.56f;
            const auto side = Side(fx.dir);
            const fra::Vec4 gold {2.f, 1.2f, 0.26f, fade};
            if(fx.follow)
            {
                if(id == "glare")
                    Stamp(MoveTile::Eye, center, 0.48f * spread, fade);
                else if(id == "earthquake" || id == "body_slam")
                {
                    for(float sign : {-1.f, 1.f})
                        Sprite(bb, dust, ground + side * (sign * spread * 0.5f), 0.6f * spread, fade, sign * t);
                }
                else
                {
                    for(int i = -2; i <= 2; ++i)
                    {
                        const auto p = fx.origin + side * (i * 0.14f) - vertical * (0.07f * i * i);
                        Stroke(p, p - fx.dir * (1.45f - 0.21f * std::abs(i)), 0.06f, {1, 1, 1, fade});
                    }
                    if(id == "take_down")
                        Sprite(bb, dust, ground - fx.dir * 0.4f, 0.95f, fade);
                }
                return;
            }
            if(id == "bite" || id == "bug_bite" || id == "hyper_fang")
            {
                Jaws(id, center, t, fade);
                if(fx.hit && t > 0.28f)
                    Ring(center, view, (t - 0.28f) * 0.86f, gold);
            }
            else if(id == "earthquake" || id == "body_slam" || id == "rock_throw")
            {
                const bool quake = id == "earthquake";
                const auto base = id == "rock_throw" ? fx.origin : ground;
                const float radius = (quake ? 1.55f : 0.8f) * spread;
                if(quake && atlas)
                    Tile(MoveTile::Crack, base, {radius, 0, 0}, {0, 0, radius}, 1.f - Smooth(2.f*t - 1.f));
                Ring(base, vertical, radius + 0.03f, gold);
                for(int i = 0; i < 8; ++i)
                {
                    const float a = i * kTwoPi / 8.f;
                    const auto p = base + fra::Vec3 {std::cos(a), 0, std::sin(a)} * radius;
                    if(i % 2 == 0)
                        Sprite(bb, dust, p + vertical * 0.12f, 0.35f + 0.6f * spread, fade, a);
                    if(id != "body_slam")
                        Rock(p + vertical * ((1.4f + i * 0.21f) * t * (1.f - t)),
                             (0.08f + 0.02f * (i % 3)) * fade, a + t * 8.f, fade);
                }
            }
            else if(id == "thunder" || id == "thundershock" || id == "thunder_wave")
            {
                const int count = id == "thunder" ? 7 : 4;
                for(int i = 0; i < count; ++i)
                {
                    const float a = kTwoPi * i / count + t;
                    const auto radial = right * std::cos(a) + up * std::sin(a);
                    const auto tangent = up * std::cos(a) - right * std::sin(a);
                    const bool wave = id == "thunder_wave";
                    Tile(MoveTile::Bolt, center + radial * (wave ? 0.33f : spread * 0.45f),
                         (wave ? tangent : radial) * (count == 7 ? 0.52f : 0.33f),
                         (wave ? radial : tangent) * 0.3f, fade);
                }
            }
            else if(id == "psychic" || id == "psywave" || id == "sing" || id == "glare")
            {
                const float radius = id == "psychic" ? 1.f - spread : spread;
                Ring(center, view, 0.05f + radius * 0.67f, {1.45f, 0.22f, 1.5f, fade});
                if(id == "sing")
                    Stamp(MoveTile::Note, center + up * spread, 0.32f, fade);
                if(id == "glare")
                    Stamp(MoveTile::Eye, center, 0.55f, fade);
            }
            else if(id == "string_shot")
            {
                for(int i = -2; i <= 2; ++i)
                {
                    const auto offset = up * (i * 0.11f);
                    Stroke(center - right * 0.36f + offset, center + right * 0.36f - offset * 0.6f,
                           0.055f, {1, 1, 0.9f, fade});
                }
            }
            else if(id == "fire_blast" || id == "hydro_pump" || id == "acid" || id == "stun_spore")
            {
                const auto tile = id == "fire_blast" ? MoveTile::Fire : id == "acid" ? MoveTile::Acid :
                                  id == "stun_spore" ? MoveTile::Spore : MoveTile::Water;
                for(int i = 0; i < 7; ++i)
                {
                    const float a = kTwoPi * i / 7.f;
                    const float lift = tile == MoveTile::Spore ? t : -t * t;
                    const auto p = center + (right * std::cos(a) + up * std::sin(a)) * (spread * 0.63f);
                    Stamp(tile, p + vertical * lift, (tile == MoveTile::Fire ? 0.45f : 0.14f) * fade, fade);
                }
            }
            else if(id == "mega_kick" || id == "karate_chop")
            {
                std::array<fra::StripPoint, 13> slash {};
                for(int i = 0; i <= 12; ++i)
                {
                    auto &p = slash[i];
                    p.u = i / 12.f;
                    const float x = p.u * 2.f - 1.f;
                    const float y = id == "mega_kick" ? 0.65f*x*x + x - 0.4f : -x;
                    p.pos = center + (right * x + up * y) * (0.28f + 0.35f * spread);
                    p.width = 0.17f * (1.f - x*x);
                    p.color = gold;
                }
                bb.Strip(slash, fra::StripStyle {}, right, up);
            }
            else
            {
                const int count = id == "fury_attack" ? 3 : 1;
                for(int i = 0; i < count; ++i)
                {
                    const float age = t - i * 0.19f;
                    if(age <= 0.f)
                        continue;
                    const auto p = center + right * (i * 0.16f) + up * (i == 1 ? 0.18f : 0.f);
                    Ring(p, fx.dir, 0.06f + age * (id == "take_down" ? 1.1f : 0.56f), gold);
                    Stroke(p, p - fx.dir * 0.86f, 0.16f, gold);
                }
            }
        }
    };
} // namespace

MoveFxRenderSystem::MoveFxRenderSystem(const skr::Arc<fr::Registry> &registry,
                                       const skr::Arc<fg::Scene> &scene,
                                       const skr::Arc<fra::TexturePool> &textures,
                                       const skr::Arc<fg::AssetRegistry> &assets,
                                       const skr::Arc<fg::Physics> &physics,
                                       const skr::Arc<skr::ServiceProvider> &services)
    : fr::System(registry), mScene(scene), mPhysics(physics)
{
    if(textures && assets)
    {
        auto load = [&](const char *file) -> std::uint32_t {
            const auto path = assets->ResourcesRoot() / "Textures/VFX" / file;
            if(const auto handle = textures->CreateTextureFromFile(path.string()))
                return fra::TexturePool::BindlessIndex(*handle);
            return 0;
        };
        try
        {
            const auto path = std::filesystem::absolute(assets->ResourcesRoot() / "Shaders/Post/flamethrower.frag.spv");
            if(scene && scene->GetRenderer() && std::filesystem::exists(path))
            {
                mJetRenderer = scene->GetRenderer();
                mFirePass = mJetRenderer->CreatePass<FireJets>({
                    .name = "Fire moves",
                    .fragment = path.generic_string(),
                    .stage = fra::PassStage::AfterTransparency,
                    .readsScene = true,
                });
                if(mFirePass)
                    mFirePass->SetEnabled(false);
            }
        }
        catch(const std::exception &error)
        {
            std::fprintf(stderr, "Flamethrower using fallback: %s\n", error.what());
        }
        mHeadbutt = load("headbutt.png");
        mSpeed = load("speed.png");
        mJet = load("jet.png");
        mClaw = load("claw.png");
        mTailFlame = load("tail_flame.png");
        mCenterFlame = load("tail_flame_center.png");
        if(!mCenterFlame)
            mCenterFlame = mTailFlame;
        mForkFlame = load("tail_flame_fork.png");
        if(!mForkFlame)
            mForkFlame = mTailFlame;
        mDrain = load("leech_drain.png");
        mSandDust = load("sand_dust.png");
        mLeaf = load("razor_leaf.png");
        mBubble = load("bubble.png");
        mSplash = load("splash.png");
        mScorch = load("scorch.png");
    }
    if(services && assets && scene && scene->GetRenderer())
    {
        try
        {
            const auto fire = std::filesystem::absolute(assets->ResourcesRoot() / "Shaders/Post/tail_flame.comp.spv");
            if(std::filesystem::exists(fire))
            {
                auto compute = scene->GetRenderer()->GetCompute();
                mFireShader = compute->CreateShader(fire.generic_string());
                mFireImage = compute->CreateImage2D({kFireSize, kFireSize, fra::ComputeFormat::RGBA16Float});
                mFireShader->Bind(0, mFireImage);
                mFireTexture = fra::TexturePool::BindlessIndex(mFireImage->AsTexture());
            }
        }
        catch(const std::exception &error)
        {
            std::fprintf(stderr, "Tail flame using sprites: %s\n", error.what());
        }

        try
        {
            const auto path = std::filesystem::absolute(assets->ResourcesRoot() / "Shaders/Post/move_atlas.comp.spv");
            auto compute = scene->GetRenderer()->GetCompute();
            if(compute && std::filesystem::exists(path))
            {
                mMoveShader = compute->CreateShader(path.generic_string());
                mMoveImage = compute->CreateImage2D({MoveGeometry::kWidth, MoveGeometry::kHeight,
                                                      fra::ComputeFormat::RGBA16Float});
                mMoveShader->Bind(0, mMoveImage);
                mMoveTexture = fra::TexturePool::BindlessIndex(mMoveImage->AsTexture());
            }
        }
        catch(const std::exception &error)
        {
            std::fprintf(stderr, "Move atlas unavailable: %s\n", error.what());
        }

        const auto path = assets->ResourcesRoot() / "Shaders/Post/tail_heat.frag.spv";
        const auto engine = services->GetService<fra::EngineOptions>();
        const auto options = services->GetService<fra::WindowOptions>();
        if(!engine || !options || !std::filesystem::exists(path))
            return;
        mReverseZ = fra::HasFlag(options->renderFlags, fra::RenderFlags::ReverseZ);
        const auto builder = services->GetService<fra::PostProcessBuilder>();
        const auto shader = std::filesystem::relative(path, engine->shaderRoot).generic_string();
        mTailHeat = builder->SetName("PokemonTailHeatAfterVfx").SetFragment(shader)
            .SetInputs({fra::PostProcessInput::SceneColor, fra::PostProcessInput::Depth})
            .SetPushConstantSize(sizeof(TailHeat)).Build();
        if(mTailHeat)
        {
            mTailHeat->SetEnabled(false);
            auto advanced = fra::Advanced(*scene->GetRenderer());
            // Sample the HDR scene after BillboardVfx has drawn the flames.
            auto stage = mTailHeat->MakeStage();
            if(!advanced.ReplaceFrameStage("PokemonTailHeatAfterVfx", stage) &&
               !advanced.InsertFrameStage("Upscale", std::move(stage)))
                mTailHeat.reset();
        }
    }
}

MoveFxRenderSystem::~MoveFxRenderSystem()
{
    if(mFirePass)
        mJetRenderer->RemovePass(mFirePass);
    if(mTailHeat)
        mTailHeat->SetEnabled(false);
}

void MoveFxRenderSystem::PostUpdate(float deltaTime)
{
    if(deltaTime <= 0.0f || !mScene)
    {
        return;
    }
    const auto &renderer = mScene->GetRenderer();
    if(!renderer)
    {
        return;
    }

    // Camera basis for ribbons and rings (same lookup as LeechSeedRenderSystem).
    fra::Vec3 right {1.0f, 0.0f, 0.0f};
    fra::Vec3 up {0.0f, 1.0f, 0.0f};
    TailHeat heat {};
    fra::Vec3 eye {};
    std::size_t heatCount = 0;
    fr::Entity camera = fr::NullEntity;
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, fg::WorldTransformComponent &, fg::CameraComponent &component) {
            if(camera == fr::NullEntity && component.primary)
            {
                camera = entity;
                heat.camera = {0.5f / std::tan(fra::Radians(component.fovDegrees) * 0.5f),
                               component.nearPlane, component.farPlane, mReverseZ ? 1.f : 0.f};
            }
        });
    if(camera != fr::NullEntity)
    {
        const auto pose = fg::TransformUtil::GetWorldPose(*mRegistry, camera);
        const fra::Quat rot = pose.rotation;
        eye = pose.position;
        right               = fra::Normalize(rot * fra::Vec3 {1.0f, 0.0f, 0.0f});
        up                  = fra::Normalize(rot * fra::Vec3 {0.0f, 1.0f, 0.0f});
    }

    auto &bb = renderer->GetBillboardDraw();

    bool fireUpdated = false;
    mFlameTime = std::fmod(mFlameTime + deltaTime, 120.f);
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, fg::NameComponent &name, fg::LightComponent &,
            fg::WorldTransformComponent &world) {
            if(name.name != "CharmanderTailFlame" || (!mTailFlame && !mFireTexture))
                return;
            const float phase = static_cast<float>(static_cast<std::uint64_t>(entity) % 97) * 0.13f;
            const float wave = std::sin(mFlameTime * kTwoPi * 3.f + phase);
            const fra::Vec3 base = fra::Vec3(world.matrix[3]) + fra::Cross(right, up) * 0.055f;
            const float size = 0.36f + 0.027f * wave;
            if(mTailHeat && camera != fr::NullEntity)
            {
                const auto delta = base + up * (0.78f * size) - eye;
                const float z = -fra::Dot(delta, fra::Cross(right, up));
                const float x = fra::Dot(delta, right);
                const float y = fra::Dot(delta, up);
                if(z > 0.2f && z < 12.f && std::abs(y) * heat.camera.x < z * 0.5f + 0.4f &&
                   std::abs(x) * heat.camera.x < z * 1.2f + 0.3f)
                {
                    // Bound the screen pass and keep the nearest flames in crowds.
                    const auto at = std::lower_bound(heat.zones.begin(), heat.zones.begin() + heatCount,
                        z, [](const auto &zone, float depth) { return zone.z < depth; });
                    if(at != heat.zones.end())
                    {
                        heatCount = std::min(heatCount + 1, heat.zones.size());
                        std::move_backward(at, heat.zones.begin() + heatCount - 1, heat.zones.begin() + heatCount);
                        *at = {x, y, z, 0.56f * size};
                    }
                }
            }
            const auto center = base + up * (0.36f * size);
            if(mFireTexture && !fireUpdated)
            {
                try
                {
                    mFireShader->SetConstants(mFlameTime);
                    mFireShader->DispatchThreads(kFireSize, kFireSize);
                    fireUpdated = true;
                }
                catch(const std::exception &error)
                {
                    std::fprintf(stderr, "Tail flame using sprites: %s\n", error.what());
                    mFireTexture = 0;
                }
            }
            if(mFireTexture)
                FaceCamera(bb, mFireTexture, center, right, -up, size, 1.f);
            else
            {
                const std::array frames {mTailFlame, mCenterFlame, mForkFlame, mCenterFlame};
                const float frame = mFlameTime * 8.f + phase;
                const int index = static_cast<int>(frame);
                const float mix = Smooth(frame - index);
                FaceCamera(bb, frames[index % frames.size()], center, right, -up, size, 1.f - mix * mix);
                FaceCamera(bb, frames[(index + 1) % frames.size()], center, right, -up, size, mix);
            }
        });

    if(mTailHeat)
    {
        heat.clock = {mFlameTime, static_cast<float>(heatCount), 0.f, 0.f};
        mTailHeat->SetPushConstants(heat);
        mTailHeat->SetEnabled(heatCount > 0);
    }

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity, LeechDrainOrb &orb, fg::TransformComponent &pose) {
            const float t = Clamp01(orb.t);
            const float bloom = Smooth(t / 0.2f) * (1.f - Smooth((t - 0.76f) / 0.24f));
            const auto facing = fra::Cross(right, up);
            const auto center = pose.position + facing * 0.32f;
            FaceCamera(bb, mDrain, center, right, up, 0.62f * bloom, 1.f);
            // A pulse expands into the recipient as the seed's light contracts.
            if(t > 0.74f)
            {
                const float fade = Smooth((t - 0.74f) / 0.26f);
                DrawRing(bb, center, facing, 0.15f + 0.48f * fade, 0.06f * (1.f - fade),
                         {0.58f, 1.f, 0.28f, 1.f - fade}, fra::BillboardBlend::Additive, right, up);
            }
        });

    auto dust = [&](const fra::Vec3 &center, float size, float opacity, float angle) {
        const auto x = right * std::cos(angle) + up * std::sin(angle);
        const auto y = up * std::cos(angle) - right * std::sin(angle);
        FaceCamera(bb, mSandDust, center, x, -y, size, opacity);
    };

    // Update the shared atlas at most once, only while moves are visible.
    bool updated = false;
    auto painter = [&]() {
        if(mMoveTexture && !updated)
        {
            try
            {
                mMoveShader->SetConstants(mFlameTime);
                mMoveShader->DispatchThreads(MoveGeometry::kWidth, MoveGeometry::kHeight);
                updated = true;
            }
            catch(const std::exception &error)
            {
                std::fprintf(stderr, "Move atlas using fallback: %s\n", error.what());
                mMoveTexture = 0;
            }
        }
        return MovePainter {bb, right, up, mMoveTexture, mSandDust};
    };

    if(mFirePass)
    {
        mFirePass->params.count = 0;
        mFirePass->params.emberCount = 0;
    }
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity, PokemonProjectile &shot, fg::TransformComponent &pose) {
            if(!shot.consumed && shot.life > 0.f && FxId(shot.moveId) == "orb")
            {
                painter().Flight(shot, pose.position, pose.scale.x);
                return;
            }
            if(mFirePass && FxId(shot.moveId) =="ember" && !shot.consumed && shot.life > 0.f)
            {
                auto &fx = mFirePass->params;
                if(fx.emberCount < fx.embers.size())
                {
                    const float radius = shot.grounded ? shot.radius * Smooth(shot.life / 0.35f)
                                                       : shot.radius * 2.1f;
                    const auto center = pose.position + fra::Vec3{0.f, radius * 0.46f, 0.f};
                    fx.embers[fx.emberCount++] = fra::Vec4(center, radius);
                }
            }
            if(FxId(shot.moveId) =="sand_attack" && !shot.consumed)
            {
                // Successive puffs stay at their emission points as the leading cloud advances.
                const fra::Vec3 velocity {shot.velX, 0, shot.velZ};
                const auto side = Side(velocity);
                const float fade = Smooth(shot.life / 0.12f);
                // Each puff inherits the width of the cloud when it was emitted.
                constexpr float spreadTime = 0.43f;
                constexpr float interval = 0.05f;
                const int last = int(shot.flightTime / interval);
                for(int i = std::max(0, last - 4); i <= last; ++i)
                {
                    const float age = shot.flightTime - i * interval;
                    const float t = age / 0.22f;
                    const float spread = Smooth(i * interval / spreadTime);
                    const float offset = (i % 2 ? -1.f : 1.f) * (0.04f + 0.38f * spread + 0.28f * t);
                    const auto center = pose.position - velocity * age + side * offset
                                      + fra::Vec3 {0, -0.58f + 0.18f * spread + 0.28f * t, 0};
                    dust(center, (0.28f + 0.62f * spread) * (1.f + Smooth(t)),
                         fade * Smooth(age / 0.04f) * (1.f - Smooth(t)), offset * 0.55f);
                }
                const float grow = Smooth(shot.flightTime / spreadTime);
                const float size = 0.32f + 1.92f * grow;
                const auto center = pose.position + fra::Vec3 {0, 0.29f * size - 0.68f, 0};
                dust(center, size, fade, 0.09f * std::sin(shot.flightTime * 16.f));
                return;
            }
            if(FxId(shot.moveId) =="gust" && !shot.consumed)
            {
                // The vortex spins around world Y while its center follows the projectile.
                const float growth = Smooth(shot.flightTime / 0.09f);
                const float fade = Smooth(shot.life / 0.12f);
                const auto foot = pose.position - fra::Vec3 {0, MoveTrajectory::kSpawnHeight - 0.06f, 0};
                for(int i = 0; i < 3; ++i)
                {
                    std::array<fra::StripPoint, 49> spiral {};
                    for(int j = 0; j < 49; ++j)
                    {
                        auto &p = spiral[j];
                        p.u = j / 48.f;
                        const float t = p.u;
                        const float angle = kTwoPi * (1.28f * t + i / 3.f) - shot.flightTime * 17.f;
                        const float radius = shot.radius * (0.3f + 1.48f * t * t) * (0.55f + 0.45f * growth);
                        p.pos = foot + fra::Vec3 {radius * std::cos(angle), t * (0.65f + 0.95f * growth),
                                                 radius * std::sin(angle)};
                        p.width = (i == 1 ? 0.065f : 0.155f) * 4.f * t * (1.f - t);
                        p.color = i == 1 ? fra::Vec4 {1.f, 1.f, 1.f, fade}
                                         : fra::Vec4 {0.56f, 0.91f, 1.f, 0.82f * fade};
                    }
                    bb.Strip(spiral, fra::StripStyle {}, right, up);
                }
                return;
            }
            if(FxId(shot.moveId) =="razor_leaf" && !shot.consumed)
            {
                const fra::Vec3 velocity {shot.velX, shot.velY, shot.velZ};
                const auto heading = shot.flightTime < 0.f ? pose.rotation * fra::Vec3 {0, 0, 1}
                                                           : fra::Normalize(velocity);
                const float x = fra::Dot(heading, right);
                const float y = fra::Dot(heading, up);
                const float angle = x * x + y * y > 1e-6f ? std::atan2(y, x) : 0.f;
                const auto axis = right * std::cos(angle) + up * std::sin(angle);
                const auto normal = up * std::cos(angle) - right * std::sin(angle);
                const float flutter = 1.15f + 0.36f * std::cos(shot.spinAngle);
                FaceCamera(bb, mLeaf, pose.position, axis, normal * flutter, pose.scale.x * 2.65f, 1.f,
                           {0.19f, 0.55f, 0.12f});
                if(shot.flightTime <= 0.f)
                    return;
                fra::StripPoint trail[2] {};
                trail[0].pos = pose.position - velocity * std::min(shot.flightTime, 0.065f);
                trail[0].color = {0.04f, 0.65f, 0.21f, 0.f};
                trail[0].width = 0.003f;
                trail[1].pos = pose.position;
                trail[1].width = 0.085f;
                trail[1].color = {0.18f, 0.68f, 0.09f, 0.58f};
                trail[1].u = 1.f;
                bb.Strip(trail, fra::StripStyle {}, right, up);
                return;
            }
            if(FxId(shot.moveId) =="bubble" && !shot.consumed && shot.life > 0.f)
            {
                const float pulse = std::sin(shot.flightTime * 12.f + shot.wavePhase);
                const float diameter = shot.radius * (2.65f + pulse * 0.22f);
                if(mBubble)
                    FaceCamera(bb, mBubble, pose.position, right, up, diameter, 1.f);
                else
                    DrawRing(bb, pose.position, fra::Cross(right, up), diameter * 0.48f,
                             diameter * 0.09f, {0.35f, 0.9f, 1.f, 1.f},
                             fra::BillboardBlend::Alpha, right, up);
                return;
            }
            if(!shot.grounded && !shot.deflected && !shot.consumed &&
               (FxId(shot.moveId) =="ember" || FxId(shot.moveId) =="leech_seed"))
                DrawProjectileTrail(bb, shot, pose.position, right, up);

            if(shot.grounded && mScorch)
            {
                fra::Billboard mark;
                mark.textureIndex = mScorch;
                mark.worldPos = pose.position;
                mark.align = fra::BillboardAlign::Planar;
                mark.axisUp = shot.groundNormal;
                mark.size = fra::Vec2(shot.radius * 2.13f);
                mark.color.w = Smooth(shot.life / 0.35f) * (0.9f + 0.1f * std::sin(shot.life * 14));
                mark.rotation = shot.wavePhase;
                bb.Quad(mark);
            }
        });

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, PokemonCombatState &state, fg::TransformComponent &) {
            if(state.aimSlot >= 0)
            {
                mRegistry->TryGetComponents<PokemonMoveset>(entity, [&](PokemonMoveset &moves) {
                    const auto *move = FindMove(PokemonCombat::MoveIdAt(moves, state.aimSlot));
                    if(!move)
                        return;
                    const auto pose = fg::TransformUtil::GetWorldPose(*mRegistry, entity);
                    const auto aim = camera == fr::NullEntity ? PokemonCombat::ForwardFlat(pose.rotation)
                        : PokemonCombat::ForwardFlat(fg::TransformUtil::GetWorldPose(*mRegistry, camera).rotation) * -1.f;
                    const auto charged = MoveCharge::Apply(*move, state.aimCharge);
                    const auto tint = fra::Mix(fra::Vec4 {0.2f, 0.95f, 1.f, 1.f},
                                               fra::Vec4 {0.45f, 1.f, 0.25f, 1.f}, state.aimCharge);
                    if(charged.chargeSpeed > 0.f)
                    {
                        DrawDash(bb, *mRegistry, mPhysics, entity, pose.position, aim,
                                 PokemonCombat::PresenceRadius(*mRegistry, entity),
                                 charged.lungeDistance, tint, right, up);
                    }
                    else
                    {
                        DrawAim(bb, *mRegistry, mPhysics, entity, charged, pose.position, tint, aim, right, up);
                    }
                });
            }
            if(state.phase != PokemonCombat::kPhaseLunging || FxId(state.activeMove) != "headbutt")
                return;
            const auto center = fg::TransformUtil::GetWorldPose(*mRegistry, entity).position +
                                fra::Vec3 {0, 0.45f, 0};
            const fra::Vec3 forward {state.forwardX, 0, state.forwardZ};
            const float reach = std::min(1.6f, state.motionT * 4.0f);
            DrawStream(bb, mSpeed, center - forward * reach, center + forward * 0.18f,
                       0.88f, 0.92f, right, up);
        });

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, MoveFxInstance &inst, fg::TransformComponent &) {
            const float life  = inst.duration > 0.0f ? inst.age / inst.duration : 1.0f;
            const float alpha = 1.0f - Clamp01(life);
            // Contact events use the target center. Bring the ink onto the visible surface.
            const auto contact = inst.origin + fra::Cross(right, up) * 0.36f;
            switch(inst.kind)
            {
            case MoveFxKind::MoveArt:
                painter().Impact(inst, contact, Clamp01(life));
                break;
            case MoveFxKind::SandBurst: {
                const float scale = inst.hit ? 1.f : 0.38f;
                for(int i = -1; i <= 1; ++i)
                {
                    const float t = Clamp01((life - 0.055f * (i + 1)) / 0.89f);
                    const float bloom = Smooth(t / (inst.hit ? 0.32f : 0.65f));
                    const float fade = 1.f - Smooth((t - 0.34f) / 0.66f);
                    const auto center = inst.origin + right * (i * scale * (0.36f * bloom + 0.34f * t))
                                      + fra::Vec3 {0, scale * (0.28f * t - 0.12f * std::abs(i)), 0};
                    const float size = (i == 0 ? 1.85f : 1.18f) * scale * (0.75f * bloom + 0.25f * t);
                    dust(center, size, fade, i * 0.26f * t);
                }
                break;
            }
            case MoveFxKind::WindRing:
                DrawRing(bb, inst.origin, inst.normal, 0.12f + (inst.hit ? 0.85f : 0.45f) * Smooth(life),
                         0.09f * alpha, {0.65f, 0.95f, 1.f, alpha}, fra::BillboardBlend::Additive, right, up);
                break;
            case MoveFxKind::BeakJab:
            case MoveFxKind::WingSweep: {
                const bool jab = inst.kind == MoveFxKind::BeakJab;
                const auto side = Side(inst.dir);
                fra::StripPoint blade[15] {};
                for(int i = 0; i < 15; ++i)
                {
                    auto &p = blade[i];
                    p.u = i / 14.f;
                    const float angle = 2.8f * Smooth(life) - 0.6f - 1.6f * p.u;
                    p.pos = inst.origin + (jab ? inst.dir * (0.3f + 0.65f * p.u)
                        : (inst.dir * std::cos(angle) + side * std::sin(angle)) * 0.95f
                          + fra::Vec3 {0, 0.32f * p.u - 0.16f, 0});
                    p.width = 0.18f * (jab ? 1.f - p.u : 4.f * p.u * (1.f - p.u));
                    p.color = jab ? fra::Vec4 {1.f, 0.81f, 0.38f, alpha}
                                  : fra::Vec4 {0.68f, 0.94f, 1.f, alpha};
                }
                bb.Strip(blade, fra::StripStyle {}, right, up);
                break;
            }
            case MoveFxKind::LeafBurst: {
                // Sweep two curved blades across the contact, then let their tails catch up.
                for(int i = 0; i < 2; ++i)
                {
                    const float t = (inst.age - i * 0.055f) / 0.24f;
                    if(t < 0.f || t >= 1.f)
                        continue;
                    const float sign = i ? -1.f : 1.f;
                    const auto along = right * (0.8f * sign) + up * 0.6f;
                    const auto across = up * 0.8f - right * (0.6f * sign);
                    const float start = Smooth((t - 0.32f) / 0.68f);
                    const float end = 0.24f + 0.76f * Smooth(t / 0.34f);
                    std::array<fra::StripPoint, 13> blade {};
                    for(int j = 0; j <= 12; ++j)
                    {
                        auto &p = blade[j];
                        p.u = j / 12.f;
                        const float x = 2.f * (start + (end - start) * p.u) - 1.f;
                        p.pos = contact + along * (0.88f * x) + across * (0.19f * x * x);
                        p.width = 0.14f * (1.f - t) * 4.f * p.u * (1.f - p.u);
                        p.color = {0.08f, 0.96f, 0.24f, 1.f - t};
                    }
                    bb.Strip(blade, fra::StripStyle {}, right, up);
                    for(auto &p : blade)
                    {
                        p.width *= 0.34f;
                        p.color = {0.78f, 1.f, 0.51f, 1.f - t};
                    }
                    bb.Strip(blade, fra::StripStyle {}, right, up);
                }
                break;
            }
            case MoveFxKind::ScratchSlash:
            case MoveFxKind::ScratchMiss: {
                const bool hit = inst.kind == MoveFxKind::ScratchSlash;
                const auto center = contact + fra::Cross(right, up) * 0.24f;
                for(int i = 0; i < 3; ++i)
                {
                    const float t = (inst.age - 0.025f * i) / (inst.duration - 0.05f);
                    if(t <= 0.f || t >= 1.f)
                        continue;
                    const float sweep = Smooth(t / 0.38f);
                    const auto pos = center + (right - up) * (0.13f * (i - 1))
                                     + (right + up) * (0.16f - 0.24f * sweep);
                    const float size = (i == 1 ? 1.28f : 1.05f) * (hit ? 1.f : 0.7f);
                    const float opacity = (hit ? 1.f : 0.65f) * (1.f - Smooth((t - 0.45f) / 0.55f));
                    FaceCamera(bb, mClaw, pos, right, up, size * (0.35f + 0.65f * sweep), opacity);
                }
                break;
            }
            case MoveFxKind::DamageNumber: {
                if(!inst.hit || inst.age >= 0.18f)
                    break;
                const float t = inst.age / 0.18f;
                mRegistry->TryGetComponents<fg::BillboardTextComponent>(entity, [&](auto &label) {
                    // Tapered rays open outward from the actual hit, independent of the rising text.
                    for(int i = 0; i < 8; ++i)
                    {
                        const float angle = kTwoPi * i / 8.f + 0.32f;
                        const auto ray = right * std::cos(angle) + up * std::sin(angle);
                        const float reach = (i % 2 ? 0.45f : 0.68f) * (0.55f + 0.45f * t);
                        fra::StripPoint points[2] {};
                        points[0].pos = contact + ray * (reach * t);
                        points[0].width = 0.105f * (1.f - t);
                        points[0].color = {1.f, 1.f, 1.f, 1.f - t};
                        points[1].pos = contact + ray * reach;
                        points[1].width = 0.008f;
                        points[1].color = WithAlpha(label.color, 1.f - t);
                        points[1].u = 1.f;
                        bb.Strip(points, fra::StripStyle {}, right, up);
                    }
                });
                break;
            }
            case MoveFxKind::HeadbuttRing: {
                Sprite(bb, mHeadbutt, contact, 0.8f + 0.86f * Smooth(life * 2.6f),
                       Smooth(alpha * 1.6f), -life * 0.28f);
                const float r = 0.1f + 0.4f * Clamp01(inst.age / 0.25f);
                DrawRing(bb, inst.origin, inst.normal, r, 0.05f,
                         WithAlpha({1.0f, 1.0f, 0.9f, 1.0f}, alpha), fra::BillboardBlend::Additive,
                         right, up);
                break;
            }
            case MoveFxKind::BubblePop: {
                // The bubble's edge widens for 80 ms, then dissolves.
                const float r = 0.1f + 0.2f * Clamp01(inst.age / 0.08f);
                const float fade = inst.age <= 0.08f ? 1.0f
                                   : 1.0f - Clamp01((inst.age - 0.08f) / (inst.duration - 0.08f));
                DrawRing(bb, contact, fra::Cross(right, up), r, 0.045f,
                         WithAlpha({0.7f, 0.9f, 1.0f, 1.0f}, fade), fra::BillboardBlend::Alpha,
                         right, up);
                break;
            }
            case MoveFxKind::BubbleFade: {
                const float r = 0.2f - 0.18f * Clamp01(life);
                DrawRing(bb, inst.origin, inst.normal, r, 0.03f,
                         WithAlpha({0.7f, 0.9f, 1.0f, 1.0f}, alpha), fra::BillboardBlend::Alpha,
                         right, up);
                break;
            }
            case MoveFxKind::LeechPulse: {
                const float r = 0.1f + 0.3f * Clamp01(inst.age / 0.25f);
                DrawRing(bb, inst.origin, {0.0f, 1.0f, 0.0f}, r, 0.04f,
                         WithAlpha({0.4f, 1.0f, 0.35f, 1.0f}, alpha), fra::BillboardBlend::Additive,
                         right, up);
                break;
            }
            case MoveFxKind::WaterBeam:
                if(mJet)
                {
                    const auto tip = inst.origin + inst.dir * (inst.length * Smooth(inst.age / 0.05f));
                    DrawWaterJet(bb, inst, mJet, fra::Cross(right, up));
                    if(inst.hit && inst.age >= 0.05f)
                        Sprite(bb, mSplash, tip, inst.beamWidth * (1.f + life * 0.6f),
                               Smooth(alpha * 2), life);
                    break;
                }
                DrawBeam(bb, inst.origin, inst.dir, inst.length, inst.hit, inst.age,
                         inst.duration, {0.85f, 0.97f, 1.0f, 1.0f}, {0.2f, 0.55f, 1.0f, 1.0f},
                         right, up, inst.beamWidth / 0.22f);
                break;
            case MoveFxKind::FlameBeam:
                if(mFirePass && mFirePass->params.count < mFirePass->params.jets.size())
                {
                    const float grow = Smooth(inst.age / 0.075f);
                    const float sustain = Smooth((inst.duration - inst.age) / 0.12f);
                    const float reach = inst.length * grow;
                    if(reach < 0.01f || sustain <= 0.f || fra::Dot(inst.dir, inst.dir) < 1e-6f)
                        break;
                    const float spread = std::clamp(inst.length * 0.25f, 0.425f, 1.45f);
                    const float radius = std::min(reach * 0.55f, spread * std::sqrt(grow * sustain));
                    auto &params = mFirePass->params;
                    params.jets[params.count++] = {
                        fra::Vec4(inst.origin, inst.age),
                        fra::Vec4(fra::Normalize(inst.dir), reach),
                        {radius, sustain, inst.hit ? Smooth((grow - 0.85f) / 0.15f) : 0.f, 0.f}
                    };
                    break;
                }
                // Missing pass or more simultaneous jets than the shader can hold.
                DrawBeam(bb, inst.origin, inst.dir, inst.length, inst.hit, inst.age,
                         inst.duration, {1.0f, 0.95f, 0.6f, 1.0f}, {1.0f, 0.4f, 0.1f, 1.0f},
                         right, up);
                break;
            case MoveFxKind::SolarBeam:
                DrawBeam(bb, inst.origin, inst.dir, inst.length, inst.hit, inst.age,
                         inst.duration, {0.95f, 1.0f, 0.8f, 1.0f}, {0.3f, 0.85f, 0.3f, 1.0f},
                         right, up);
                break;
            case MoveFxKind::VineWhip:
                DrawVineWhip(bb, inst, right, up);
                break;
            default:
                // Particle-only kinds (bursts, pulses, charge, impact) draw through their emitter.
                break;
            }
        });

    if(mFirePass)
        mFirePass->SetEnabled(mFirePass->params.count != 0 || mFirePass->params.emberCount != 0);

    // Stun stars: three stars orbit the head for as long as the stun lasts.
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity, StatusFxInstance &fx, fg::TransformComponent &transform) {
            if(fx.kind != StatusEffectKind::Stun || fx.leaveAge >= 0.0f)
            {
                return;
            }
            const float scale = 0.12f * Smooth(fx.age / 0.1f);
            for(int i = 0; i < 3; ++i)
            {
                const float angle = fx.age * 4.0f + static_cast<float>(i) * kTwoPi / 3.0f;
                fra::Billboard star;
                star.worldPos = transform.position + fra::Vec3 {std::cos(angle) * 0.28f, 0.0f,
                                                                std::sin(angle) * 0.28f};
                star.size     = {scale, scale};
                star.color    = {1.0f, 0.85f, 0.2f, 1.0f};
                star.align    = fra::BillboardAlign::Spherical;
                star.blend    = fra::BillboardBlend::Alpha;
                bb.Quad(star);
            }
        });
}
