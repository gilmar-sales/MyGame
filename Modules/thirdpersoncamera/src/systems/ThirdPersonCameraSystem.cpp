#include "systems/ThirdPersonCameraSystem.hpp"

#include "components/ThirdPersonCameraComponent.hpp"

#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>
#include <Frigga/Physics/Physics.hpp>
#include <Frigga/Physics/PhysicsTypes.hpp>
#include <Frigga/Scene/SceneSimulationState.hpp>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

ThirdPersonCameraSystem::ThirdPersonCameraSystem(const skr::Arc<fr::Registry> &registry,
                                                 const skr::Arc<fg::Input> &input,
                                                 const skr::Arc<fg::Physics> &physics,
                                                 const skr::Arc<fg::SceneSimulationState> &simulation)
    : fr::System(registry), mInput(input), mPhysics(physics), mSimulation(simulation)
{
}

void ThirdPersonCameraSystem::Update(float deltaTime)
{
    const bool toggle = mInput->WasPressed("ToggleCursorLock");
    bool blocked = false;
    mRegistry->CreateMutation()->Each(
        [this, deltaTime, &blocked](fr::Entity entity, fg::TransformComponent &, ThirdPersonCameraComponent &orbit) {
            blocked |= orbit.inputBlocked;
            if(!orbit.inputBlocked && !mInput->WasPressed("PartyWheel"))
            {
                orbit.yaw -= mInput->GetAxis(orbit.lookXAxis);
                orbit.pitch += mInput->GetAxis(orbit.lookYAxis);
                orbit.pitch = std::clamp(orbit.pitch, orbit.minPitch, orbit.maxPitch);
                orbit.distance -= mInput->GetAxis(orbit.zoomAxis);
                orbit.distance = std::clamp(orbit.distance, orbit.minDistance, orbit.maxDistance);
            }

            glm::vec3  targetPos    = fg::TransformUtil::GetWorldPose(*mRegistry, entity).position;
            fr::Entity targetEntity = fr::NullEntity;
            if(orbit.target.id != fr::NullEntity &&
               mRegistry->HasComponent<fg::TransformComponent>(orbit.target.id))
            {
                targetEntity = orbit.target.id;
                targetPos = fg::TransformUtil::GetWorldPose(*mRegistry, targetEntity).position;
            }

            // The mesh is drawn at the interpolated physics pose while the simulation runs, and
            // at the ECS pose when paused. Follow the same pose or the camera-to-target distance
            // changes with the frame's sub-tick phase, which reads as shake.
            if(targetEntity != fr::NullEntity && mPhysics && mSimulation && mSimulation->IsRunning())
            {
                glm::vec3 presented {};
                if(mPhysics->GetPresentedPosition(targetEntity, presented))
                {
                    targetPos = presented;
                }
            }

            const glm::vec3 pivot = targetPos + orbit.pivotOffset;
            const float yawRad    = glm::radians(orbit.yaw);
            const float pitchRad  = glm::radians(orbit.pitch);
            const float cosPitch  = std::cos(pitchRad);

            const glm::vec3 backward = glm::normalize(glm::vec3 {
                cosPitch * std::sin(yawRad), std::sin(pitchRad), cosPitch * std::cos(yawRad)});
            const glm::vec3 right {std::cos(yawRad), 0.0f, -std::sin(yawRad)};
            constexpr float transitionSeconds = 0.2f;
            const float step = deltaTime / transitionSeconds;
            orbit.aimBlend = std::clamp(orbit.aimBlend + (orbit.aiming ? step : -step), 0.f, 1.f);
            const float shoulder = glm::mix(orbit.shoulderRatio, orbit.aimShoulderRatio,
                                            glm::smoothstep(0.f, 1.f, orbit.aimBlend));

            // Sweep the full diagonal from the target, keeping aim independent of the shoulder.
            const glm::vec3 arm = backward + right * shoulder;
            const float armLength = glm::length(arm);
            const glm::vec3 offsetDir = arm / armLength;

            float cameraDistance = orbit.distance * armLength;
            if(orbit.collideWithWorld && mPhysics && cameraDistance > 1e-4f)
            {
                fg::QueryFilter filter {};
                if(targetEntity != fr::NullEntity)
                {
                    filter.ignoreEntity = static_cast<std::uint64_t>(targetEntity);
                }

                const float probeRadius = std::max(orbit.collisionRadius, 0.05f);
                const auto  hit =
                    mPhysics->SphereCast(pivot, offsetDir, probeRadius, cameraDistance, filter);
                if(hit.hit)
                {
                    constexpr float kSkin = 0.05f;
                    cameraDistance =
                        std::clamp(hit.distance - kSkin, std::min(kSkin, cameraDistance), cameraDistance);
                }
            }

            const glm::vec3 worldPos = pivot + offsetDir * cameraDistance;
            fg::TransformUtil::SetWorldPose(*mRegistry, entity, worldPos,
                                            glm::quatLookAt(-backward, {0.0f, 1.0f, 0.0f}));
        });
    if(toggle && !blocked) mInput->ToggleCursorLocked();
}
