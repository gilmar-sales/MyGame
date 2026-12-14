#include "systems/CharacterMovementSystem.hpp"

#include "components/CharacterControllerComponent.hpp"

#include <Frigga/ECS/Components/AnimatorComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/RigidBodyComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <optional>
#include <cmath>
#include <string_view>
#include <vector>

namespace
{
    constexpr float kMoveSpeed     = 4.0f;
    constexpr float kRunSpeed      = 7.0f;
    constexpr float kCrouchSpeed   = 2.0f;
    constexpr float kJumpSpeed     = 5.0f;
    constexpr float kIdleThreshold = 0.15f;
    constexpr float kRunThreshold  = 5.0f;

    /// Vertical speed (m/s) inside which the jump reads as Apex.
    constexpr float kApexBand = 1.0f;
    /// Time the character stays "airborne" after pressing Jump, before physics lifts it.
    constexpr float kTakeoffGrace = 0.2f;
    /// Seconds standing idle before Idle_Breaker is rolled.
    constexpr float kIdleBreakerMin = 6.0f;
    constexpr float kIdleBreakerMax = 12.0f;
    /// Tolerance when deciding a one-shot clip has reached its last frame.
    constexpr float kFinishEpsilon = 0.02f;

    constexpr float kLocoFade = 0.15f;
    constexpr float kJumpFade = 0.05f;

    struct StateClip
    {
        std::string_view name;
        bool             loop;
    };

    /// Clip name in CharacterRed.glb and playback mode for each state.
    /// One-shots (loop = false) hold their last frame until the state machine leaves them.
    constexpr StateClip ClipFor(LocoState state)
    {
        switch(state)
        {
        case LocoState::Idle: return {"Idle", true};
        case LocoState::IdleBreaker: return {"Idle_Breaker", false};
        case LocoState::Walk: return {"Walk", true};
        case LocoState::Run: return {"Run", true};
        case LocoState::CrouchIdle: return {"Crouch_Idle", true};
        case LocoState::CrouchWalk: return {"Crouch_Walk", true};
        case LocoState::JumpStart: return {"Jump_Start", false};
        case LocoState::JumpRise: return {"Jump_Rise", false};
        case LocoState::JumpApex: return {"Jump_Apex", false};
        case LocoState::JumpFall: return {"Jump_Fall", true};
        case LocoState::JumpLand: return {"Jump_Land", false};
        }
        return {"Idle", true};
    }

    [[nodiscard]] constexpr bool IsAirState(LocoState state)
    {
        return state == LocoState::JumpStart || state == LocoState::JumpRise ||
               state == LocoState::JumpApex || state == LocoState::JumpFall;
    }

    /// Clip to play for @p state. Without an override this is the CharacterRed default; with
    /// one, an empty entry falls back to the override's idle, then to the Red default.
    /// Empty result means "do not change the animation".
    [[nodiscard]] std::string_view ResolveClipName(LocoState state, const LocomotionClips *clips)
    {
        const std::string_view fallback = ClipFor(state).name;
        if(clips == nullptr)
        {
            return fallback;
        }
        auto orIdle = [&](const std::string &value) -> std::string_view {
            if(!value.empty())
            {
                return value;
            }
            if(!clips->idle.empty())
            {
                return clips->idle;
            }
            return ClipFor(LocoState::Idle).name;
        };
        switch(state)
        {
        case LocoState::Idle:        return orIdle(clips->idle);
        case LocoState::IdleBreaker: return clips->idleBreaker; // empty: breaker disabled
        case LocoState::Walk:        return orIdle(clips->walk);
        case LocoState::Run:         return orIdle(clips->run);
        case LocoState::CrouchIdle:  return orIdle(clips->crouchIdle);
        case LocoState::CrouchWalk:  return orIdle(clips->crouchWalk);
        case LocoState::JumpStart:   return orIdle(clips->jumpStart);
        case LocoState::JumpRise:    return orIdle(clips->jumpRise);
        case LocoState::JumpApex:    return orIdle(clips->jumpApex);
        case LocoState::JumpFall:    return orIdle(clips->jumpFall);
        case LocoState::JumpLand:    return orIdle(clips->jumpLand);
        }
        return fallback;
    }

