#include "systems/MoveFxRenderSystem.hpp"

#include "components/MoveFxComponents.hpp"
#include "systems/MoveTrajectory.hpp"
#include "systems/PokemonCombatUtil.hpp"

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

    // Headbutt moves the caster itself. Sweep its body from the feet position,
    // then mark the corridor and the predicted center at the end of the dash.
    void DrawDash(fra::BillboardDraw &bb, const skr::Arc<fg::Physics> &physics,
                  fr::Entity owner, const glm::vec3 &origin, const glm::vec3 &forward,
                  float radius, float distance, const glm::vec4 &color,
                  const glm::vec3 &right, const glm::vec3 &up)
    {
        constexpr glm::vec3 vertical {0, 1, 0};
        const auto side = Side(forward);
        const auto start = origin + vertical * 0.06f;
        bool blocked = false;
        if(physics)
        {
            fg::QueryFilter filter {};
            filter.ignoreEntity = static_cast<std::uint64_t>(owner);
            const auto hit = physics->SphereCast(start + vertical * radius, forward,
                                                 radius, distance, filter);
            if(hit.hit)
            {
                distance = std::clamp(hit.distance, 0.f, distance);
                blocked = true;
            }
        }

        const auto end = start + forward * distance;
        const auto tip = blocked ? glm::vec4 {1.f, 0.55f, 0.15f, 1.f} : color;
        fra::StripStyle style;
        style.blend = fra::BillboardBlend::Alpha;
        auto line = [&](glm::vec3 a, glm::vec3 b, float width, glm::vec4 tint) {
            if(glm::distance(a, b) < 0.001f)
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
        line(start, end, 0.07f, color);
        const float arrow = std::min(0.42f, distance * 0.4f);
        for(float sign : {-1.f, 1.f})
        {
            const auto offset = side * sign * radius;
            line(start + offset, end + offset, 0.05f, WithAlpha(color, 0.75f));
            line(end, end - forward * arrow + side * sign * arrow, 0.09f, tip);
        }
        DrawRing(bb, end, vertical, radius, 0.055f, tip, style.blend, right, up);
    }

    void DrawAim(fra::BillboardDraw &bb, const skr::Arc<fg::Physics> &physics,
                 fr::Entity owner, const MoveDef &move, const glm::vec3 &origin,
                 const glm::vec4 &tintColor, const glm::vec3 &forward, const glm::vec3 &right, const glm::vec3 &up)
    {
        const bool shot = move.projectileCount > 0;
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
        const int steps = shot && MoveTrajectory::IsBallistic(move.projectileStyle) ? 32 : 1;
        path.reserve(steps + 1);
        for(int i = 0; i < lanes; ++i)
        {
            const float lane = lanes == 1 ? 0.f : 2.f * i / (lanes - 1) - 1.f;
            const auto dir = MoveTrajectory::LaneDirection(move, forward, lane);
            glm::vec3 start = shot ? MoveTrajectory::Spawn(origin, forward)
                : origin + glm::vec3 {0, 0.6f, 0} + forward * (move.lungeDistance > 0 ? 0.35f : 0.4f);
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
                                          : dir * (reach * point.u));
                if(physics && j > 0)
                {
                    const auto from = path.back().pos;
                    const auto delta = point.pos - from;
                    const float distance = glm::length(delta);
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
            if(glm::distance(start, path.back().pos) > 0.001f)
            {
                bb.Strip(path, style, right, up);
                if(move.id == "water_gun")
                {
                    for(auto &point : path)
                    {
                        point.width = 2.f * radius;
                        point.color.a = 0.18f;
                    }
                    bb.Strip(path, style, right, up);
                }
            }
            if(central || ember || bubble)
            {
                const auto tint = contact ? glm::vec4 {1.f, 0.75f, 0.2f, color.a} : color;
                DrawRing(bb, path.back().pos, {0, 1, 0}, ember ? MoveTrajectory::kScorchRadius : radius,
                         0.045f, tint, style.blend, right, up);
            }
        }
    }

    void Sprite(fra::BillboardDraw &bb, std::uint32_t texture, glm::vec3 pos,
                float size, float opacity, float angle = 0.0f)
    {
        if(!texture || opacity <= 0 || size <= 0)
            return;
        fra::Billboard sprite;
        sprite.textureIndex = texture;
        sprite.worldPos = pos;
        sprite.size = glm::vec2(size);
        sprite.color.a = Clamp01(opacity);
        sprite.rotation = angle;
        bb.Quad(sprite);
    }

    void DrawStream(fra::BillboardDraw &bb, std::uint32_t texture, glm::vec3 start,
                    glm::vec3 end, float width, float opacity, const glm::vec3 &right,
                    const glm::vec3 &up)
    {
        if(!texture || glm::distance(start, end) < 0.001f)
            return;
        std::array<fra::StripPoint, 2> points {};
        for(int i = 0; i < 2; ++i)
        {
            points[i].pos = i ? end : start;
            points[i].width = width;
            points[i].color = glm::vec4(1, 1, 1, opacity);
            points[i].u = static_cast<float>(i);
        }
        fra::StripStyle style;
        style.blend = fra::BillboardBlend::Alpha;
        style.textureIndex = texture;
        bb.Strip(points, style, right, up);
    }

    void DrawProjectileTrail(fra::BillboardDraw &bb, const PokemonProjectile &shot,
                             const glm::vec3 &head, const glm::vec3 &right, const glm::vec3 &up)
    {
        const glm::vec3 velocity {shot.velX, shot.velY, shot.velZ};
        const float duration = MoveTrajectory::TrailDuration(velocity, shot.flightTime);
        if(duration <= 0.f)
            return;

        const bool fire = shot.moveId == "ember";
        const glm::vec4 tail = fire ? glm::vec4 {1.f, 0.12f, 0.01f, 0.f}
                                    : glm::vec4 {1.f, 1.f, 1.f, 0.f};
        const glm::vec4 front = fire ? glm::vec4 {1.f, 0.78f, 0.18f, 0.9f}
                                     : glm::vec4 {1.f, 1.f, 1.f, 0.85f};
        std::array<fra::StripPoint, 11> points {};
        for(std::size_t i = 0; i < points.size(); ++i)
        {
            const float u = static_cast<float>(i) / (points.size() - 1);
            auto &point = points[i];
            point.u = u;
            point.pos = head + MoveTrajectory::TrailOffset(velocity, duration * (1.f - u));
            point.width = (fire ? 0.19f : 0.22f) * (0.05f + 0.95f * u);
            point.color = glm::mix(tail, front, Smooth(u));
        }
        fra::StripStyle style;
        style.blend = fra::BillboardBlend::Alpha;
        bb.Strip(points, style, right, up);
    }

    void DrawBeam(fra::BillboardDraw &bb, const glm::vec3 &origin,
                  const glm::vec3 &dir, float length, bool hit, float age, float duration,
                  const glm::vec4 &core, const glm::vec4 &outer, const glm::vec3 &right,
                  const glm::vec3 &up, float widthScale = 1.f)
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

    void DrawFlameJet(fra::BillboardDraw &bb, const MoveFxInstance &fx, std::uint32_t texture,
                      const glm::vec3 &towardCamera)
    {
        const float grow = Smooth(fx.age / 0.075f);
        const float sustain = Smooth((fx.duration - fx.age) / 0.12f);
        const float reach = fx.length * grow;
        if(reach < 0.01f || sustain <= 0.0f || glm::dot(fx.dir, fx.dir) < 1e-6f)
        {
            return;
        }

        const auto axis = glm::normalize(fx.dir);
        const auto side = Side(axis);
        const auto vertical = glm::cross(axis, side);
        const float radius = std::min(reach * 0.55f, std::clamp(fx.length * 0.25f, 0.425f, 1.45f)
                                                      * std::sqrt(grow * sustain));
        constexpr int steps = 24;
        constexpr int sides = 10;
        struct Section
        {
            glm::vec3 core[sides];
            glm::vec3 edge[sides];
            glm::vec4 heat;
            float u[sides / 2];
        };
        Section prev {};
        std::vector<fra::ConnectedBillboard> quads;
        quads.reserve(steps * (sides + sides / 2));
        for(int k = 0; k <= steps; ++k)
        {
            const float t = static_cast<float>(k) / steps;
            const float wave = 12.0f * t - 32.0f * fx.age;
            const auto center = fx.origin + axis * (reach * t)
                                + radius * t * (vertical * (0.22f * t + 0.08f * std::sin(wave))
                                                + side * (0.06f * std::cos(1.3f * wave)));
            // Close the hot core at both ends so it also reads along the beam axis.
            const float coreRadius = radius * (0.07f + 0.38f * t) * Smooth(t / 0.08f)
                                     * Smooth((1.0f - t) / 0.23f);
            Section cur {};
            cur.heat = glm::mix(glm::vec4 {1.f, 0.92f, 0.28f, 0.94f},
                                glm::vec4 {1.f, 0.24f, 0.01f, 0.72f}, t * t);
            cur.heat.a *= sustain * (1.f - Smooth((t - 0.55f) / 0.45f));
            for(int j = 0; j < sides; ++j)
            {
                const float phase = kTwoPi * j / sides;
                const float angle = phase + t * (0.7f + 0.26f * std::sin(wave + phase));
                const auto radial = side * std::cos(angle) + vertical * std::sin(angle);
                const float ripple = std::sin(wave + 3.f * phase)
                                     + 0.45f * std::cos(1.7f * wave - 2.f * phase);
                cur.core[j] = center + radial * (coreRadius * (1.f + 0.19f * ripple));
                // The artwork already tapers to a point at u=0.
                cur.edge[j] = center + radial * (radius * (1.f + 0.14f * t * ripple));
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
                }
                // Span opposite edges with twisting sheets of translucent fire.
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

        // Connected alpha quads are submitted in draw order.
        auto depth = [&](const fra::ConnectedBillboard &q) {
            return glm::dot(q.c0 + q.c1 + q.c2 + q.c3, towardCamera);
        };
        std::sort(quads.begin(), quads.end(), [&](const auto &a, const auto &b) {
            return depth(a) < depth(b);
        });
        bb.ConnectedQuads(quads);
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
                                       const skr::Arc<fg::AssetRegistry> &assets,
                                       const skr::Arc<fg::Physics> &physics)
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
        mFlameTexture = load("flamethrower.png");
        mHeadbutt = load("headbutt.png");
        mSpeed = load("speed.png");
        mJet = load("jet.png");
        mSplash = load("splash.png");
        mScorch = load("scorch.png");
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
        [&](fr::Entity, PokemonProjectile &shot, fg::TransformComponent &pose) {
            if(!shot.grounded && !shot.deflected && !shot.consumed &&
               (shot.moveId == "ember" || shot.moveId == "leech_seed"))
                DrawProjectileTrail(bb, shot, pose.position, right, up);

            if(shot.grounded && mScorch)
            {
                fra::Billboard mark;
                mark.textureIndex = mScorch;
                mark.worldPos = pose.position;
                mark.align = fra::BillboardAlign::Planar;
                mark.axisUp = shot.groundNormal;
                mark.size = glm::vec2(shot.radius * 2.13f);
                mark.color.a = Smooth(shot.life / 0.35f) * (0.9f + 0.1f * std::sin(shot.life * 14));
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
                    const auto tint = glm::mix(glm::vec4 {0.2f, 0.95f, 1.f, 1.f},
                                               glm::vec4 {0.45f, 1.f, 0.25f, 1.f}, state.aimCharge);
                    if(charged.chargeSpeed > 0.f)
                    {
                        DrawDash(bb, mPhysics, entity, pose.position, aim,
                                 PokemonCombat::PresenceRadius(*mRegistry, entity),
                                 charged.lungeDistance, tint, right, up);
                    }
                    else
                    {
                        DrawAim(bb, mPhysics, entity, charged, pose.position, tint, aim, right, up);
                    }
                });
            }
            if(state.phase != PokemonCombat::kPhaseLunging || state.activeMove != "headbutt")
                return;
            const auto center = fg::TransformUtil::GetWorldPose(*mRegistry, entity).position +
                                glm::vec3 {0, 0.45f, 0};
            const glm::vec3 forward {state.forwardX, 0, state.forwardZ};
            const float reach = std::min(1.6f, state.motionT * 4.0f);
            DrawStream(bb, mSpeed, center - forward * reach, center + forward * 0.18f,
                       0.88f, 0.92f, right, up);
        });

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity, MoveFxInstance &inst, fg::TransformComponent &) {
            const float life  = inst.duration > 0.0f ? inst.age / inst.duration : 1.0f;
            const float alpha = 1.0f - Clamp01(life);
            // Contact events use the target center. Bring the ink onto the visible surface.
            const auto contact = inst.origin + glm::cross(right, up) * 0.36f;
            switch(inst.kind)
            {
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
                DrawRing(bb, contact, glm::cross(right, up), r, 0.045f,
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
                    DrawStream(bb, mJet, inst.origin, tip, inst.beamWidth * (1.f + 0.06f * std::sin(life * 26)),
                               Smooth(alpha * 2), right, up);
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
                if(mFlameTexture != 0)
                {
                    DrawFlameJet(bb, inst, mFlameTexture, glm::cross(right, up));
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
