#pragma once

#include <string>

/// Per-entity clip names for the locomotion state machine (CharacterMovementSystem).
/// Without this component the entity uses the CharacterRed.glb defaults. With it, each
/// empty field falls back to `idle`, and to the Red default if `idle` is empty too.
/// `idleBreaker` is the exception: empty disables the idle fidget entirely.
struct LocomotionClips
{
    std::string idle;
    std::string walk;
    std::string run;
    std::string crouchIdle;
    std::string crouchWalk;
    std::string idleBreaker;
    std::string jumpStart;
    std::string jumpRise;
    std::string jumpApex;
    std::string jumpFall;
    std::string jumpLand;
};
