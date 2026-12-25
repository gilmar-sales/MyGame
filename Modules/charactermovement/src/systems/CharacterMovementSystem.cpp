#include "systems/CharacterMovementSystem.hpp"

#include "components/CharacterControllerComponent.hpp"
#include "components/Locomotion.hpp"
#include "components/LocomotionAnim.hpp"
#include "components/LocomotionSpeeds.hpp"
#include "components/LocomotionTuning.hpp"

#include <Frigga/ECS/Components/AnimatorComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/RigidBodyComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <optional>
#include <cmath>
#include <string_view>
#include <vector>

namespace
{
    constexpr float kJumpSpeed     = 5.0f;
    /// Hysteresis: separate enter/exit thresholds so Idle<->Walk<->Run do not flicker while
    /// accelerating or braking.
    constexpr float kMoveEnter = 0.30f;
    constexpr float kMoveExit  = 0.15f;
    /// A one-frame displacement above this (units, beyond what speed allows) is a teleport.
    constexpr float kTeleportDistance = 2.0f;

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

    /// Authored in the Editor (Animation → Masks) for CharacterRed.glb.
    constexpr std::string_view kThrowMask = "UpperBody";
    constexpr float kThrowFade            = 0.15f;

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
        // CharacterRed.glb has no transition clips; they come from LocomotionClips only.
        case LocoState::TurnLeft:
        case LocoState::TurnRight:
        case LocoState::StartWalk:
        case LocoState::StartRun:
        case LocoState::StopWalk:
        case LocoState::StopRun: return {"", false};
        }
        return {"Idle", true};
    }

    [[nodiscard]] constexpr bool IsAirState(LocoState state)
    {
        return state == LocoState::JumpStart || state == LocoState::JumpRise ||
               state == LocoState::JumpApex || state == LocoState::JumpFall;
    }

    [[nodiscard]] constexpr bool IsTransitionState(LocoState state)
    {
        return state >= LocoState::TurnLeft && state <= LocoState::StopRun;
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
        // Optional: empty means "not available", never an idle fallback.
        case LocoState::TurnLeft:    return clips->invertTurn ? clips->turnRight : clips->turnLeft;
        case LocoState::TurnRight:   return clips->invertTurn ? clips->turnLeft : clips->turnRight;
        case LocoState::StartWalk:   return clips->startWalk;
        case LocoState::StartRun:    return clips->startRun;
        case LocoState::StopWalk:    return clips->stopWalk;
        case LocoState::StopRun:     return clips->stopRun;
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

bool CharacterMovementSystem::TransitionAvailable(LocoState state,
                                                  const LocomotionClips *clips) const
{
    if(clips == nullptr)
    {
        return false;
    }
    const std::string_view name = ResolveClipName(state, clips);
    if(name.empty())
    {
        return false;
    }
    return std::find(mFailedClips.begin(), mFailedClips.end(), name) == mFailedClips.end();
}

void CharacterMovementSystem::ResetAnimationState()
{
    StopThrowLayer();
    mCurrentClip.clear();
    mState        = LocoState::Idle;
    mJumpStartTimer = 0.0f;
    mIntentTime   = 0.0f;
    mNoIntentTime = 0.0f;
    mFailedClips.clear();
    mIdleTimer    = RollIdleBreakerDelay();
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
        const bool atRest = mState == LocoState::Idle || mState == LocoState::IdleBreaker ||
                            mState == LocoState::TurnLeft || mState == LocoState::TurnRight;
        if(atRest && frame.intentTime >= LocomotionAnim::kStartIntentSeconds)
        {
            const LocoState start = frame.running ? LocoState::StartRun : LocoState::StartWalk;
            if(TransitionAvailable(start, clips))
            {
                return start;
            }
        }
        // Command released while still carrying speed: play the stop, not on every short
        // direction change (the release must last).
        if((mState == LocoState::Walk || mState == LocoState::Run) && !frame.hasIntent &&
           frame.noIntentTime >= LocomotionAnim::kStopReleaseSeconds)
        {
            const LocoState stop =
                mState == LocoState::Run ? LocoState::StopRun : LocoState::StopWalk;
            if(TransitionAvailable(stop, clips))
            {
                return stop;
            }
        }
        return frame.running ? LocoState::Run : LocoState::Walk;
    }
    if(frame.turnSide != 0)
    {
        return frame.turnSide > 0 ? LocoState::TurnLeft : LocoState::TurnRight;
    }
    if(mState == LocoState::Idle && mIdleTimer <= 0.0f && IdleBreakerEnabled(clips))
    {
        return LocoState::IdleBreaker;
    }
    return LocoState::Idle;
}

