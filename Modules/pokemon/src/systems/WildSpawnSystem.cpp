#include "systems/WildSpawnSystem.hpp"

#include "components/PokemonComponents.hpp"
#include "components/StatusEffectComponents.hpp"
#include "data/ElementType.hpp"
#include "data/PokemonCatalog.hpp"
#include "data/WildTypes.hpp"

#include "systems/PokemonMovesetUtil.hpp"
#include "systems/WildPhysicsUtil.hpp"

#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/ECS/Components/AnimatorComponent.hpp>
#include <Frigga/ECS/Components/HealthBarComponent.hpp>
#include <Frigga/ECS/Components/BillboardTextComponent.hpp>
#include <Frigga/ECS/Components/MaterialComponent.hpp>
#include <Frigga/ECS/Components/MeshComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>
#include <Frigga/Scene/Prefab.hpp>

#include <Freya/Asset/Material.hpp>

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace
{
    /// Global budget: Prefab::Instantiate deserializes + scans named entities (O(scene)).
    /// Per-area caps used to explode to dozens of loads in one Simulation tick.
    constexpr int kMaxSpawnPerFrame = 32;

    thread_local std::mt19937 rng {std::random_device {}()};

    [[nodiscard]] float Rand01()
    {
        std::uniform_real_distribution<float> dist(0.0f, 1.0f);
        return dist(rng);
    }

    [[nodiscard]] std::int64_t RandLevel(std::int64_t lo, std::int64_t hi)
    {
        if(hi < lo)
        {
            std::swap(lo, hi);
        }
        std::uniform_int_distribution<int> dist(static_cast<int>(lo), static_cast<int>(hi));
        return dist(rng);
    }

    [[nodiscard]] std::uint32_t WildMaterial(fg::PrimitiveMeshFactory &primitives)
    {
        static std::uint32_t id = 0;
        if(id == 0)
        {
            fg::MaterialCreateInfo info {};
            info.albedoFactor    = {0.28f, 0.72f, 0.32f, 1.0f};
            info.emissiveFactor  = {0.05f, 0.15f, 0.04f};
            info.roughnessFactor = 0.8f;
            fra::SetFlag(info.flags, fra::MaterialFlags::Unlit, false);
            id                   = primitives.CreateMaterial(info);
        }
        return id;
    }

    /// How far above the area centre the floor probe starts, and how far below it may reach.
    constexpr float kGroundProbeUp    = 2.0f;
    constexpr float kGroundProbeDepth = 4.0f;
    constexpr float kMaxSpawnStep     = 0.2f;

    /// Walkable height under @p spot, probed down from just above @p fromY. Keeps @p outY at
    /// @p fromY when nothing is hit. Returns false when the first body below is another character
    /// (a Pokémon or the player): that spot is occupied and must not be used.
    [[nodiscard]] bool GroundUnder(fr::Registry &registry, const skr::Arc<fg::Physics> &physics,
                                   const fra::Vec3 &spot, float fromY, float &outY)
    {
        outY = fromY;
        const fra::Vec3 origin {spot.x, fromY + kGroundProbeUp, spot.z};
        const fg::RaycastHit hit =
            physics->Raycast(origin, fra::Vec3 {0.0f, -1.0f, 0.0f}, kGroundProbeUp + kGroundProbeDepth);
        if(!hit.hit)
        {
            return true;
        }
        if(registry.HasComponent<CharacterControllerComponent>(static_cast<fr::Entity>(hit.entityId)))
        {
            return false;
        }
        // Something standing on the floor (rock, wall, log): do not spawn on top of it.
        if(hit.point.y > fromY + kMaxSpawnStep)
        {
            return false;
        }
        outY = hit.point.y;
        return true;
    }

    void ResetLocalTransform(fr::Registry &registry, fr::Entity entity)
    {
        if(!registry.HasComponent<fg::TransformComponent>(entity))
        {
            return;
        }
        // Keep the prefab's authored scale: it is the per-species size knob.
        registry.TryGetComponents<fg::TransformComponent>(entity, [&](fg::TransformComponent &t) {
            t.position = {};
            t.rotation = fra::Quat {0.0f, 0.0f, 0.0f, 1.0f};
        });
        fg::TransformUtil::MarkDirty(registry, entity);
    }
} // namespace

