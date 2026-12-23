#include "systems/MoveInputSystem.hpp"
#include "components/PokemonParty.hpp"
#include "ThirdPersonCameraComponent.hpp"

#include "components/MoveFxComponents.hpp"
#include "components/PokemonComponents.hpp"
#include "systems/PokemonCombatUtil.hpp"
#include "systems/PokemonMovesetUtil.hpp"

#include <Frigga/ECS/Components/CameraComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>

#include <algorithm>

MoveInputSystem::MoveInputSystem(const skr::Arc<fr::Registry> &registry,
                                 const skr::Arc<fg::Input> &input,
                                 const skr::Arc<fg::Physics> &physics)
    : fr::System(registry), mInput(input), mPhysics(physics)
{
}

void MoveInputSystem::Update(float deltaTime)
{
    // Scene-placed Pokémon may carry empty slots; they take the species defaults.
    mRegistry->CreateMutation()->Each([&](fr::Entity, PokemonIdentity &identity,
                                          PokemonMoveset &moves) {
        PokemonMovesets::FillEmpty(moves, identity.speciesId);
    });

    if(!mInput)
    {
        return;
    }

    mRegistry->CreateMutation()->Each([&](fr::Entity, PokemonMoveset &moves) {
        moves.cd0 = std::max(0.0f, moves.cd0 - deltaTime);
        moves.cd1 = std::max(0.0f, moves.cd1 - deltaTime);
        moves.cd2 = std::max(0.0f, moves.cd2 - deltaTime);
        moves.cd3 = std::max(0.0f, moves.cd3 - deltaTime);
    });

    // Sample edges at simulation rate, including during party selection.
    constexpr const char *actions[] = {"Move1", "Move2", "Move3", "Move4"};
    constexpr const char *triggers[] = {"Move1Trigger", nullptr, "Move3Trigger", nullptr};
    bool pressed[4];
    for(int slot = 0; slot < 4; ++slot)
    {
        // Separate thresholds keep trigger noise from releasing a charged move.
        const float trigger = triggers[slot] ? mInput->GetAxis(triggers[slot]) : 0.f;
        const bool down = mInput->IsDown(actions[slot]) || trigger >= (mHeld[slot] ? 0.2f : 0.4f);
        pressed[slot] = down && !mHeld[slot];
        mHeld[slot] = down;
    }
    bool launching = false, targeting = false;
    mRegistry->CreateMutation()->Each([&](fr::Entity, PokemonParty &party) {
        launching = party.launch.busy();
        targeting = party.launch.aiming();
    });

    // The cancel button also maps to move 4. Consume its edge when leaving aim.
    const bool blockMoves = launching || mWasLaunching;
    mWasLaunching = launching;
    fra::Vec3 aim {};
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, fg::CameraComponent &camera, fg::TransformComponent &) {
            if(camera.primary)
            {
                const auto rotation = fg::TransformUtil::GetWorldPose(*mRegistry, entity).rotation;
                aim = rotation * fra::Vec3 {0, 0, -1};
                aim.y = 0.0f;
            }
        });

    fr::Entity player = fr::NullEntity;
    bool shoulder = false;
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, fg::NameComponent &name, PokemonVitals &vitals,
            PokemonMoveset &moves, PokemonCombatState &combat, fg::TransformComponent &) {
            int &slot = combat.aimSlot;
            const bool controlled = name.name == "Player" && !vitals.knockedOut;
            if(controlled)
            {
                player = entity;
                shoulder = combat.phase != PokemonCombat::kPhaseIdle || combat.busyTimer > 0.f;
            }
            if(!controlled || blockMoves)
            {
                combat.aimCharge = 0.f;
                slot = -1;
                return;
            }

            auto ready = [&](int index) {
                return PokemonCombat::CheckMove(*mRegistry, entity, vitals, moves, combat, index)
                       == PokemonCombat::MoveReject::None;
            };
            if(slot >= 0 && !ready(slot))
            {
                combat.aimCharge = 0.f;
                slot = -1;
            }
            if(slot < 0)
            {
                for(int i = 0; i < 4; ++i)
                {
                    if(pressed[i] && ready(i))
                    {
                        slot = i;
                        break;
                    }
                }
            }
            if(slot < 0)
            {
                return;
            }

            if(mHeld[slot])
            {
                shoulder = true;
                // Count the intervals after the first sample. Full charge never auto-casts.
                if(!pressed[slot])
                    combat.aimCharge = MoveCharge::Advance(combat.aimCharge, deltaTime);
                return;
            }
            const auto direction = fra::Dot(aim, aim) > 1e-6f ? fra::Normalize(aim)
                : PokemonCombat::ForwardFlat(fg::TransformUtil::GetWorldPose(*mRegistry, entity).rotation);
            shoulder = PokemonCombat::TryStartMove(*mRegistry, entity, vitals, moves, combat,
                                                   slot, direction, combat.aimCharge);
            if(shoulder && mPhysics)
            {
                mPhysics->SetCharacterFacing(entity, fra::LookRotation(-direction, fra::Vec3 {0, 1, 0}));
            }
            combat.aimCharge = 0.f;
            slot = -1;
        });

    // Beams and live projectiles can outlast recovery. Ignore lingering status FX and spent coals.
    if(player != fr::NullEntity && !shoulder)
    {
        const auto owner = static_cast<std::int64_t>(player);
        mRegistry->CreateMutation()->Each([&](fr::Entity, PokemonProjectile &shot) {
            if(shot.owner == owner && !shot.consumed && !shot.grounded && !shot.deflected && shot.life > 0.f)
                shoulder = true;
        });
        mRegistry->CreateMutation()->Each([&](fr::Entity, MoveFxInstance &fx) {
            if(fx.owner == owner && fx.age < fx.duration &&
               (fx.kind == MoveFxKind::WaterBeam || fx.kind == MoveFxKind::FlameBeam ||
                fx.kind == MoveFxKind::SolarBeam || fx.kind == MoveFxKind::VineWhip))
                shoulder = true;
        });
    }

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity, ThirdPersonCameraComponent &camera) {
            camera.aiming = targeting || (shoulder && camera.target.id == player);
        });
}
