#pragma once

#include "components/PokemonComponents.hpp"
#include "systems/MoveTrajectory.hpp"
#include "data/ElementType.hpp"
#include "data/PokemonCatalog.hpp"
#include "systems/PokemonCombatUtil.hpp"

#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/Asset/FreyaHandles.hpp>
#include <Frigga/Asset/PrimitiveMeshFactory.hpp>
#include <Frigga/ECS/Components/MaterialComponent.hpp>
#include <Frigga/ECS/Components/MeshComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/LightComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>
#include <Frigga/Scene/Prefab.hpp>

#include <Frigga/ECS/Components/ParticleEmitterComponent.hpp>

#include <Freya/Asset/Material.hpp>
#include <Freya/Core/ParticleEmitter.hpp>

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>
#include <string>

namespace PokemonProjectileUtil
{
    [[nodiscard]] inline std::uint32_t SeedMaterial(fg::PrimitiveMeshFactory &primitives)
    {
        static std::uint32_t id = 0;
        if(id == 0)
        {
            fg::MaterialCreateInfo info {};
            info.albedoFactor     = {0.55f, 0.82f, 0.18f, 1.0f};
            info.emissiveFactor   = {0.2f, 0.35f, 0.05f};
            info.roughnessFactor  = 0.7f;
            info.metalnessFactor  = 0.0f;
            fra::SetFlag(info.flags, fra::MaterialFlags::Unlit, true);
            fra::SetFlag(info.flags, fra::MaterialFlags::ReceiveShadow, false);
            id                    = primitives.CreateMaterial(info);
        }
        return id;
    }

    [[nodiscard]] inline fra::Vec3 SpreadDir(const fra::Vec3 &forward, float spreadRad)
    {
        thread_local std::mt19937 rng {std::random_device {}()};
        if(spreadRad <= 1e-4f)
        {
            return forward;
        }

        fra::Vec3 up {0.0f, 1.0f, 0.0f};
        fra::Vec3 right = fra::Cross(forward, up);
        if(fra::Dot(right, right) < 1e-6f)
        {
            right = fra::Cross(forward, fra::Vec3 {1.0f, 0.0f, 0.0f});
        }
        right           = fra::Normalize(right);
        const fra::Vec3 bilat = fra::Normalize(fra::Cross(right, forward));

        std::uniform_real_distribution<float> dist(-spreadRad, spreadRad);
        return fra::Normalize(forward + right * dist(rng) + bilat * dist(rng));
    }

    // Use the authored mesh, material and scale in flight and on the victim.
    inline fr::Entity SpawnSeedVisual(fr::Registry &registry, fg::PrimitiveMeshFactory &primitives,
                                      fg::AssetRegistry *assets, fg::Scene *scene)
    {
        fr::Entity seed = fr::NullEntity;
        if(assets && scene && fg::Prefab::Load(*assets, *scene, "Prefabs/Moves/LeechSeed.prefab",
                                               fr::NullEntity, seed) && seed != fr::NullEntity)
            return seed;

        return registry.CreateEntity(
            fg::NameComponent {.name = "LeechSeed"},
            fg::TransformComponent {.scale = fra::Vec3 {0.22f}},
            fg::MeshComponent {.meshId = primitives.GetMesh(fg::PrimitiveType::Sphere)},
            fg::MaterialComponent {.materialId = SeedMaterial(primitives)});
    }

    inline std::uint32_t CoalMaterial(fg::PrimitiveMeshFactory &primitives, fg::AssetRegistry *assets)
    {
        static std::uint32_t id = 0;
        if(!id)
        {
            fg::MaterialCreateInfo info {};
            info.metalnessFactor = 0.0f;
            info.emissiveFactor = {0.16f, 0.025f, 0.0f};
            info.albedoFactor = {0.35f, 0.08f, 0.04f, 1.0f};
            if(assets)
            {
                if(auto texture = assets->LoadTexture("Textures/VFX/coal.png"))
                {
                    info.albedo = fg::AsTextureHandle(texture->textureId);
                    info.albedoFactor = fra::Vec4(1.0f);
                    info.emissive = info.albedo;
                    info.emissiveFactor = {0.75f, 0.55f, 0.25f};
                }
            }
            id = primitives.CreateMaterial(info);
        }
        return id;
    }

    [[nodiscard]] inline fg::ParticleEmitterComponent MakeEmberTrail(const fra::Vec3 &dir)
    {
        fg::ParticleEmitterComponent component {};
        fra::ParticleEmitter emitter {};
        emitter.velocity       = -dir * 0.6f;
        emitter.velocityJitter = fra::Vec3 {0.12f};
        emitter.blend          = fra::BillboardBlend::Additive;
        emitter.maxParticles   = 32;
        emitter.spawnRate = 50.0f;
        emitter.lifetime  = 0.055f; // Keep sparks close to the head of the ribbon.
        emitter.size0     = 0.1f;
        emitter.size1     = 0.02f;
        emitter.color0    = {1.0f, 0.9f, 0.3f, 1.0f};
        emitter.color1    = {1.0f, 0.35f, 0.05f, 0.0f};
        emitter.gravity   = {0.0f, 0.6f, 0.0f};
        component.playing = true;
        component.runtime = emitter;
        return component;
    }

