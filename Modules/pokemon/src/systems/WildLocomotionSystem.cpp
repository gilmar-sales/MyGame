#include "systems/WildLocomotionSystem.hpp"

#include "Locomotion.hpp"
#include "LocomotionAnim.hpp"
#include "components/PokemonComponents.hpp"

#include <Frigga/ECS/Components/AnimatorComponent.hpp>
#include <Frigga/ECS/Components/RigidBodyComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>

#include <cmath>

WildLocomotionSystem::WildLocomotionSystem(const skr::Arc<fr::Registry> &registry,
                                           const skr::Arc<fg::Physics>  &physics,
                                           const skr::Arc<fg::AnimationController> &animation)
    : fr::System(registry), mPhysics(physics), mAnimation(animation)
{
}

namespace
{
    /// Stride sync for the wild's walk/run cycle: playback rate = speed / reference, clamped.
    /// Any other clip (attack, alert, KO...) and any clip the AI did not start as a cycle plays
    /// at the authored rate; a rate we set earlier is restored the frame the clip changes.
    void SyncPlaybackRate(fr::Registry &registry, fg::AnimationController &animation,
                          WildPokemonAI &ai)
    {
        if(ai.animatorEntity < 0 || (!(ai.locoRefSpeed > 0.0f) && !ai.locoRateOn))
        {
            return;
        }
        const auto animator = static_cast<fr::Entity>(ai.animatorEntity);
        if(!registry.HasComponent<fg::AnimatorComponent>(animator))
        {
            return;
        }
        bool  sameClip = false;
        float current  = 1.0f;
        registry.TryGetComponents<fg::AnimatorComponent>(animator, [&](fg::AnimatorComponent &a) {
            sameClip = a.clipName == ai.locoClip;
            current  = a.speed;
        });
        float rate = 1.0f;
        if(sameClip && ai.locoRefSpeed > 0.0f)
        {
            rate = LocomotionAnim::PlaybackRate(std::sqrt(ai.locoVelX * ai.locoVelX +
                                                          ai.locoVelZ * ai.locoVelZ),
                                                ai.locoRefSpeed);
        }
        if(std::abs(current - rate) > 0.01f)
        {
            animation.SetSpeed(animator, rate);
        }
        ai.locoRateOn = std::abs(rate - 1.0f) > 0.01f;
    }
} // namespace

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
            if(mAnimation)
            {
                SyncPlaybackRate(*mRegistry, *mAnimation, ai);
            }
            if(!ai.cmdActive || !rb.body.IsValid())
            {
                return;
            }

            const fra::Vec3 meas = mPhysics->GetCharacterVelocity(entity);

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
                const fra::Vec2 f = Locomotion::Front(o.yaw);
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