LocoState CharacterMovementSystem::ContinueTransition(const Frame &frame, bool finished,
                                                      const LocomotionClips *clips) const
{
    if(frame.crouch)
    {
        return PickGroundedState(frame, clips);
    }
    switch(mState)
    {
    case LocoState::TurnLeft:
    case LocoState::TurnRight:
    {
        // Leaves when the body is aligned (turnSide drops to 0), starts moving, or the clip ends.
        if(frame.moving || finished || frame.turnSide == 0)
        {
            Frame f = frame;
            f.turnSide = 0; // never chain straight into another turn clip
            return PickGroundedState(f, clips);
        }
        return mState;
    }
    case LocoState::StartWalk:
    case LocoState::StartRun:
    {
        if(!frame.moving)
        {
            return PickGroundedState(frame, clips);
        }
        const float ref = mState == LocoState::StartRun ? kPokemonSpeeds.run : kPokemonSpeeds.walk;
        const bool  atRhythm = frame.planarSpeed >= ref * 0.85f;
        if(finished || atRhythm)
        {
            return frame.running ? LocoState::Run : LocoState::Walk;
        }
        return mState;
    }
    case LocoState::StopWalk:
    case LocoState::StopRun:
    {
        // New input interrupts; otherwise run until the clip ends or the body has stopped.
        if((frame.hasIntent && frame.moving) || finished || !frame.moving)
        {
            return PickGroundedState(frame, clips);
        }
        return mState;
    }
    default: return PickGroundedState(frame, clips);
    }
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
        if(IsTransitionState(next))
        {
            // Optional clip missing or refused: remember it and take the plain cycle in the
            // same step, so the next frame does not retry.
            if(!name.empty())
            {
                mFailedClips.emplace_back(name);
            }
            const LocoState fallback =
                (next == LocoState::StartRun || next == LocoState::StopRun)    ? LocoState::Run
                : (next == LocoState::StartWalk || next == LocoState::StopWalk) ? LocoState::Walk
                                                                                : LocoState::Idle;
            EnterState(animator, fallback, clips);
        }
        return;
    }
    mAnimation->SetLoop(animator, loop);
    mCurrentClip = std::string(name);
}

void CharacterMovementSystem::StopThrowLayer()
{
    if(mThrowAnimator != fr::NullEntity && mAnimation)
    {
        mAnimation->StopLayer(mThrowAnimator, kThrowFade);
    }
    mThrowAnimator = fr::NullEntity;
    mThrowClip.clear();
}

void CharacterMovementSystem::UpdateThrowLayer(fr::Entity animator, const Frame &frame)
{
    std::string_view clip;
    if(frame.throwAiming)
    {
        clip = frame.crouch ? "Throw_Aim_Crouch" : "Throw_Aim";
    }
    else if(frame.throwReleasing)
    {
        // The release continues the pose it started from, even if crouch changes midway.
        clip = mThrowClip.ends_with("_Crouch") ? "Throw_Release_Crouch" : "Throw_Release";
    }

    if(clip.empty() || (mThrowAnimator != fr::NullEntity && mThrowAnimator != animator))
    {
        StopThrowLayer();
    }
    if(!clip.empty() && clip != mThrowClip &&
       mAnimation->PlayLayer(animator, clip, kThrowMask, kThrowFade))
    {
        mThrowAnimator = animator;
        mThrowClip     = clip;
    }
}