    inline void SpawnForMove(fr::Registry &registry, fg::PrimitiveMeshFactory &primitives,
                             fg::AssetRegistry *assets, fr::Entity owner, const MoveDef &base,
                             const fra::Vec3 &origin, const fra::Vec3 &forwardFlat, float charge = 0.f,
                             fg::Scene *scene = nullptr, float lift = 0.f)
    {
        const MoveDef move = MoveCharge::Apply(base, charge);
        const int count = std::max(1, move.projectileCount);
        const bool leech = move.projectileStyle == ProjectileStyle::Seed;
        const std::uint32_t fallbackMesh = primitives.GetMesh(fg::PrimitiveType::Sphere);
        const auto style = move.projectileStyle;
        const bool leafStyle = style == ProjectileStyle::Leaf;
        std::vector<float> angles;
        if(leafStyle)
        {
            // Jitter one leaf per sector, then randomize the launch order.
            thread_local std::mt19937 rng {std::random_device {}()};
            std::uniform_real_distribution<float> unit(0.f, 1.f);
            const float turn = 6.2831853f;
            const float offset = turn * unit(rng);
            for(int i = 0; i < count; ++i)
                angles.push_back(offset + turn * (i + 0.7f * unit(rng)) / count);
            std::shuffle(angles.begin(), angles.end(), rng);
        }

        const float scale =
            move.projectileScale > 0.0f ? move.projectileScale : 0.1f;
        const float speed =
            move.projectileSpeed > 0.0f ? move.projectileSpeed : 10.0f;
        const float life =
            move.projectileLife > 0.0f ? move.projectileLife : 1.0f;
        const float radius =
            move.projectileRadius > 0.0f ? move.projectileRadius : 0.2f;
        const float damageScale = leech ? 1.0f : (Balance::kVolleyScale / static_cast<float>(count));
        const std::int64_t kind = leech ? 1 : 0;

        // `lift` is the floor's rise between the caster and the spawn point.
        const fra::Vec3 spawnBase =
            MoveTrajectory::Spawn(origin, forwardFlat) + fra::Vec3 {0.f, lift, 0.f};

        for(int i = 0; i < count; ++i)
        {
            if(style == ProjectileStyle::Sand || style == ProjectileStyle::Gust)
            {
                registry.CreateEntity(fg::NameComponent {.name = std::string(move.name)},
                    fg::TransformComponent {.position = spawnBase},
                    PokemonProjectile {.owner = static_cast<std::int64_t>(owner),
                                       .moveId = std::string(move.id),
                                       .velX = forwardFlat.x * speed, .velZ = forwardFlat.z * speed,
                                       .life = life, .radius = radius, .damageScale = 1.f,
                                       .castCharge = charge});
                continue;
            }
            if(style == ProjectileStyle::Orb)
            {
                // MoveFxRenderSystem draws the shot at its simulated position.
                const fra::Vec3 direction =
                    count > 1 ? SpreadDir(forwardFlat, move.projectileSpread) : forwardFlat;
                registry.CreateEntity(
                    fg::NameComponent {.name = "Orb"},
                    fg::TransformComponent {.position = spawnBase, .scale = fra::Vec3 {scale}},
                    PokemonProjectile {.owner = static_cast<std::int64_t>(owner),
                                       .moveId = std::string(move.id),
                                       .velX = direction.x * speed,
                                       .velY = 0.0f,
                                       .velZ = direction.z * speed,
                                       .life = life,
                                       .radius = radius,
                                       .damageScale = count > 1 ? Balance::kVolleyScale / static_cast<float>(count) : 1.0f,
                                       .castCharge = charge,
                                       .kind = 0,
                                       .wavePhase = i * 2.4f});
                continue;
            }
            if(style == ProjectileStyle::Bubble || style == ProjectileStyle::Ember)
            {
                // Reserve the central lane for the aim direction.
                const float lane = count > 1 ? 2.0f * i / (count - 1) - 1.0f : 0.0f;
                const fra::Vec3 direction =
                    MoveTrajectory::LaneDirection(move, forwardFlat, lane);
                const bool fire = style == ProjectileStyle::Ember;
                PokemonProjectile shot {.owner = static_cast<std::int64_t>(owner),
                                        .moveId = std::string(move.id),
                                        .velX = direction.x * speed,
                                        .velY = MoveTrajectory::LaunchLift(move),
                                        .velZ = direction.z * speed,
                                        .life = life,
                                        .radius = radius,
                                        .damageScale = damageScale,
                                        .castCharge = charge,
                                        .wavePhase = i * 2.4f};
                if(fire)
                {
                    shot.spinSpeed = 10.0f;
                    shot.spinAxisX = direction.z;
                    shot.spinAxisY = 0.0f;
                    shot.spinAxisZ = -direction.x;
                    const auto ember = registry.CreateEntity(
                        fg::NameComponent {.name = "Ember"},
                        fg::TransformComponent {.position = spawnBase,
                                                .scale = fra::Vec3(2.0f, 1.75f, 2.2f) * scale},
                        fg::MeshComponent {.meshId = fallbackMesh, .castShadows = true},
                        fg::MaterialComponent {.materialId = CoalMaterial(primitives, assets)},
                        MakeEmberTrail(direction), shot);
                    const auto glow = registry.CreateEntity(
                        fg::NameComponent {.name = "EmberGlow"}, fg::TransformComponent {},
                        fg::LightComponent {.color = {1.f, 0.22f, 0.035f}, .radius = 2.4f,
                                            .intensity = 3.f, .castShadows = false});
                    registry.SetParent(glow, ember);
                }
                else
                {
                    registry.CreateEntity(fg::NameComponent {.name = "Bubble"},
                        fg::TransformComponent {.position = spawnBase + MoveTrajectory::BubbleOffset(direction, lane)},
                        shot);
                }
                continue;
            }
            const auto dir = leafStyle ? forwardFlat
                                       : SpreadDir(forwardFlat, move.projectileSpread);
            fra::Vec3 vel = dir * speed;
            vel.y += MoveTrajectory::LaunchLift(move);
            const auto pos = spawnBase;

            const fra::Quat baseRot =
                fra::LookRotation(-fra::Normalize(vel), fra::Vec3 {0.0f, 1.0f, 0.0f});

            // Razor leaves spin in flight; seeds keep a stable facing.
            fra::Vec3 spinAxis {0.0f, 1.0f, 0.0f};
            float     spinSpeed = 0.0f;
            float     spinAngle = 0.0f;
            fra::Quat rot       = baseRot;
            if(leafStyle)
            {
                thread_local std::mt19937 rng {std::random_device {}()};
                std::uniform_real_distribution<float> axisDist(-1.0f, 1.0f);
                std::uniform_real_distribution<float> speedDist(9.0f, 18.0f);
                std::uniform_real_distribution<float> angleDist(0.0f, 6.2831853f);
                fra::Vec3 axis {axisDist(rng), axisDist(rng), axisDist(rng)};
                if(fra::Dot(axis, axis) < 1e-4f)
                {
                    axis = fra::Vec3 {0.0f, 1.0f, 0.0f};
                }
                spinAxis  = fra::Normalize(axis);
                spinSpeed = speedDist(rng);
                spinAngle = angleDist(rng);
                rot = baseRot * fra::AngleAxis(spinAngle, spinAxis);
            }

            const PokemonProjectile shot {.owner       = static_cast<std::int64_t>(owner),
                                   .moveId      = std::string(move.id),
                                   .velX        = vel.x,
                                   .velY        = vel.y,
                                   .velZ        = vel.z,
                                   .life        = life,
                                   .radius      = radius,
                                   .damageScale = damageScale,
                                   .castCharge = charge,
                                   .kind        = kind,
                                   .consumed    = false,
                                   .spinAxisX   = spinAxis.x,
                                   .spinAxisY   = spinAxis.y,
                                   .spinAxisZ   = spinAxis.z,
                                   .spinSpeed   = spinSpeed,
                                   .spinAngle   = spinAngle,
                                   .flightTime  = leafStyle ? -0.34f - 0.032f * i : 0.f,
                                   .wavePhase   = leafStyle ? angles[i] : 0.f};
            if(leech)
            {
                const auto seed = SpawnSeedVisual(registry, primitives, assets, scene);
                registry.TryGetComponents<fg::TransformComponent>(seed, [&](fg::TransformComponent &t) {
                    t.position = pos;
                    t.rotation = rot;
                });
                fg::TransformUtil::MarkDirty(registry, seed);
                registry.AddComponents(seed, shot);
                continue;
            }
            registry.CreateEntity(
                fg::NameComponent {.name = "RazorLeaf"},
                fg::TransformComponent {.position = pos, .scale = fra::Vec3 {0.001f}, .rotation = rot},
                shot);
        }
    }

    // Back-compat for callers without an AssetRegistry (falls back to spheres).
    inline void SpawnForMove(fr::Registry &registry, fg::PrimitiveMeshFactory &primitives,
                             fr::Entity owner, const MoveDef &move, const fra::Vec3 &origin,
                             const fra::Vec3 &forwardFlat)
    {
        SpawnForMove(registry, primitives, nullptr, owner, move, origin, forwardFlat);
    }
} // namespace PokemonProjectileUtil
