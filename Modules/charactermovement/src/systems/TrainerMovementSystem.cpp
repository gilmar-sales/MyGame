#include "systems/TrainerMovementSystem.hpp"

#include <string_view>

namespace
{
    /// Authored in the Editor (Animation → Masks) for CharacterRed.glb.
    constexpr std::string_view kThrowMask = "UpperBody";
    constexpr float            kThrowFade = 0.15f;
} // namespace

std::optional<CharacterMotorSystem::Command>
TrainerMovementSystem::CommandFor(fr::Entity entity, const fg::NameComponent &name,
                                  const Command &input)
{
    // Controlled Pokémon carry their own clips; the trainer never does.
    if(mRegistry->HasComponent<LocomotionClips>(entity))
    {
        return std::nullopt;
    }
    if(name.name == "Player")
    {
        return input;
    }
    // Renamed while a Pokémon is in control (PartyOps::kTrainerIdleName).
    if(name.name == "Red")
    {
        return Command {};
    }
    return std::nullopt;
}

void TrainerMovementSystem::ReadExtraInput(Command &command)
{
    command.crouch = mInput->IsDown("Crouch");
}

void TrainerMovementSystem::ShapeStep(fr::Entity, const CharacterControllerComponent &controller,
                                      Locomotion::Settings &, Locomotion::Input &in)
{
    if(controller.throwReleasing && Locomotion::HasLength(controller.throwFacing))
    {
        in.facing    = controller.throwFacing;
        in.hasFacing = true;
    }
}

void TrainerMovementSystem::StopOverlay()
{
    if(mThrowAnimator != fr::NullEntity && mAnimation)
    {
        mAnimation->StopLayer(mThrowAnimator, kThrowFade);
    }
    mThrowAnimator = fr::NullEntity;
    mThrowClip.clear();
}

void TrainerMovementSystem::UpdateOverlay(fr::Entity animator, const Frame &frame)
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
        StopOverlay();
    }
    if(!clip.empty() && clip != mThrowClip &&
       mAnimation->PlayLayer(animator, clip, kThrowMask, kThrowFade))
    {
        mThrowAnimator = animator;
        mThrowClip     = clip;
    }
}