    [[nodiscard]] bool IdleBreakerEnabled(const LocomotionClips *clips)
    {
        return clips == nullptr || !clips->idleBreaker.empty();
    }
} // namespace

CharacterMovementSystem::CharacterMovementSystem(
    const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::Input> &input,
    const skr::Arc<fg::Physics> &physics, const skr::Arc<fg::AnimationController> &animation,
    const skr::Arc<fg::AssetRegistry> &assets)
    : fr::System(registry), mInput(input), mPhysics(physics), mAnimation(animation),
      mAssets(assets), mRng(std::random_device {}())
{
    // Seed the breaker timer so a fresh spawn does not play Idle_Breaker on frame one.
    mIdleTimer = RollIdleBreakerDelay();
}

fr::Entity CharacterMovementSystem::FindAnimator(fr::Entity player) const
{
    if(mRegistry->HasComponent<fg::AnimatorComponent>(player))
    {
        return player;
    }

    // Prefab instances may nest the Animator one or more levels down.
    const auto              rootChildren = mRegistry->Children(player);
    std::vector<fr::Entity> queue(rootChildren.begin(), rootChildren.end());

    for(std::size_t i = 0; i < queue.size(); ++i)
    {
        const fr::Entity node = queue[i];
        if(mRegistry->HasComponent<fg::AnimatorComponent>(node))
        {
            return node;
        }
        for(const auto child : mRegistry->Children(node))
        {
            queue.push_back(child);
        }
    }
    return fr::NullEntity;
}

float CharacterMovementSystem::ClipDuration(const std::string &modelSource,
                                            const std::string &clipName) const
{
    if(!mAssets)
    {
        return 0.0f;
    }
    const fg::ModelAsset *model = mAssets->FindModel(modelSource);
    if(model == nullptr)
    {
        return 0.0f;
    }
    for(const auto &clip : model->clips)
    {
        if(clip.name == clipName)
        {
            return clip.duration;
        }
    }
    return 0.0f;
}

float CharacterMovementSystem::RollIdleBreakerDelay()
{
    std::uniform_real_distribution<float> dist(kIdleBreakerMin, kIdleBreakerMax);
    return dist(mRng);
}

LocoState CharacterMovementSystem::PickGroundedState(const Frame &frame,
                                                     const LocomotionClips *clips) const
{
    if(frame.crouch)
    {
        return frame.moving ? LocoState::CrouchWalk : LocoState::CrouchIdle;
    }
    if(frame.moving)
    {
        return frame.planarSpeed >= kRunThreshold ? LocoState::Run : LocoState::Walk;
    }
    if(mState == LocoState::Idle && mIdleTimer <= 0.0f && IdleBreakerEnabled(clips))
    {
        return LocoState::IdleBreaker;
    }
    return LocoState::Idle;
}

void CharacterMovementSystem::EnterState(fr::Entity animator, LocoState next,
                                         const LocomotionClips *clips)
{
    const std::string_view name = ResolveClipName(next, clips);
    const bool             loop = ClipFor(next).loop;
    const float            fade = (next == LocoState::JumpStart || next == LocoState::JumpLand)
                                      ? kJumpFade
                                      : kLocoFade;

    mState = next;
    if(next == LocoState::Idle)
    {
        mIdleTimer = RollIdleBreakerDelay();
    }

    if(name.empty() || !mAnimation->CrossFade(animator, name, fade))
    {
        mCurrentClip.clear();
        return;
    }
    mAnimation->SetLoop(animator, loop);
    mCurrentClip = std::string(name);
}

