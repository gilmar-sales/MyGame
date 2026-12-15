#include "systems/MoveFxRenderSystem.hpp"

#include "components/MoveFxComponents.hpp"

#include <Frigga/ECS/Components/CameraComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/Components/WorldTransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <Freya/Core/BillboardDraw.hpp>
#include <Freya/Core/SplineRope.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace
{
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

    glm::vec4 WithAlpha(glm::vec4 color, float alpha)
    {
        color.a *= Clamp01(alpha);
        return color;
    }

    /// Horizontal vector perpendicular to @p n (falls back to world X for vertical input).
    glm::vec3 Side(const glm::vec3 &n)
    {
        glm::vec3 side = glm::cross(glm::vec3 {0.0f, 1.0f, 0.0f}, n);
        if(glm::dot(side, side) < 1e-6f)
        {
            return {1.0f, 0.0f, 0.0f};
        }
        return glm::normalize(side);
    }

    /// Camera-facing ring around @p center, lying in the plane whose normal is @p n.
    void DrawRing(fra::BillboardDraw &bb, const glm::vec3 &center, const glm::vec3 &n,
                  float radius, float width, const glm::vec4 &color, fra::BillboardBlend blend,
                  const glm::vec3 &right, const glm::vec3 &up)
    {
        const glm::vec3 u = Side(n);
        const glm::vec3 v = glm::normalize(glm::cross(n, u));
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

    void DrawScratchSlash(fra::BillboardDraw &bb, const glm::vec3 &origin,
                          const glm::vec3 &normal, float age, const glm::vec3 &right,
                          const glm::vec3 &up)
    {
        // Three diagonal cuts, 20 ms apart, each gone 140 ms after it appears.
        constexpr float kFade = 0.14f;
        const glm::vec3 side  = Side(normal);
        constexpr float kA[3] = {0.6f, 0.0f, -0.6f};
        constexpr float kB[3] = {0.8f, 1.0f, 0.8f};
        for(int i = 0; i < 3; ++i)
        {
            const float local = age - static_cast<float>(i) * 0.02f;
            if(local < 0.0f || local > kFade)
            {
                continue;
            }
            const float    alpha  = 1.0f - local / kFade;
            const glm::vec3 d     = glm::normalize(side * kA[i] + glm::vec3 {0.0f, kB[i], 0.0f});
            const glm::vec3 c     = origin + normal * 0.05f + side * (static_cast<float>(i) - 1.0f) * 0.08f;
            const glm::vec4 color = WithAlpha({0.92f, 0.97f, 1.0f, 1.0f}, alpha);

            fra::StripPoint a;
            a.pos   = c - d * 0.28f;
            a.width = 0.01f;
            a.color = color;
            a.u     = 0.0f;
            fra::StripPoint m;
            m.pos   = c;
            m.width = 0.08f;
            m.color = color;
            m.u     = 0.5f;
            fra::StripPoint b;
            b.pos   = c + d * 0.28f;
            b.width = 0.01f;
            b.color = color;
            b.u     = 1.0f;
            fra::StripStyle style;
            style.blend = fra::BillboardBlend::Alpha;
            bb.Strip(std::vector<fra::StripPoint> {a, m, b}, style, right, up);
        }
    }

    void DrawScratchMiss(fra::BillboardDraw &bb, const glm::vec3 &origin, const glm::vec3 &dir,
                         float age, const glm::vec3 &right, const glm::vec3 &up)
    {
        constexpr float kFade = 0.14f;
        const float     alpha = 1.0f - Clamp01(age / kFade);
        if(alpha <= 0.0f)
        {
            return;
        }
        const glm::vec3 side = Side(dir);
        std::vector<fra::StripPoint> points;
        for(int k = 0; k < 5; ++k)
        {
            const float a = glm::radians(-40.0f + 20.0f * static_cast<float>(k));
            fra::StripPoint p;
            p.pos   = origin + (std::cos(a) * dir + std::sin(a) * side) * 0.5f;
            p.width = 0.05f;
            p.color = WithAlpha({0.92f, 0.97f, 1.0f, 1.0f}, alpha);
            p.u     = static_cast<float>(k) / 4.0f;
            points.push_back(p);
        }
        fra::StripStyle style;
        style.blend = fra::BillboardBlend::Alpha;
        bb.Strip(points, style, right, up);
    }

    void DrawBeam(fra::BillboardDraw &bb, const glm::vec3 &origin,
                  const glm::vec3 &dir, float length, bool hit, float age, float duration,
                  const glm::vec4 &core, const glm::vec4 &outer, const glm::vec3 &right,
                  const glm::vec3 &up)
    {
        const float alpha = 1.0f - Clamp01(age / duration);
        if(alpha <= 0.0f || length <= 0.0f)
        {
            return;
        }
        // The jet grows out of the muzzle over the first 50 ms, then holds its line.
        const float     grow = Smooth(age / 0.05f);
        const float     reach = length * grow;
        const glm::vec3 side = Side(dir);
        constexpr int   kSamples = 8;

        auto sample = [&](int k, float lateral, float width, const glm::vec4 &color) {
            const float s = static_cast<float>(k) / static_cast<float>(kSamples);
            fra::StripPoint p;
            p.pos = origin + dir * (reach * s) + side * lateral;
            // Taper the tip when the beam met nothing, so it fades out instead of ending square.
            const bool tip = k == kSamples && !hit;
            p.width = tip ? width * 0.2f : width;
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

    void DrawFlameJet(fra::BillboardDraw &bb, const MoveFxInstance &fx, std::uint32_t texture,
                      const glm::vec3 &right, const glm::vec3 &up)
    {
        const float grow = Smooth(fx.age / 0.075f);
        const float sustain = Smooth((fx.duration - fx.age) / 0.12f);
        const float reach = fx.length * grow;
        if(reach < 0.01f || sustain <= 0.0f)
        {
            return;
        }

        // The texture already flares from a point. Keep its root fixed while the
        // flame fronts travel down the strip and swell toward the far end.
        const float width = std::clamp(fx.length * 0.49f, 0.85f, 2.9f)
                            * std::sqrt(grow * sustain);
        constexpr int steps = 24;
        std::array<fra::StripPoint, steps + 1> points;
        for(int k = 0; k <= steps; ++k)
        {
            const float t = static_cast<float>(k) / steps;
            const float wave = t * 12.0f - fx.age * 32.0f;
            const float ripple = std::sin(wave) + 0.42f * std::sin(1.8f * wave + t);
            auto &p = points[k];
            p.pos = fx.origin + fx.dir * (reach * t);
            p.pos.y += std::min(width, reach) * t * (0.12f * t + 0.044f * ripple);
            p.width = width * (1.0f + 0.12f * ripple);
            p.color = glm::vec4(1.0f, 1.0f, 1.0f, sustain);
            p.u = t + 0.15f * t * (1.0f - t) * std::cos(wave);
        }
        fra::StripStyle style;
        style.textureIndex = texture;
        style.blend = fra::BillboardBlend::Alpha;
        bb.Strip(points, style, right, up);
    }

    void DrawVineWhip(fra::BillboardDraw &bb, const MoveFxInstance &fx,
                      const glm::vec3 &right, const glm::vec3 &up)
    {
        const glm::vec3 flat {fx.dir.x, 0.0f, fx.dir.z};
        const glm::vec3 dir = glm::dot(flat, flat) > 1e-6f ? glm::normalize(flat)
                                                           : glm::vec3 {0.0f, 0.0f, 1.0f};
        const bool released = fx.releaseAge >= 0.0f;
        const float elapsed = fx.age - fx.releaseAge;
        const float charge = Smooth((released ? fx.releaseAge : fx.age) / 0.2f);
        const float strike = released ? Smooth(elapsed / 0.04f) : 0.0f;
        const float retract = released ? Smooth((elapsed - 0.04f) / 0.16f) : 0.0f;
        const glm::vec3 reach = glm::mix(dir * (1.1f * charge), fx.end - fx.origin, strike)
                                * (1.0f - retract);
        const float length = glm::length(reach);
        if(length < 0.05f)
        {
            return;
        }

        const glm::vec3 side = Side(reach / length);
        constexpr glm::vec3 vertical {0.0f, 1.0f, 0.0f};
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
} // namespace

MoveFxRenderSystem::MoveFxRenderSystem(const skr::Arc<fr::Registry> &registry,
                                       const skr::Arc<fg::Scene> &scene,
                                       const skr::Arc<fra::TexturePool> &textures,
                                       const skr::Arc<fg::AssetRegistry> &assets)
    : fr::System(registry), mScene(scene)
{
    if(textures && assets)
    {
        const auto path = assets->ResourcesRoot() / "Textures/VFX/flamethrower.png";
        if(const auto handle = textures->CreateTextureFromFile(path.string()))
        {
            mFlameTexture = fra::TexturePool::BindlessIndex(*handle);
        }
    }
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
    glm::vec3 right {1.0f, 0.0f, 0.0f};
    glm::vec3 up {0.0f, 1.0f, 0.0f};
    fr::Entity camera = fr::NullEntity;
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, fg::WorldTransformComponent &, fg::CameraComponent &component) {
            if(camera == fr::NullEntity && component.primary)
            {
                camera = entity;
            }
        });
    if(camera != fr::NullEntity)
    {
        const glm::quat rot = fg::TransformUtil::GetWorldPose(*mRegistry, camera).rotation;
        right               = glm::normalize(rot * glm::vec3 {1.0f, 0.0f, 0.0f});
        up                  = glm::normalize(rot * glm::vec3 {0.0f, 1.0f, 0.0f});
    }

    auto &bb = renderer->GetBillboardDraw();

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity, MoveFxInstance &inst, fg::TransformComponent &) {
            const float life  = inst.duration > 0.0f ? inst.age / inst.duration : 1.0f;
            const float alpha = 1.0f - Clamp01(life);
            switch(inst.kind)
            {
            case MoveFxKind::ScratchSlash:
                DrawScratchSlash(bb, inst.origin, inst.normal, inst.age, right, up);
                break;
            case MoveFxKind::ScratchMiss:
                DrawScratchMiss(bb, inst.origin, inst.normal, inst.age, right, up);
                break;
            case MoveFxKind::TackleStar: {
                fra::Billboard star;
                star.worldPos   = inst.origin;
                star.size       = {0.35f, 0.35f};
                star.color      = WithAlpha({1.0f, 0.85f, 0.3f, 1.0f}, alpha);
                star.align      = fra::BillboardAlign::Planar;
                star.axisUp     = inst.normal;
                star.rotation   = inst.age * 12.0f;
                star.blend      = fra::BillboardBlend::Additive;
                bb.Quad(star);
                break;
            }
            case MoveFxKind::HeadbuttRing: {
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
                DrawRing(bb, inst.origin, inst.normal, r, 0.03f,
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
                DrawBeam(bb, inst.origin, inst.dir, inst.length, inst.hit, inst.age,
                         inst.duration, {0.85f, 0.97f, 1.0f, 1.0f}, {0.2f, 0.55f, 1.0f, 1.0f},
                         right, up);
                break;
            case MoveFxKind::FlameBeam:
                if(mFlameTexture != 0)
                {
                    DrawFlameJet(bb, inst, mFlameTexture, right, up);
                    break;
                }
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
                star.worldPos = transform.position + glm::vec3 {std::cos(angle) * 0.28f, 0.0f,
                                                                std::sin(angle) * 0.28f};
                star.size     = {scale, scale};
                star.color    = {1.0f, 0.85f, 0.2f, 1.0f};
                star.align    = fra::BillboardAlign::Spherical;
                star.blend    = fra::BillboardBlend::Alpha;
                bb.Quad(star);
            }
        });
}