void CharacterMovementSystem::UpdateAnimation(fr::Entity animator, const Frame &input,
                                              float deltaTime, const LocomotionClips *clips)
{
    Frame frame = input;
    {
        // Turn in place: only from rest on the ground, nearly stopped, with the clip available.
        const int  active = mState == LocoState::TurnLeft ? 1 : (mState == LocoState::TurnRight ? -1 : 0);
        const bool rest   = mState == LocoState::Idle || mState == LocoState::IdleBreaker ||
                            active != 0;
        const bool eligible = rest && !frame.airborne && !frame.crouch && !frame.moving;
        int side = LocomotionAnim::TurnSide(active, frame.turnError, eligible);
        if(side != 0 && !TransitionAvailable(side > 0 ? LocoState::TurnLeft : LocoState::TurnRight,
                                             clips))
        {
            side = 0;
        }
        frame.turnSide = side;
    }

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
        StopThrowLayer();
        mCurrentClip.clear();
        return;
    }

    UpdateThrowLayer(animator, frame);
    const bool throwing = frame.throwAiming || frame.throwReleasing;

    if(mState == LocoState::Idle && !throwing)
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
        // Any movement, crouch or throw cancels the breaker; otherwise let it finish.
        const bool interrupted = throwing || frame.moving || frame.crouch || frame.turnSide != 0;
        next = (interrupted || finished) ? PickGroundedState(frame, clips) : LocoState::IdleBreaker;
    }
    else if(IsTransitionState(mState))
    {
        next = ContinueTransition(frame, finished, clips);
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

    // Stride sync: only the cycles follow speed (clamped, see LocomotionAnim); every other
    // state (attack, jump, rest, KO, transitions) plays at the authored rate.
    const LocomotionSpeeds &speeds = clips ? kPokemonSpeeds : kTrainerSpeeds;
    float speed = 1.0f;
    switch(mState)
    {
    case LocoState::Walk: speed = LocomotionAnim::PlaybackRate(frame.planarSpeed, speeds.walkClip,
                                             LocomotionAnim::kMinRate, speeds.maxRate); break;
    case LocoState::Run: speed = LocomotionAnim::PlaybackRate(frame.planarSpeed, speeds.runClip,
                                             LocomotionAnim::kMinRate, speeds.maxRate); break;
    case LocoState::CrouchWalk:
        speed = LocomotionAnim::PlaybackRate(frame.planarSpeed, speeds.crouchClip,
                                             LocomotionAnim::kMinRate, speeds.maxRate);
        break;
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

    const bool crouch = mInput->IsDown("Crouch");
    // Sample once per press even when several simulation ticks share a frame.
    const bool sprintButton = mInput->IsDown("SprintToggle");
    const bool sprintHeld = mInput->IsDown("Sprint");
    const bool togglePressed = sprintButton && !mSprintButtonHeld;
    const bool sprintPressed = (sprintHeld && !mSprintHeld) || togglePressed;
    mSprintHeld = sprintHeld;
    if(crouch || (horizontal == 0.f && vertical == 0.f))
        mSprintToggled = false;
    else if(togglePressed)
        mSprintToggled = !mSprintToggled;
    mSprintButtonHeld = sprintButton;
    const bool sprint = sprintHeld || mSprintToggled;

    fra::Quat cameraRotation {0.0f, 0.0f, 0.0f, 1.0f};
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
                ResetAnimationState();
                mLoco.initialized = false; // re-seed from the real pose when control returns
                mMoving = mRunning = false;
                return;
            }

            fra::Vec3 desired;
            if(hasCamera)
            {
                const fra::Vec3 forward = cameraRotation * fra::Vec3 {0.0f, 0.0f, -1.0f};
                fra::Vec3       flatForward {forward.x, 0.0f, forward.z};
                if(fra::Dot(flatForward, flatForward) < 1e-8f)
                {
                    desired = {horizontal, 0.0f, -vertical};
                }
                else
                {
                    flatForward = fra::Normalize(flatForward);
                    const fra::Vec3 right =
                        fra::Normalize(fra::Cross(flatForward, fra::Vec3 {0.0f, 1.0f, 0.0f}));
                    desired = right * horizontal + flatForward * vertical;
                }
            }
            else
            {
                desired = {horizontal, 0.0f, -vertical};
            }

            const fra::Vec3 planarInput {desired.x, 0.0f, desired.z};
            const float     planarLenSq = fra::Dot(planarInput, planarInput);
            fra::Vec2       intent {0.0f};
            if(planarLenSq > 1e-8f)
            {
                const fra::Vec3 n = fra::Normalize(planarInput);
                intent            = {n.x, n.z};
            }

            std::optional<LocomotionClips> clipOverride;
            mRegistry->TryGetComponents<LocomotionClips>(
                entity, [&](LocomotionClips &c) { clipOverride = c; });
            const LocomotionSpeeds &speeds = clipOverride ? kPokemonSpeeds : kTrainerSpeeds;

            const auto  ground      = mPhysics->GetCharacterGroundInfo(entity);
            // Wild and party Pokémon both use character bodies. Match the actual
            // support so brushing a character beside the player leaves walking intact.
            bool onCharacter = false;
            if(ground.groundBody.IsValid() && ground.normal.y > 0.0f)
            {
                mRegistry->CreateMutation()->Each(
                    [&](fr::Entity other, CharacterControllerComponent &, fg::RigidBodyComponent &rb) {
                        if(other != entity && rb.body.id == ground.groundBody.id)
                            onCharacter = true;
                    });
            }
            const bool grounded = ground.grounded && !onCharacter;
            const fra::Vec3 measured = mPhysics->GetCharacterVelocity(entity);
            const float verticalSpeed = measured.y;

            // Seed from the real pose on spawn, control switch, teleport or after a lock.
            const auto  pose = fg::TransformUtil::GetWorldPose(*mRegistry, entity);
            const fra::Vec2 posXZ {pose.position.x, pose.position.z};
            const bool  teleported =
                mLoco.initialized && entity == mLocoEntity &&
                fra::Length(posXZ - mLastPosXZ) >
                    kTeleportDistance + speeds.run * deltaTime * 2.0f;
            if(!mLoco.initialized || entity != mLocoEntity || teleported)
            {
                Locomotion::Reset(mLoco, Locomotion::QuatToYaw(pose.rotation));
                // New model / control owner: no timers, clip names or failures carry over.
                ResetAnimationState();
                mDash = {};
                mLocoEntity = entity;
                mMoving = mRunning = false;
            }
            mLastPosXZ = posXZ;

            // Only touch Y on jump — leave gravity / fall velocity to the Dynamic body.
            float desiredY = verticalSpeed;
            const bool takeoff = jump && grounded && !IsAirState(mState);
            if(takeoff)
            {
                desiredY        = kJumpSpeed;
                mJumpStartTimer = kTakeoffGrace;
            }
            else if(grounded)
            {
                mJumpStartTimer = 0.0f;
            }

            Locomotion::Input in;
            in.mode        = (!grounded || mJumpStartTimer > 0.0f) ? Locomotion::Mode::Air
                             : crouch                               ? Locomotion::Mode::Crouch
                                                                    : Locomotion::Mode::Ground;
            auto &budget = controller.movementStamina;
            const float dashFraction = mDash.Step(sprintPressed, in.mode, intent, deltaTime, budget);
            const bool running = sprint && !crouch && !budget.dashing && Locomotion::HasLength(intent)
                                 && budget.Sprint(deltaTime);
            intent *= crouch ? speeds.crouch : (running ? speeds.run : speeds.walk);
            in.intent      = intent;
            if(controller.throwReleasing && Locomotion::HasLength(controller.throwFacing))
            {
                in.facing = controller.throwFacing;
                in.hasFacing = true;
                // Match the release pose immediately, including throws behind the player.
                mLoco.yaw = Locomotion::YawOf(in.facing);
            }
            in.hasMeasured = true;
            in.measured    = {measured.x, measured.z};
            // Species profile (physical limits only); resolved at control switch, not from JSON.
            Locomotion::Profile profile {};
            mRegistry->TryGetComponents<LocomotionTuning>(
                entity, [&](LocomotionTuning &t) { profile = t.Profile(); });
            Locomotion::Settings settings = Locomotion::Scale(mLocomotion, profile);
            settings.walkSpeed = speeds.walk; // turn rate is interpolated between these
            settings.runSpeed  = speeds.run;
            const float yawBefore = mLoco.yaw;
            const Locomotion::Output step = Locomotion::Step(settings, mLoco, in, deltaTime);
            const bool hasIntent  = Locomotion::HasLength(intent);
            // Heading error from the yaw before this step, so a fast physical turn still shows
            // its full size on the first frame.
            const float turnError =
                hasIntent ? Locomotion::SignedAngle(yawBefore, Locomotion::YawOf(intent),
                                                    mLoco.turnSign)
                          : 0.0f;
            mIntentTime   = hasIntent ? mIntentTime + deltaTime : 0.0f;
            mNoIntentTime = hasIntent ? 0.0f : mNoIntentTime + deltaTime;

            fra::Vec2 velocity = step.velocity * (1.f - dashFraction) +
                                 mDash.direction * (Locomotion::SprintDash::speed * dashFraction);
            if(onCharacter && verticalSpeed <= ground.velocity.y)
            {
                velocity = Locomotion::SlideOffCharacter(
                    velocity, {ground.velocity.x, ground.velocity.z},
                    {ground.normal.x, ground.normal.z}, step.yaw);
            }
            const fra::Vec3 desired3 {velocity.x, desiredY, velocity.y};
            const float     planarSpeed = fra::Length(velocity);

            // Face only while there is input or the body is still turning (keeps last facing).
            if(in.hasFacing || Locomotion::HasLength(intent) || step.turning)
            {
                // Only turn when the heading changes; pose.rotation is the last facing we set.
                const fra::Quat facing = Locomotion::YawToQuat(step.yaw);
                if(std::abs(fra::Dot(pose.rotation, facing)) < 1.0f - 1e-6f)
                {
                    mPhysics->SetCharacterFacing(entity, facing);
                }
            }

            mPhysics->MoveCharacter(entity, desired3);

            const fr::Entity animator = FindAnimator(entity);
            if(animator == fr::NullEntity || !mAnimation)
            {
                return;
            }

            Frame frame;
            frame.airborne      = !grounded || mJumpStartTimer > 0.0f;
            frame.crouch        = crouch;
            frame.throwAiming   = controller.throwAiming;
            frame.throwReleasing = controller.throwReleasing;
            mMoving  = planarSpeed >= (mMoving ? kMoveExit : kMoveEnter);
            mRunning = planarSpeed >= (mRunning ? speeds.runExit : speeds.runEnter);
            frame.moving        = mMoving;
            frame.running       = mRunning;
            frame.planarSpeed   = planarSpeed;
            frame.verticalSpeed = verticalSpeed;
            frame.hasIntent     = hasIntent;
            frame.intentTime    = mIntentTime;
            frame.noIntentTime  = mNoIntentTime;
            frame.turnError     = turnError;

            UpdateAnimation(animator, frame, deltaTime, clipOverride ? &*clipOverride : nullptr);
        });
}