void CharacterMovementSystem::UpdateAnimation(fr::Entity animator, const Frame &frame,
                                              float deltaTime, const LocomotionClips *clips)
{
    bool clipMismatch   = false;
    bool externalOneShot = false;
    bool finished       = false;

    mRegistry->TryGetComponents<fg::AnimatorComponent>(animator, [&](fg::AnimatorComponent &anim) {
        clipMismatch    = anim.clipName != mCurrentClip;
        // A one-shot we did not start (KO/faint from another system) owns the animator
        // until it hands it back. Our own one-shots match mCurrentClip and are not external.
        externalOneShot = !anim.loop && clipMismatch;
        if(!anim.loop)
        {
            const float duration = ClipDuration(anim.modelSource, anim.clipName);
            finished = duration <= 0.0f || anim.timeSec >= duration - kFinishEpsilon;
        }
    });

    if(externalOneShot)
    {
        mCurrentClip.clear();
        return;
    }

    if(mState == LocoState::Idle)
    {
        mIdleTimer -= deltaTime;
    }

    LocoState next = mState;
    if(frame.airborne)
    {
        const bool tookOff = !IsAirState(mState) && mJumpStartTimer > 0.0f;
        if(tookOff)
        {
            next = LocoState::JumpStart;
        }
        else if(mState == LocoState::JumpStart && !finished &&
                frame.verticalSpeed >= -kApexBand)
        {
            // Let the takeoff clip finish before showing rise/apex.
            next = LocoState::JumpStart;
        }
        else if(frame.verticalSpeed > kApexBand)
        {
            next = LocoState::JumpRise;
        }
        else if(frame.verticalSpeed < -kApexBand)
        {
            next = LocoState::JumpFall;
        }
        else
        {
            next = LocoState::JumpApex;
        }
    }
    else if(IsAirState(mState))
    {
        next = LocoState::JumpLand; // touchdown
    }
    else if(mState == LocoState::JumpLand)
    {
        next = finished ? PickGroundedState(frame, clips) : LocoState::JumpLand;
    }
    else if(mState == LocoState::IdleBreaker)
    {
        // Any movement or crouch cancels the breaker; otherwise let it finish.
        const bool interrupted = frame.moving || frame.crouch;
        next = (interrupted || finished) ? PickGroundedState(frame, clips) : LocoState::IdleBreaker;
    }
    else
    {
        next = PickGroundedState(frame, clips);
    }

    // Re-drive when the Animator was changed underneath us (e.g. combat swapped the clip).
    if(next != mState || clipMismatch)
    {
        EnterState(animator, next, clips);
    }

    float speed = 1.0f;
    switch(mState)
    {
    case LocoState::Walk: speed = frame.planarSpeed / kMoveSpeed; break;
    case LocoState::Run: speed = frame.planarSpeed / kRunSpeed; break;
    case LocoState::CrouchWalk: speed = frame.planarSpeed / kCrouchSpeed; break;
    default: break;
    }
    mAnimation->SetSpeed(animator, speed);
}

