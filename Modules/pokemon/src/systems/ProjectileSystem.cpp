#include "systems/ProjectileSystem.hpp"

#include "components/PokemonComponents.hpp"
#include "systems/MoveTrajectory.hpp"
#include "data/PokemonCatalog.hpp"
#include "moves/MoveScript.hpp"
#include "systems/MoveFxBus.hpp"
#include "systems/PokemonCombatUtil.hpp"

#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/Components/BillboardComponent.hpp>
#include <Frigga/ECS/Components/ParticleEmitterComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

ProjectileSystem::ProjectileSystem(const skr::Arc<fr::Registry> &registry,
                                   const skr::Arc<fg::Physics> &physics,
                                   const skr::Arc<fg::AnimationController> &animation)
    : fr::System(registry), mPhysics(physics), mAnimation(animation)
{
}

void ProjectileSystem::Update(float deltaTime)
{
    if(deltaTime <= 0.0f)
    {
        return;
    }

    std::vector<std::pair<fr::Entity, glm::vec3>> candidates;
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, PokemonVitals &vitals, fg::TransformComponent &) {
            if(vitals.knockedOut)
            {
                return;
            }
            candidates.emplace_back(entity,
                                    fg::TransformUtil::GetWorldPose(*mRegistry, entity).position);
        });

    std::vector<fr::Entity> toDestroy;
    std::vector<fr::Entity> moved;

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, PokemonProjectile &proj, fg::TransformComponent &transform) {
            if(proj.consumed)
            {
                toDestroy.push_back(entity);
                return;
            }

            proj.life -= deltaTime;
            if(proj.life <= 0.0f)
            {
                MoveFxEvent expire;
                expire.phase  = MoveFxPhase::Expire;
                expire.moveId = proj.moveId;
                expire.author = static_cast<fr::Entity>(proj.owner);
                expire.end    = transform.position;
                MoveFxBus::Push(std::move(expire));
                toDestroy.push_back(entity);
                return;
            }

            const auto owner = static_cast<fr::Entity>(proj.owner);
            const MoveDef *base = FindMove(proj.moveId);
            if(!base || !mRegistry->HasComponent<PokemonVitals>(owner))
            {
                toDestroy.push_back(entity);
                return;
            }

            const auto charged = MoveCharge::Apply(*base, proj.castCharge);
            const MoveDef *def = &charged;
            if(proj.grounded)
            {
                for(const auto &[target, feet] : candidates)
                {
                    const auto offset = feet - transform.position;
                    const float height = glm::dot(offset, proj.groundNormal);
                    if(target == owner || std::abs(height) > 0.36f ||
                       glm::length(offset - height * proj.groundNormal) > proj.radius ||
                       !PokemonCombat::IsHostile(*mRegistry, owner, target) ||
                       StatusEffects::Has(*mRegistry, target, StatusEffectKind::Burn))
                    {
                        continue;
                    }
                    StatusEffects::Apply(*mRegistry, target,
                        StatusEffectInstance {.kind = StatusEffectKind::Burn,
                                              .duration = def->inflictDuration,
                                              .interval = def->inflictInterval,
                                              .intensity = def->inflictIntensity,
                                              .source = proj.owner});
                    PokemonCombat::NoteAttacker(*mRegistry, owner, target);
                }
                return;
            }

            const bool coal = def->projectileStyle == ProjectileStyle::Ember;
            glm::vec3 vel {proj.velX, proj.velY, proj.velZ};
            const float t = proj.flightTime;
            proj.flightTime += deltaTime;
            const bool ballistic = MoveTrajectory::IsBallistic(def->projectileStyle);
            if(ballistic)
            {
                // Mean vertical velocity integrates the parabola exactly between casts.
                constexpr float gravity = MoveTrajectory::kGravity;
                vel.y -= 0.5f * gravity * deltaTime;
                proj.velY -= gravity * deltaTime;
            }
            else if(def->projectileStyle == ProjectileStyle::Bubble)
            {
                mRegistry->TryGetComponents<fg::BillboardComponent>(entity,
                    [&](fg::BillboardComponent &bubble) {
                        const float pulse = std::sin(t * 12 + proj.wavePhase);
                        bubble.size = glm::vec2(proj.radius * (2.45f + pulse * 0.22f));
                    });
                const auto side = glm::normalize(glm::vec3 {vel.z, 0, -vel.x});
                auto drift = [&](float age) {
                    const float phase = proj.wavePhase;
                    return side * (0.18f * std::sin(11 * age + phase) +
                                   0.055f * std::sin(23 * age - phase)) +
                           glm::vec3 {0, 0.22f * age + 0.13f * std::sin(14 * age + phase), 0};
                };
                vel += (drift(proj.flightTime) - drift(t)) / deltaTime;
            }
            const float     speed = glm::length(vel);
            if(speed < 1e-4f)
            {
                toDestroy.push_back(entity);
                return;
            }

            const glm::vec3 dir      = vel / speed;
            const glm::vec3 oldPos   = transform.position;
            const glm::vec3 newPos   = oldPos + vel * deltaTime;
            transform.position       = newPos;
            const glm::quat baseRot =
                std::abs(dir.y) > 0.999f ? transform.rotation :
                glm::quatLookAt(-dir, glm::vec3 {0.0f, 1.0f, 0.0f});
            if(proj.kind == 0 && std::abs(proj.spinSpeed) > 1e-4f)
            {
                proj.spinAngle += proj.spinSpeed * deltaTime;
                glm::vec3 axis {proj.spinAxisX, proj.spinAxisY, proj.spinAxisZ};
                if(glm::dot(axis, axis) < 1e-6f)
                {
                    axis = glm::vec3 {0.0f, 1.0f, 0.0f};
                }
                else
                {
                    axis = glm::normalize(axis);
                }
                transform.rotation = baseRot * glm::angleAxis(proj.spinAngle, axis);
            }
            else
            {
                transform.rotation = baseRot;
            }
            moved.push_back(entity);

            fr::Entity hit = fr::NullEntity;
            const bool bubble = def->projectileStyle == ProjectileStyle::Bubble;
            glm::vec3 contact = newPos;

            if(mPhysics)
            {
                fg::QueryFilter filter {};
                filter.ignoreEntity = proj.struck >= 0 ? static_cast<std::uint64_t>(proj.struck)
                                                        : static_cast<std::uint64_t>(owner);
                const float castDist = ballistic ? speed * deltaTime : std::max(speed * deltaTime, 0.05f) + proj.radius;
                const auto  cast =
                    mPhysics->SphereCast(oldPos, dir, proj.radius, castDist, filter);
                if(def->projectileStyle == ProjectileStyle::Seed && cast.hit &&
                   !mRegistry->HasComponent<PokemonVitals>(static_cast<fr::Entity>(cast.entityId)))
                {
                    // A seed that reaches terrain cannot drain a target behind it.
                    toDestroy.push_back(entity);
                    return;
                }
                if(bubble && cast.hit)
                {
                    contact = cast.point;
                    if(!mRegistry->HasComponent<PokemonVitals>(static_cast<fr::Entity>(cast.entityId)))
                    {
                        MoveFxBus::Push(MoveFxEvent {.phase = MoveFxPhase::Contact,
                                                     .moveId = proj.moveId, .author = owner,
                                                     .end = contact, .normal = cast.normal});
                        toDestroy.push_back(entity);
                        return;
                    }
                }
                if(coal && cast.hit &&
                   !mRegistry->HasComponent<PokemonVitals>(static_cast<fr::Entity>(cast.entityId)))
                {
                    if(cast.normal.y < 0.5f)
                    {
                        // A wall arrests horizontal travel. Drop just outside the surface.
                        transform.position = cast.point + cast.normal * (proj.radius + 0.015f);
                        proj.velX = proj.velZ = 0;
                        proj.velY = -1;
                        proj.deflected = true;
                        return;
                    }
                    proj.grounded = true;
                    proj.groundNormal = cast.normal;
                    proj.radius = MoveTrajectory::kScorchRadius;
                    proj.life = 3.0f;
                    transform.position = cast.point + cast.normal * 0.025f;
                    transform.scale *= 0.6f;
                    mRegistry->TryGetComponents<fg::ParticleEmitterComponent>(entity,
                        [](fg::ParticleEmitterComponent &trail) { trail.playing = false; });
                    return;
                }
                if(cast.hit && cast.entityId != 0)
                {
                    const auto hitEntity = static_cast<fr::Entity>(cast.entityId);
                    if(hitEntity != owner &&
                       mRegistry->HasComponent<PokemonVitals>(hitEntity) &&
                       PokemonCombat::IsHostile(*mRegistry, owner, hitEntity))
                    {
                        hit = hitEntity;
                    }
                }
            }

            if(proj.deflected)
            {
                return;
            }
            if(hit == fr::NullEntity)
            {
                float bestDist = proj.radius + 0.65f;
                for(const auto &[cand, pos] : candidates)
                {
                    if(cand == owner || !PokemonCombat::IsHostile(*mRegistry, owner, cand))
                    {
                        continue;
                    }
                    const glm::vec3 to = pos + glm::vec3 {0.0f, 0.55f, 0.0f} - newPos;
                    const float     d  = glm::length(to);
                    if(d < bestDist)
                    {
                        bestDist = d;
                        hit      = cand;
                    }
                }
            }

            if(hit == fr::NullEntity)
            {
                return;
            }

            // Scripted moves own their hit behaviour (see moves/MoveScript.hpp).
            // Leech Seed sticks + links here; its visuals tick in LeechSeedFxSystem.
            if(MoveScript *script = FindMoveScript(def->id))
            {
                const glm::vec3 hitPos = newPos;
                MoveHitCtx ctx {.registry  = *mRegistry,
                                .physics   = mPhysics,
                                .animation = mAnimation,
                                .caster    = owner,
                                .target    = hit,
                                .move      = *def,
                                .hitPos    = hitPos};
                script->OnProjectileHit(ctx);
            }
            else if(proj.kind == 1 || def->category == MoveCategory::Status)
            {
                PokemonCombat::ApplyLeechSeedLink(*mRegistry, owner, hit, *def);
                PokemonCombat::NoteAttacker(*mRegistry, owner, hit);
            }
            else
            {
                PokemonCombat::ApplyDamage(*mRegistry, mPhysics, mAnimation, owner, hit, *def,
                                           proj.damageScale, false, bubble ? &contact : nullptr);
            }

            if(coal)
            {
                // A direct hit spends the damage, but the coal still falls to the floor.
                proj.struck = static_cast<std::int64_t>(hit);
                proj.deflected = true;
                proj.velX = proj.velZ = 0;
                proj.velY = -1;
                return;
            }
            proj.consumed = true;
            toDestroy.push_back(entity);
        });

    for(const fr::Entity entity : moved)
    {
        fg::TransformUtil::MarkDirty(*mRegistry, entity);
    }

    for(const fr::Entity entity : toDestroy)
    {
        if(mRegistry->HasComponent<PokemonProjectile>(entity))
        {
            // Freyr cascades to the subtree; flushed at the end of the phase.
            mRegistry->DestroyEntity(entity);
        }
    }
}