WildSpawnSystem::WildSpawnSystem(const skr::Arc<fr::Registry> &registry,
                                 const skr::Arc<fg::PrimitiveMeshFactory> &primitives,
                                 const skr::Arc<fg::AssetRegistry> &assets,
                                 const skr::Arc<fg::Scene> &scene,
                                 const skr::Arc<fg::Physics> &physics)
    : fr::System(registry), mPrimitives(primitives), mAssets(assets), mScene(scene),
      mPhysics(physics)
{
    if(assets)
    {
        std::string error;
        if(!LoadSpeciesCatalog(assets->ResourcesRoot(), &error))
        {
            std::fprintf(stderr, "[pokemon] species catalog: %s\n", error.c_str());
        }
    }
}

bool WildSpawnSystem::SpawnOne(fr::Entity areaEntity, WildSpawnArea &area, const fra::Vec3 &center,
                               std::vector<fra::Vec3> &occupied)
{
    // Pool = every known species in the area's list; one is picked uniformly per spawn.
    std::vector<const SpeciesDef *> pool;
    for(const std::string &id : ParseSpeciesList(area.speciesId))
    {
        if(const SpeciesDef *def = FindSpecies(id))
        {
            pool.push_back(def);
        }
    }
    if(pool.empty())
    {
        if(const SpeciesDef *fallback = FindSpecies("bulbasaur"))
        {
            pool.push_back(fallback);
        }
    }
    if(pool.empty() || !mPrimitives)
    {
        return false;
    }
    const std::size_t pick = std::min(pool.size() - 1,
                                      static_cast<std::size_t>(Rand01() * static_cast<float>(pool.size())));
    const SpeciesDef *species = pool[pick];
    const std::string speciesName = species->displayName.empty()
                                        ? std::string(species->id)
                                        : std::string(species->displayName);

    // Free spot: clear of every living/reserved wild (sum of radii + margin) and of scenery.
    constexpr int   kPlacementAttempts = 8;
    constexpr float kSpawnMargin       = 0.2f;
    const float     minSeparation      = WildPhysics::kRadius * 2.0f + kSpawnMargin;
    fra::Vec3       pos {};
    bool            placed = false;
    for(int attempt = 0; attempt < kPlacementAttempts && !placed; ++attempt)
    {
        const float angle = Rand01() * 6.2831853f;
        const float dist  = std::sqrt(Rand01()) * std::max(0.5f, area.spawnRadius * 0.85f);
        const fra::Vec3 candidate {center.x + std::cos(angle) * dist, center.y,
                                   center.z + std::sin(angle) * dist};
        bool free = true;
        for(const fra::Vec3 &other : occupied)
        {
            const float dx = other.x - candidate.x;
            const float dz = other.z - candidate.z;
            if(dx * dx + dz * dz < minSeparation * minSeparation)
            {
                free = false;
                break;
            }
        }
        float groundY = center.y;
        if(free && mPhysics)
        {
            free = GroundUnder(*mRegistry, mPhysics, candidate, center.y, groundY);
        }
        if(free && mPhysics)
        {
            // Sample above the ground plane so the floor itself never counts as an obstacle.
            const auto hits = mPhysics->OverlapSphere(
                fra::Vec3 {candidate.x, groundY, candidate.z} +
                    fra::Vec3 {0.0f, WildPhysics::kRadius + 0.45f, 0.0f},
                WildPhysics::kRadius - 0.1f);
            free = hits.empty();
        }
        if(free)
        {
            pos    = fra::Vec3 {candidate.x, groundY, candidate.z};
            placed = true;
        }
    }
    if(!placed)
    {
        return false;
    }
    occupied.push_back(pos);

    std::int64_t personality = species->defaultPersonality;
    if(!WildPersonality::IsValid(personality))
    {
        personality = WildPersonality::kPeaceful;
    }

    const std::int64_t level = RandLevel(area.levelMin, area.levelMax);

    PokemonIdentity identity {};
    identity.speciesId = std::string(species->id);
    identity.nickname  = "Wild " + speciesName;
    identity.level     = level;

    PokemonTypes types {};
    types.primary   = static_cast<std::int64_t>(species->primary);
    types.secondary = static_cast<std::int64_t>(species->secondary);

    WildPokemonAI ai {};
    ai.spawnArea   = static_cast<std::int64_t>(areaEntity);
    ai.personality = personality;
    ai.state       = WildAIState::kPassive;
    ai.homeX       = center.x;
    ai.homeZ       = center.z;
    ai.alertRadius = area.alertRadius;
    ai.spawnRadius = area.spawnRadius;
    ai.wanderTimer = 0.5f + Rand01();
    ai.profAccel      = species->locomotion.accelMul;
    ai.profBrake      = species->locomotion.brakeMul;
    ai.profTurn       = species->locomotion.turnMul;
    ai.restMin        = species->locomotion.restMin;
    ai.restMax        = species->locomotion.restMax;
    ai.wanderRange    = species->locomotion.wanderRange;
    ai.personalMargin = species->locomotion.personalMargin;
    ai.seed        = static_cast<std::int64_t>(rng() & 0x7fffffffu);
    ai.sideSign    = Rand01() < 0.5f ? -1.0f : 1.0f;
    ai.strafeSign  = ai.sideSign;
    ai.activityTimer = Rand01() * 2.0f;
    ai.probeTimer    = Rand01() * 0.2f;
    ai.decisionTimer = Rand01() * 0.2f;
    {
        const float wanderAngle = Rand01() * 6.2831853f;
        ai.wanderDirX           = std::cos(wanderAngle);
        ai.wanderDirZ           = std::sin(wanderAngle);
    }

    const fr::Entity root = mRegistry->CreateEntity(
        fg::NameComponent {.name = "Wild" + speciesName},
        fg::TransformComponent {.position = pos},
        fg::HealthBarComponent {.fill = 1.0f, .offset = {0.0f, 1.1f, 0.0f}},
        fg::BillboardTextComponent {.text = speciesName, .heightMeters = 0.2f, .borderWidth = 1.1f, .offset = {0.0f, 1.25f, 0.0f}},
         identity,
        PokemonIVs {}, PokemonStats {.dirty = true}, types, PokemonVitals {},
        PokemonMovesets::ForSpecies(species->id),
        PokemonCombatState {}, PokemonStatus {}, PokemonEffects {},
        PokemonTeam {.team = PokemonTeamId::kWild}, ai);
    // One flush for the combat root before parenting the visual under it.
    mRegistry->ExecuteTasks();

    bool spawnedVisual = false;
    if(mAssets && mScene)
    {
        fr::Entity visualRoot = fr::NullEntity;
        if(fg::Prefab::Load(*mAssets, *mScene, species->prefab, root, visualRoot) &&
           visualRoot != fr::NullEntity)
        {
            ResetLocalTransform(*mRegistry, visualRoot);
            if(mRegistry->HasComponent<fg::NameComponent>(visualRoot))
            {
                mRegistry->TryGetComponents<fg::NameComponent>(
                    visualRoot, [&](fg::NameComponent &n) { n.name = "Wild" + speciesName + "Mesh"; });
            }
            if(mRegistry->HasComponent<fg::AnimatorComponent>(visualRoot))
            {
                mRegistry->TryGetComponents<fg::AnimatorComponent>(
                    visualRoot, [&](fg::AnimatorComponent &anim) {
                        // All Pokémon bodies are GPU-skinned; do not rely on the prefab flag.
                        anim.useGpu = true;
                        anim.playing = true;
                        anim.loop    = true;
                        if(anim.clipName.empty())
                        {
                            anim.clipName = std::string(ClipFor(species->id, ClipRole::Idle));
                        }
                    });
            }
            spawnedVisual = true;
        }
    }

    if(!spawnedVisual)
    {
        const std::uint32_t meshId = mPrimitives->GetMesh(fg::PrimitiveType::Capsule);
        const std::uint32_t matId  = WildMaterial(*mPrimitives);
        const fr::Entity visual    = mRegistry->CreateEntity(
            fg::NameComponent {.name = "Wild" + speciesName + "Mesh"},
            fg::TransformComponent {.scale = {0.55f, 0.55f, 0.55f}},
            fg::MeshComponent {.meshId = meshId, .castShadows = true},
            fg::MaterialComponent {.materialId = matId});
        mRegistry->ExecuteTasks();
        fg::TransformUtil::Reparent(*mRegistry, visual, root, false);
    }

    WildPhysics::AttachCharacter(*mRegistry, mPhysics, root);

    // WorldTransformComponent is only propagated in PostUpdate. Without this, the new body and
    // its visual are drawn at the identity world (0,0,0) for a frame before snapping to the spawn.
    mRegistry->ExecuteTasks();
    fg::TransformUtil::RefreshWorld(*mRegistry, root);
    return true;
}