void CharacterMovementSystem::Update(float deltaTime)
{
    if(!mInput || !mPhysics)
    {
        return;
    }

    if(mJumpStartTimer > 0.0f)
    {
        mJumpStartTimer = std::max(0.0f, mJumpStartTimer - deltaTime);
    }

    const float horizontal = mInput->GetAxis("Horizontal");
    const float vertical   = mInput->GetAxis("Vertical");
    const bool  jump       = mInput->WasPressed("Jump");
    const bool  sprint     = mInput->IsDown("Sprint");
    // Ctrl + 1..6 selects a party member; that press must not also crouch the trainer. The
    // block lasts until Crouch is released.
    static constexpr const char *kPartySlots[] = {"PartySlot1", "PartySlot2", "PartySlot3",
                                                  "PartySlot4", "PartySlot5", "PartySlot6"};
    bool partyPressed = false;
    for(const char *slot : kPartySlots)
    {
        partyPressed = partyPressed || mInput->WasPressed(slot);
    }
    if(partyPressed && mInput->IsDown("ReleaseModifier"))
    {
        mCrouchBlockedByCombo = true;
    }
    if(!mInput->IsDown("Crouch"))
    {
        mCrouchBlockedByCombo = false;
    }
    const bool  crouch     = mInput->IsDown("Crouch") && !mCrouchBlockedByCombo;
    const float speed      = crouch ? kCrouchSpeed : (sprint ? kRunSpeed : kMoveSpeed);

    glm::quat cameraRotation {1.0f, 0.0f, 0.0f, 0.0f};
    bool      hasCamera = false;
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, fg::NameComponent &name, fg::TransformComponent &) {
            if(name.name != "Main Camera")
            {
                return;
            }
            cameraRotation = fg::TransformUtil::GetWorldPose(*mRegistry, entity).rotation;
            hasCamera      = true;
        });

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, fg::NameComponent &name, CharacterControllerComponent &controller,
            fg::RigidBodyComponent &) {
            if(name.name != "Player")
            {
                return;
            }

            if(controller.locomotionLocked)
            {
                // Combat / stun / KO own velocity — do not zero here or physics knockback dies.
                mCurrentClip.clear();
                mState         = LocoState::Idle;
                mJumpStartTimer = 0.0f;
                return;
            }

            glm::vec3 desired;
            if(hasCamera)
            {
                const glm::vec3 forward = cameraRotation * glm::vec3 {0.0f, 0.0f, -1.0f};
                glm::vec3       flatForward {forward.x, 0.0f, forward.z};
                if(glm::dot(flatForward, flatForward) < 1e-8f)
                {
                    desired = {horizontal, 0.0f, -vertical};
                }
                else
                {
                    flatForward = glm::normalize(flatForward);
                    const glm::vec3 right =
                        glm::normalize(glm::cross(flatForward, glm::vec3 {0.0f, 1.0f, 0.0f}));
                    desired = right * horizontal + flatForward * vertical;
                }
            }
            else
            {
                desired = {horizontal, 0.0f, -vertical};
            }

            const glm::vec3 planarInput {desired.x, 0.0f, desired.z};
            const float     planarLenSq = glm::dot(planarInput, planarInput);
            if(planarLenSq > 1e-8f)
            {
                desired = glm::normalize(planarInput) * speed;
            }
            else
            {
                desired = {};
            }

            const auto  ground      = mPhysics->GetCharacterGroundInfo(entity);
            const bool  grounded    = ground.grounded;
            const float planarSpeed =
                std::sqrt(desired.x * desired.x + desired.z * desired.z);
            const float verticalSpeed = mPhysics->GetCharacterVelocity(entity).y;

            // Only touch Y on jump — leave gravity / fall velocity to the Dynamic body.
            desired.y = verticalSpeed;
            const bool takeoff = jump && grounded && !IsAirState(mState);
            if(takeoff)
            {
                desired.y       = kJumpSpeed;
                mJumpStartTimer = kTakeoffGrace;
            }
            else if(grounded)
            {
                mJumpStartTimer = 0.0f;
            }

            const glm::vec3 planar {desired.x, 0.0f, desired.z};
            if(glm::dot(planar, planar) > 1e-6f)
            {
                // quatLookAt aims local -Z; Bulbasaur's mesh forward is +Z, so flip.
                const glm::vec3 dir = glm::normalize(-planar);
                mPhysics->SetCharacterFacing(
                    entity, glm::quatLookAt(dir, glm::vec3 {0.0f, 1.0f, 0.0f}));
            }

            mPhysics->MoveCharacter(entity, desired);

            const fr::Entity animator = FindAnimator(entity);
            if(animator == fr::NullEntity || !mAnimation)
            {
                return;
            }

            Frame frame;
            frame.airborne      = !grounded || mJumpStartTimer > 0.0f;
            frame.crouch        = crouch;
            frame.moving        = planarSpeed >= kIdleThreshold;
            frame.planarSpeed   = planarSpeed;
            frame.verticalSpeed = verticalSpeed;

            std::optional<LocomotionClips> clipOverride;
            mRegistry->TryGetComponents<LocomotionClips>(
                entity, [&](LocomotionClips &c) { clipOverride = c; });
            UpdateAnimation(animator, frame, deltaTime, clipOverride ? &*clipOverride : nullptr);
        });
}
