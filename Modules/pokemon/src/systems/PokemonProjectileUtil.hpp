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
#include <Frigga/ECS/Components/BillboardComponent.hpp>
#include <Frigga/ECS/Components/MeshComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <Frigga/ECS/Components/ParticleEmitterComponent.hpp>

#include <Freya/Asset/Material.hpp>
#include <Freya/Core/ParticleEmitter.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <string>

namespace PokemonProjectileUtil
{
    [[nodiscard]] inline std::uint32_t LeafMaterial(fg::PrimitiveMeshFactory &primitives)
    {
        static std::uint32_t id = 0;
        if(id == 0)
        {
            fg::MaterialCreateInfo info {};
            info.albedoFactor     = {0.35f, 0.9f, 0.22f, 1.0f};
            info.emissiveFactor   = {0.12f, 0.4f, 0.05f};
            info.roughnessFactor  = 0.85f;
            info.metalnessFactor  = 0.0f;
            fra::SetFlag(info.flags, fra::MaterialFlags::Unlit, true);
            fra::SetFlag(info.flags, fra::MaterialFlags::ReceiveShadow, false);
            id                    = primitives.CreateMaterial(info);
        }
        return id;
    }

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

    [[nodiscard]] inline glm::vec3 SpreadDir(const glm::vec3 &forward, float spreadRad)
    {
        thread_local std::mt19937 rng {std::random_device {}()};
        if(spreadRad <= 1e-4f)
        {
            return forward;
        }

        glm::vec3 up {0.0f, 1.0f, 0.0f};
        glm::vec3 right = glm::cross(forward, up);
        if(glm::dot(right, right) < 1e-6f)
        {
            right = glm::cross(forward, glm::vec3 {1.0f, 0.0f, 0.0f});
        }
        right           = glm::normalize(right);
        const glm::vec3 bilat = glm::normalize(glm::cross(right, forward));

        std::uniform_real_distribution<float> dist(-spreadRad, spreadRad);
        return glm::normalize(forward + right * dist(rng) + bilat * dist(rng));
    }

    [[nodiscard]] inline bool TryResolveRazorLeaf(fg::AssetRegistry *assets,
                                                   std::uint32_t &outMeshId,
                                                   std::uint32_t &outMaterialId)
    {
        if(assets == nullptr)
        {
            return false;
        }
        const fg::ModelAsset *model = assets->FindModel("Models/razor_leaf.glb");
        if(model == nullptr)
        {
            // First use: load from Resources/ so later spawns hit the cache.
            if(auto loaded = assets->LoadModel("Models/razor_leaf.glb");
               loaded && !loaded->submeshes.empty())
            {
                outMeshId     = loaded->submeshes[0].meshId;
                outMaterialId = loaded->submeshes[0].materialId;
                return outMeshId != 0;
            }
            return false;
        }
        if(model->submeshes.empty() || model->submeshes[0].meshId == 0)
        {
            return false;
        }
        outMeshId     = model->submeshes[0].meshId;
        outMaterialId = model->submeshes[0].materialId;
        return true;
    }

