#include "systems/WildLocomotionSystem.hpp"

#include "Locomotion.hpp"
#include "components/PokemonComponents.hpp"

#include <Frigga/ECS/Components/RigidBodyComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>

#include <cmath>

WildLocomotionSystem::WildLocomotionSystem(const skr::Arc<fr::Registry> &registry,
                                           const skr::Arc<fg::Physics>  &physics)
    : fr::System(registry), mPhysics(physics)
{
}

void WildLocomotionSystem::Update(float deltaTime)
{
    if(!mPhysics || !(deltaTime > 0.0f))
    {
        return;
    }
    const Locomotion::Settings baseSettings {};

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, WildPokemonAI &ai, fg::RigidBodyComponent &rb,
            fg::TransformComponent &transform) {
            if(!ai.cmdActive || !rb.body.IsValid())
            {
                return;
            }

            const glm::vec3 meas = mPhysics->GetCharacterVelocity(entity);

            const Locomotion::Settings settings = Locomotion::Scale(
                baseSettings, {ai.profAccel, ai.profBrake, ai.profTurn});

            Locomotion::State st;
            st.yaw         = ai.locoYaw;
            st.velocity    = {ai.locoVelX, ai.locoVelZ};
            st.commanded   = st.velocity;
            st.turnSign    = ai.locoTurnSign;
            st.initialized = ai.locoInit;
            if(!ai.locoInit)
            {
                Locomotion::Reset(st, Locomotion::QuatToYaw(transform.rotation),
                                  {meas.x, meas.z});
            }

            Locomotion::Input in;
            in.hasMeasured = true;
            in.measured    = {meas.x, meas.z};
            if(ai.cmdHasVel)
            {
                in.intent = {ai.cmdVelX, ai.cmdVelZ};
            }
            if(ai.cmdHasFace)
            {
                in.hasFacing = true;
                in.facing    = {ai.cmdFaceX, ai.cmdFaceZ};
            }

            const bool                 wasInit = ai.locoInit;
            const Locomotion::Output   o       = Locomotion::Step(settings, st, in, deltaTime);
            const bool yawChanged = !wasInit || std::abs(o.yaw - ai.locoYaw) > 1e-4f;

            ai.locoInit     = true;
            ai.locoYaw      = st.yaw;
            ai.locoTurnSign = st.turnSign;
            ai.locoVelX     = st.velocity.x;
            ai.locoVelZ     = st.velocity.y;
            ai.locoCmdSpeed = std::sqrt(o.commanded.x * o.commanded.x +
                                        o.commanded.y * o.commanded.y);

            if(yawChanged)
            {
                const glm::vec2 f = Locomotion::Front(o.yaw);
                ai.faceDirX       = f.x;
                ai.faceDirZ       = f.y;
                mPhysics->SetCharacterFacing(entity, Locomotion::YawToQuat(o.yaw));
            }

            // Skip physics writes while fully stopped (idle wilds hit this every frame).
            const bool still = o.velocity.x * o.velocity.x + o.velocity.y * o.velocity.y < 1e-8f &&
                               meas.x * meas.x + meas.z * meas.z < 1e-8f;
            if(!still)
            {
                mPhysics->MoveCharacter(entity, {o.velocity.x, meas.y, o.velocity.y});
            }
        });
}