void WildSpawnSystem::Update(float deltaTime)
{
    if(!mPrimitives)
    {
        return;
    }

    struct AreaInfo
    {
        fr::Entity    entity = fr::NullEntity;
        fra::Vec3     center {};
        int           count = 0;
    };

    std::vector<AreaInfo> areas;
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, WildSpawnArea &, fg::TransformComponent &) {
            AreaInfo info;
            info.entity = entity;
            info.center = fg::TransformUtil::GetWorldPose(*mRegistry, entity).position;
            areas.push_back(info);
        });

    if(areas.empty())
    {
        return;
    }

    // A wild temporarily hidden inside a ball still occupies its spawn slot.
    mRegistry->CreateMutation()->IncludingDisabled().Each([&](fr::Entity, WildPokemonAI &ai) {
        for(AreaInfo &info : areas)
        {
            if(ai.spawnArea == static_cast<std::int64_t>(info.entity))
            {
                ++info.count;
            }
        }
    });

    for(auto it = mDeferred.begin(); it != mDeferred.end();)
    {
        it->second -= deltaTime;
        it = it->second <= 0.0f ? mDeferred.erase(it) : std::next(it);
    }

    // Positions already taken, shared across the batch so one frame cannot stack spawns.
    std::vector<fra::Vec3> occupied;
    mRegistry->CreateMutation()->Each([&](fr::Entity, WildPokemonAI &, fg::TransformComponent &t) {
        occupied.push_back(t.position);
    });

    int spawnedThisFrame = 0;
    for(AreaInfo &info : areas)
    {
        if(spawnedThisFrame >= kMaxSpawnPerFrame)
        {
            break;
        }

        mRegistry->TryGetComponents<WildSpawnArea>(info.entity, [&](WildSpawnArea &area) {
            if(spawnedThisFrame >= kMaxSpawnPerFrame)
            {
                return;
            }

            if(mDeferred.count(info.entity) != 0)
            {
                return;
            }
            const int live = info.count;
            if(live >= static_cast<int>(area.lastLiveCount))
            {
                const int appeared = live - static_cast<int>(area.lastLiveCount);
                area.pendingSpawns =
                    std::max<std::int64_t>(0, area.pendingSpawns - appeared);
            }
            area.lastLiveCount = live;

            const int need = static_cast<int>(area.maxCount) - live -
                             static_cast<int>(area.pendingSpawns);
            if(need <= 0)
            {
                return;
            }

            if(SpawnOne(info.entity, area, info.center, occupied))
            {
                ++area.pendingSpawns;
                ++spawnedThisFrame;
            }
            else
            {
                // No vacancy (or no valid species): wait before trying this area again.
                mDeferred[info.entity] = 1.0f;
            }
        });
    }
}