    /// Resolves Models/seed.glb (first submesh) for Leech Seed visuals.
    /// Returns false when the model is missing/unloaded so callers can fall back
    /// to the primitive sphere + SeedMaterial.
    [[nodiscard]] inline bool TryResolveSeed(fg::AssetRegistry *assets, std::uint32_t &outMeshId,
                                             std::uint32_t &outMaterialId)
    {
        if(assets == nullptr)
        {
            return false;
        }
        const fg::ModelAsset *model = assets->FindModel("Models/seed.glb");
        if(model == nullptr)
        {
            // First use: load from Resources/ so later spawns hit the cache.
            if(auto loaded = assets->LoadModel("Models/seed.glb");
               loaded && !loaded->submeshes.empty())
            {
                outMeshId     = loaded->submeshes[0].meshId;
                outMaterialId = loaded->submeshes[0].materialId;
                return outMeshId != 0;
            }
            return false;
        }
        if(model->submeshes.empty() || model->submeshes[0].meshId == 0)
        {
            return false;
        }
        outMeshId     = model->submeshes[0].meshId;
        outMaterialId = model->submeshes[0].materialId;
        return true;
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
                    info.albedoFactor = glm::vec4(1.0f);
                    info.emissive = info.albedo;
                    info.emissiveFactor = {0.75f, 0.55f, 0.25f};
                }
            }
            id = primitives.CreateMaterial(info);
        }
        return id;
    }

    [[nodiscard]] inline fg::ParticleEmitterComponent MakeTrail(ProjectileStyle style,
                                                               const glm::vec3 &dir)
    {
        fg::ParticleEmitterComponent component {};
        if(style != ProjectileStyle::Leaf && style != ProjectileStyle::Ember)
        {
            return component;
        }
        fra::ParticleEmitter emitter {};
        emitter.velocity       = -dir * 0.6f;
        emitter.velocityJitter = glm::vec3 {0.12f};
        emitter.blend          = fra::BillboardBlend::Additive;
        emitter.maxParticles   = 32;
        if(style == ProjectileStyle::Leaf)
        {
            emitter.spawnRate = 40.0f;
            emitter.lifetime  = 0.08f;
            emitter.size0     = 0.07f;
            emitter.size1     = 0.01f;
            emitter.color0    = {0.5f, 1.0f, 0.4f, 0.9f};
            emitter.color1    = {0.1f, 0.5f, 0.1f, 0.0f};
        }
        else
        {
            emitter.spawnRate = 50.0f;
            emitter.lifetime  = 0.25f;
            emitter.size0     = 0.1f;
            emitter.size1     = 0.02f;
            emitter.color0    = {1.0f, 0.9f, 0.3f, 1.0f};
            emitter.color1    = {1.0f, 0.35f, 0.05f, 0.0f};
            emitter.gravity   = {0.0f, 0.6f, 0.0f};
        }
        component.playing = true;
        component.runtime = emitter;
        return component;
    }

    inline void SpawnForMove(fr::Registry &registry, fg::PrimitiveMeshFactory &primitives,
                             fg::AssetRegistry *assets, fr::Entity owner, const MoveDef &base,
                             const glm::vec3 &origin, const glm::vec3 &forwardFlat, float charge = 0.f)
    {
        const MoveDef move = MoveCharge::Apply(base, charge);
        const int count = std::max(1, move.projectileCount);
        const bool leech =
            move.delivery == MoveDelivery::StatusRanged || move.id == "leech_seed";
        const std::uint32_t fallbackMesh = primitives.GetMesh(fg::PrimitiveType::Sphere);
        const std::uint32_t fallbackLeafMat = LeafMaterial(primitives);
        const std::uint32_t seedMat         = SeedMaterial(primitives);

        // Body mesh and material by style.
        const ProjectileStyle style   = move.projectileStyle;
        const bool            leafStyle = style == ProjectileStyle::Leaf;
        std::uint32_t leafMesh = fallbackMesh;
        std::uint32_t leafMat  = fallbackLeafMat;
        if(leafStyle)
        {
            std::uint32_t prefabMesh = 0;
            std::uint32_t prefabMat  = 0;
            if(TryResolveRazorLeaf(assets, prefabMesh, prefabMat))
            {
                leafMesh = prefabMesh;
                leafMat  = prefabMat != 0 ? prefabMat : fallbackLeafMat;
            }
        }

        // Leech Seed flies as the authored Models/seed.glb; sphere fallback.
        std::uint32_t seedMesh = 0;
        std::uint32_t seedMatFinal = seedMat;
        {
            std::uint32_t seedModelMat = 0;
            if(TryResolveSeed(assets, seedMesh, seedModelMat))
            {
                if(seedModelMat != 0)
                {
                    seedMatFinal = seedModelMat;
                }
            }
            else
            {
                seedMesh = fallbackMesh;
            }
        }

        const std::uint32_t seedMeshFinal = seedMesh;
        const float scale =
            move.projectileScale > 0.0f ? move.projectileScale : (leech ? 0.28f : 0.1f);
        const float speed =
            move.projectileSpeed > 0.0f ? move.projectileSpeed : 10.0f;
        const float life =
            move.projectileLife > 0.0f ? move.projectileLife : 1.0f;
        const float radius =
            move.projectileRadius > 0.0f ? move.projectileRadius : 0.2f;
        const float damageScale = leech ? 1.0f : (1.35f / static_cast<float>(count));
        const std::int64_t kind = leech ? 1 : 0;

        const glm::vec3 spawnBase =
            MoveTrajectory::Spawn(origin, forwardFlat);

        for(int i = 0; i < count; ++i)
        {
            if(style == ProjectileStyle::Bubble || style == ProjectileStyle::Ember)
            {
                // Reserve the central lane for the aim direction.
                const float lane = count > 1 ? 2.0f * i / (count - 1) - 1.0f : 0.0f;
                const glm::vec3 direction =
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
                    registry.CreateEntity(
                        fg::NameComponent {.name = "Ember"},
                        fg::TransformComponent {.position = spawnBase,
                                                .scale = glm::vec3(2.0f, 1.75f, 2.2f) * scale},
                        fg::MeshComponent {.meshId = fallbackMesh, .castShadows = true},
                        fg::MaterialComponent {.materialId = CoalMaterial(primitives, assets)},
                        MakeTrail(style, direction), shot);
                }
                else
                {
                    fg::BillboardComponent bubble;
                    bubble.size = glm::vec2(radius * 2.45f);
                    if(assets)
                    {
                        if(auto image = assets->LoadTexture("Textures/VFX/bubble.png"))
                            bubble.textureId = image->textureId;
                    }
                    if(!bubble.textureId)
                        bubble.color = {0.25f, 0.85f, 1.0f, 0.7f};
                    registry.CreateEntity(fg::NameComponent {.name = "Bubble"},
                        fg::TransformComponent {.position = spawnBase + MoveTrajectory::BubbleOffset(direction, lane)},
                        bubble, shot);
                }
                continue;
            }
            glm::vec3 dir = SpreadDir(forwardFlat, move.projectileSpread);
            // Slight vertical bias so the volley reads as a leaf burst.
            if(leafStyle)
            {
                thread_local std::mt19937 rng {std::random_device {}()};
                std::uniform_real_distribution<float> lift(-0.12f, 0.18f);
                dir = glm::normalize(dir + glm::vec3 {0.0f, lift(rng), 0.0f});
            }

            glm::vec3 vel = dir * speed;
            vel.y += MoveTrajectory::LaunchLift(move);
            glm::vec3       pos = spawnBase;
            if(!leech)
            {
                // Stagger flakes a bit so the burst isn't a single blob.
                thread_local std::mt19937 rng {std::random_device {}()};
                std::uniform_real_distribution<float> jitter(-0.12f, 0.12f);
                pos += glm::vec3 {jitter(rng), jitter(rng) * 0.5f, jitter(rng)};
            }

            const glm::quat baseRot =
                glm::quatLookAt(-glm::normalize(vel), glm::vec3 {0.0f, 1.0f, 0.0f});

            // Razor leaves spin in flight; seeds keep a stable facing.
            glm::vec3 spinAxis {0.0f, 1.0f, 0.0f};
            float     spinSpeed = 0.0f;
            float     spinAngle = 0.0f;
            glm::quat rot       = baseRot;
            if(leafStyle)
            {
                thread_local std::mt19937 rng {std::random_device {}()};
                std::uniform_real_distribution<float> axisDist(-1.0f, 1.0f);
                std::uniform_real_distribution<float> speedDist(9.0f, 18.0f);
                std::uniform_real_distribution<float> angleDist(0.0f, 6.2831853f);
                glm::vec3 axis {axisDist(rng), axisDist(rng), axisDist(rng)};
                if(glm::dot(axis, axis) < 1e-4f)
                {
                    axis = glm::vec3 {0.0f, 1.0f, 0.0f};
                }
                spinAxis  = glm::normalize(axis);
                spinSpeed = speedDist(rng);
                spinAngle = angleDist(rng);
                rot = baseRot * glm::angleAxis(spinAngle, spinAxis);
            }

            const std::uint32_t meshId = leech ? seedMeshFinal : leafMesh;
            const std::uint32_t matId  = leech ? seedMatFinal : leafMat;

            registry.CreateEntity(
                fg::NameComponent {.name = leech ? "LeechSeed" : "RazorLeaf"},
                fg::TransformComponent {.position = pos,
                                        .scale    = {scale, scale, scale},
                                        .rotation = rot},
                fg::MeshComponent {.meshId = meshId, .castShadows = !leech},
                fg::MaterialComponent {.materialId = matId},
                MakeTrail(style, dir),
                PokemonProjectile {.owner       = static_cast<std::int64_t>(owner),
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
                                   .spinAngle   = spinAngle});
        }
    }

    // Back-compat for callers without an AssetRegistry (falls back to spheres).
    inline void SpawnForMove(fr::Registry &registry, fg::PrimitiveMeshFactory &primitives,
                             fr::Entity owner, const MoveDef &move, const glm::vec3 &origin,
                             const glm::vec3 &forwardFlat)
    {
        SpawnForMove(registry, primitives, nullptr, owner, move, origin, forwardFlat);
    }
} // namespace PokemonProjectileUtil
