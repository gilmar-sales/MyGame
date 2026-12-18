#include "CharacterControllerComponent.hpp"
#include "systems/Inventory.hpp"
#include "ThirdPersonCameraComponent.hpp"
#include <Frigga/ECS/Components/CameraComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>
#include "systems/ReleasePokemonSystem.hpp"
#include "systems/BallAnimation.hpp"
#include "systems/WildPhysicsUtil.hpp"
#include "components/PokemonParty.hpp"
#include "components/TrainerComponents.hpp"
#include "data/PokemonCatalog.hpp"
#include "systems/PokemonPartyOps.hpp"

#include <Frigga/ECS/Components/MaterialComponent.hpp>
#include <Frigga/ECS/Components/MeshComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>

#include <Frigga/ECS/Components/AnimatorComponent.hpp>
#include <Frigga/Scene/Prefab.hpp>
#include <Freya/Asset/Pose.hpp>
#include <cstdio>
#include <string>
namespace
{
    // Red's animator is on the trainer, but the skinned body carries the model scale.
    bool SamplePalm(fr::Registry &registry, fg::AssetRegistry &assets, fg::AnimationController *animation,
                    fr::Entity trainer, glm::vec3 &point, float &releaseTime)
    {
        fr::Entity body = fr::NullEntity;
        for(auto child : registry.Children(trainer))
            registry.TryGetComponents<fg::NameComponent>(child, [&](fg::NameComponent &name) {
                if(name.name == "Red Body") body = child;
            });
        if(body == fr::NullEntity) return false;
        bool found = false;
        registry.TryGetComponents<fg::AnimatorComponent>(trainer, [&](fg::AnimatorComponent &anim) {
            if(anim.clipName == "Throw_Release" || anim.clipName == "Throw_Release_Crouch")
                releaseTime = anim.timeSec;
            const auto *model = assets.FindModel(anim.modelSource);
            if(!model) return;
            const auto &skeleton = model->skeleton;
            const auto hand = std::find(skeleton.names.begin(), skeleton.names.end(), "Hand.R");
            if(hand == skeleton.names.end()) return;
            const auto findClip = [&](const std::string &name) {
                return std::ranges::find(model->clips, name, &fra::AnimationClip::name);
            };
            const auto clip = findClip(anim.clipName);
            if(clip == model->clips.end()) return;
            auto pose = fra::SampleClip(skeleton, *clip, anim.timeSec, anim.loop);
            const auto *runtime = animation ? animation->TryGetRuntime(trainer) : nullptr;
            if(runtime && runtime->crossFading && runtime->crossFadeDuration > 0.f)
            {
                const auto from = findClip(runtime->fromClip);
                if(from != model->clips.end())
                {
                    const auto previous = fra::SampleClip(skeleton, *from, runtime->fromTimeSec, false);
                    pose = fra::BlendLocalPoses(previous, pose,
                        std::clamp(runtime->crossFadeElapsed / runtime->crossFadeDuration, 0.f, 1.f));
                }
            }
            const auto joints = fra::LocalToGlobal(skeleton, pose);
            const auto wrist = fg::TransformUtil::GetWorldMatrix(registry, body) *
                               joints[hand - skeleton.names.begin()];
            // Centre between the thumb and curled middle finger in Hand.R space.
            point = glm::vec3(wrist * glm::vec4(-.004f, .046f, -.028f, 1.f));
            found = true;
        });
        return found;
    }

    bool LandingClear(fg::Physics &physics, glm::vec3 point)
    {
        // Probe the character volume above the floor, including on the frame of arrival.
        return physics.OverlapSphere(point + glm::vec3(0, .75f, 0), .45f).empty();
    }

    bool AimAtWild(fr::Registry &registry, fr::Entity entity, PartyThrow &shot)
    {
        if(!registry.HasComponent<WildPokemonAI>(entity) || !registry.IsEnabled(entity)) return false;
        int level = 10;
        bool stunned = false;
        float bonus = 1.f;
        registry.TryGetComponents<PokemonIdentity>(entity, [&](PokemonIdentity &id) { level = int(id.level); });
        registry.TryGetComponents<PokemonStatus>(entity, [&](PokemonStatus &status) {
            stunned = status.stunTimer > 0.f;
        });
        registry.TryGetComponents<PokemonEffects>(entity, [&](PokemonEffects &fx) {
            bonus = Bag::StatusBonus(fx, stunned);
        });
        shot.landing = fg::TransformUtil::GetWorldPose(registry, entity).position + glm::vec3(0, .5f, 0);
        shot.valid = false;
        registry.TryGetComponents<PokemonVitals>(entity, [&](PokemonVitals &v) {
            shot.capture.chance = Bag::CatchChance(shot.ball.id, v.hp, v.maxHp, level, bonus);
            shot.valid = !v.knockedOut && shot.capture.chance > 0.f;
        });
        shot.wildTarget = shot.valid;
        return true;
    }

    void BeginCapture(const PartyServices &svc, PokemonParty &party, fr::Entity target)
    {
        auto &shot = party.launch;
        const bool wild = target != fr::NullEntity && AimAtWild(svc.registry, target, shot);
        if(!wild || !shot.valid)
        {
            party.notice = wild ? "Pokémon desmaiado." : "A bola não acertou um Pokémon ativo.";
            party.noticeTimer = 2.f;
            shot = {};
            return;
        }
        shot.captureTarget = svc.registry.HandleOf(target);
        shot.phase = PartyThrow::Phase::Resolving;
        shot.progress = 1.f;
        shot.landing.y -= .39f;
        svc.registry.TryGetComponents<fg::TransformComponent>(target, [&](fg::TransformComponent &t) {
            shot.targetScale = t.scale;
        });
        // Reserve the same wild until the last check. No combat or AI while inside.
        svc.registry.SetEnabled(target, false);
        svc.physics->DestroyBody(target);
        svc.registry.ExecuteTasks();
    }

    void ResolveCapture(const PartyServices &svc, PokemonParty &party, float dt, std::mt19937 &random)
    {
        auto &shot = party.launch;
        const auto target = svc.registry.Resolve(shot.captureTarget);
        if(!target)
        {
            party.notice = "O Pokémon não está mais em campo.";
            party.noticeTimer = 2.f;
            shot = {};
            return;
        }
        auto &seq = shot.capture;
        // Restore the hidden wild even if control changes during the shake animation.
        const bool cancelled = !party.trainerControlled();
        if(!cancelled) seq.advance(dt, [&] { return std::uniform_real_distribution<float>{}(random); });
        const bool finished = cancelled || seq.stage == CaptureSequence::Stage::Finished;
        bool eligible = false;
        svc.registry.TryGetComponents<PokemonVitals>(*target, [&](PokemonVitals &v) {
            eligible = !v.knockedOut && v.hp > 0.f;
        });
        const bool caught = !cancelled && finished && seq.passed == 3 && party.hasRoom() && eligible;
        const float scale = finished && !caught ? 1.f : std::max(.0001f, seq.visibility());
        svc.registry.TryGetComponents<fg::TransformComponent>(*target, [&](fg::TransformComponent &t) {
            t.scale = shot.targetScale * scale;
        });
        fg::TransformUtil::RefreshWorld(svc.registry, *target);
        if(!finished) return;
        if(caught)
            PartyOps::Capture(svc, party, *target);
        else
        {
            svc.registry.SetEnabled(*target, true);
            svc.registry.ExecuteTasks();
            WildPhysics::AttachCharacter(svc.registry, svc.physics, *target);
            party.notice = cancelled ? "Captura cancelada." : !eligible ? "Pokémon desmaiado." :
                           seq.passed == 3 ? "Equipe cheia." : "O Pokémon escapou da bola!";
            party.noticeTimer = 2.5f;
        }
        shot = {};
    }

    void UpdateTarget(fr::Registry &registry, fg::Physics &physics, fr::Entity source, PartyThrow &shot)
    {
        const auto feet = fg::TransformUtil::GetWorldPose(registry, source).position;
        glm::vec3 forward {};
        registry.CreateMutation()->Each([&](fr::Entity entity, fg::CameraComponent &camera) {
            if(camera.primary)
                forward = fg::TransformUtil::GetWorldPose(registry, entity).rotation *
                          glm::vec3(0, 0, -1);
        });
        forward.y = 0.f;
        if(glm::length(forward) < .001f)
        {
            shot.valid = false;
            shot.landing = feet;
            return;
        }
        forward = glm::normalize(forward);
        fg::QueryFilter filter {};
        filter.ignoreEntity = static_cast<std::uint64_t>(source);
        // A low probe catches wild bodies even when the throwing hand is above them.
        const bool capture = shot.capturing();
        shot.wildTarget = false;
        const auto probe = capture ? feet + glm::vec3(0, .7f, 0) : shot.origin;
        const auto wall = physics.SphereCast(probe, forward, .45f, shot.range(), filter);
        if(capture && wall.hit && AimAtWild(registry, static_cast<fr::Entity>(wall.entityId), shot))
            return;
        const float distance = wall.hit ? wall.distance - .25f : shot.range();
        const auto target = feet + forward * distance;
        const auto ground = physics.Raycast(target + glm::vec3(0, 1.5f, 0),
                                               {0, -1, 0}, 8.f, filter);
        if(capture && ground.hit && AimAtWild(registry, static_cast<fr::Entity>(ground.entityId), shot))
            return;
        shot.valid = distance >= 1.3f && ground.hit &&
                     ground.normal.y > .65f && !registry.HasComponent<CharacterControllerComponent>(
                         static_cast<fr::Entity>(ground.entityId));
        shot.landing = ground.hit ? ground.point : target;
        shot.valid = shot.valid && LandingClear(physics, shot.landing);
    }
}

ReleasePokemonSystem::ReleasePokemonSystem(const skr::Arc<fr::Registry>& registry,
    const skr::Arc<fg::Input>& input, const skr::Arc<fg::AssetRegistry>& assets,
    const skr::Arc<fg::Scene>& scene, const skr::Arc<fg::Physics>& physics,
    const skr::Arc<fg::AnimationController>& animation,
    const skr::Arc<fg::PrimitiveMeshFactory>& primitives)
    : fr::System(registry), mInput(input), mAssets(assets), mScene(scene), mPhysics(physics), mAnimation(animation), mPrimitives(primitives)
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

void ReleasePokemonSystem::Update(float dt)
{
    if(!mRedMaterialsReady && mAssets)
    {
        const auto model = mAssets->LoadModel("Models/CharacterRed.glb");
        if(model)
        {
            mRegistry->CreateMutation()->Each([&](fr::Entity, fg::NameComponent& name,
                fg::MeshComponent& mesh, fg::MaterialComponent& material) {
                if(name.name != "Red Body" && name.name != "Red Clothes") return;
                for(const auto& part : model->submeshes)
                    if(part.meshId == mesh.meshId && part.materialId != 0) material.materialId = part.materialId;
            });
            mRedMaterialsReady = true;
        }
    }

    if(!mInput || !mAssets || !mScene || !mPhysics || dt <= 0.f) return;
    const auto trainer = PartyOps::FindTrainer(*mRegistry);
    PokemonParty party;
    if(trainer == fr::NullEntity || !PartyOps::LoadParty(*mRegistry, trainer, party)) return;

    using Phase = PartyThrow::Phase;
    auto &shot = party.launch;
    bool bagOpen = false;
    mRegistry->TryGetComponents<PokemonInventory>(trainer, [&](PokemonInventory &bag) {
        bagOpen = bag.open;
    });
    const bool down = mInput->IsDown("PartyWheel");
    const auto action = mPartyButton.update(down, party.trainerControlled(), bagOpen);
    if(!shot.busy() && action == PartyButton::Action::None) return;

    const PartyServices services {*mRegistry, mPhysics, mAssets, mScene};
    const bool wasWheel = shot.phase == Phase::Wheel;
    if(!party.trainerControlled())
    {
        if(shot.phase == Phase::Resolving) ResolveCapture(services, party, dt, mRandom);
        shot = {};
        if(action == PartyButton::Action::Recall)
        {
            const int slot = PartyOps::RecallActive(services, party, trainer);
            party.notice = "Recolhido: " + PartyOps::DisplayName(party.slots[slot]);
            party.noticeTimer = 2.f;
        }
    }
    else if(shot.phase == Phase::Resolving)
        ResolveCapture(services, party, dt, mRandom);
    else if(party.koTimer > 0.f)
        shot = {};
    else if(shot.phase == Phase::Windup)
    {
        float clipTime = 0.f;
        SamplePalm(*mRegistry, *mAssets, mAnimation.get(), trainer, shot.origin, clipTime);
        shot.advanceWindup(dt, clipTime);
    }
    else if(shot.phase == Phase::Flight)
    {
        const auto previous = shot.position(shot.progress);
        shot.progress = std::min(1.f, shot.progress + dt / (.32f + .48f * shot.power));
        if(shot.capturing())
        {
            // Test each section of the arc so a moving wild can enter or leave the path.
            const auto segment = shot.position(shot.progress) - previous;
            const float length = glm::length(segment);
            fg::QueryFilter filter {};
            filter.ignoreEntity = static_cast<std::uint64_t>(trainer);
            fg::RaycastHit hit {};
            if(length > .0001f)
                hit = mPhysics->SphereCast(previous, segment / length, .14f, length, filter);
            if(hit.hit || shot.progress >= 1.f)
            {
                const auto target = hit.hit ? static_cast<fr::Entity>(hit.entityId) : fr::NullEntity;
                BeginCapture(services, party, target);
            }
        }
        else if(shot.progress >= 1.f)
        {
            if(LandingClear(*mPhysics, shot.landing))
                PartyOps::HandleSlotRequest(services, party, trainer, shot.slot, shot.landing);
            else
            {
                party.notice = "O local de pouso foi ocupado.";
                party.noticeTimer = 2.f;
            }
            shot = {};
        }
    }
    else if(bagOpen || mInput->WasPressed("Bag") || mInput->WasPressed("CancelThrow"))
        shot = {};
    else if(action == PartyButton::Action::Wheel || wasWheel)
    {
        if(!wasWheel)
        {
            shot = {};
            shot.phase = Phase::Wheel;
        }
        const float scroll = mInput->GetAxis("Zoom");
        const int step = (scroll > 0.f) - (scroll < 0.f);
        shot.wheelInput(dt, {mInput->GetAxis("LookX"), -mInput->GetAxis("LookY")}, step);
        shot.ball = {};
        mRegistry->TryGetComponents<PokemonInventory>(trainer, [&](PokemonInventory &bag) {
            shot.ball = Bag::SelectBall(bag, step);
        });
        if(!down)
        {
            if(!shot.showWheel()) shot.slot = -1;
            if(shot.slot < 0) party.confirmWheelCenter();
            else if(party.slots[shot.slot].state != PartySlotState::Available)
            {
                PartyOps::HandleSlotRequest(services, party, trainer, shot.slot, {});
                shot = {};
            }
            else shot.phase = Phase::Aim;
        }
    }
    if(shot.aiming())
    {
        if(shot.phase == Phase::Aim && mInput->WasPressed("ThrowPokemon"))
            shot.phase = Phase::Charge;
        const bool held = mInput->IsDown("ThrowPokemon");
        if(shot.phase == Phase::Charge && held) shot.charge(dt);

        float clipTime = 0.f;
        if(!SamplePalm(*mRegistry, *mAssets, mAnimation.get(), trainer,
                                            shot.origin, clipTime))
            shot.origin = fg::TransformUtil::GetWorldPose(*mRegistry, trainer).position +
                          glm::vec3(0, 1.2f, 0);
        UpdateTarget(*mRegistry, *mPhysics, trainer, shot);
        if(shot.phase == Phase::Charge && !held)
        {
            if(shot.valid && (shot.capturing() || party.switchTimer <= 0.f))
            {
                bool ready = !shot.capturing();
                if(shot.capturing() && party.trainerControlled() && party.hasRoom())
                    mRegistry->TryGetComponents<PokemonInventory>(trainer, [&](PokemonInventory &bag) {
                        ready = Bag::SpendBall(bag, shot.ball.id);
                    });
                if(ready) shot.phase = Phase::Windup;
                else
                {
                    party.notice = "Captura indisponível.";
                    party.noticeTimer = 2.f;
                    shot = {};
                }
            }
            else
            {
                shot.phase = Phase::Aim;
                shot.power = 0.f;
                party.notice = shot.valid ? "Aguarde para trocar." : "Sem espaço para lançar.";
                party.noticeTimer = 2.f;
            }
        }
    }

    if(wasWheel != (shot.phase == Phase::Wheel))
        mRegistry->CreateMutation()->Each([&](fr::Entity, ThirdPersonCameraComponent &camera) {
            camera.inputBlocked = bagOpen || shot.phase == Phase::Wheel;
        });
    mRegistry->TryGetComponents<CharacterControllerComponent>(
        trainer, [&](CharacterControllerComponent &controller) {
            controller.throwAiming = party.activeSlot < 0 && shot.aiming();
            controller.throwReleasing = party.activeSlot < 0 &&
                (shot.phase == Phase::Windup || shot.phase == Phase::Flight);
        });
    updateBall(shot);
    PartyOps::StoreParty(*mRegistry, trainer, party);
}

void ReleasePokemonSystem::updateBall(const PartyThrow &shot)
{
    using Phase = PartyThrow::Phase;
    const bool resolving = shot.phase == Phase::Resolving;
    if(!shot.aiming() && shot.phase != Phase::Windup && shot.phase != Phase::Flight && !resolving)
    {
        if(mBall != fr::NullEntity) mRegistry->DestroyEntity(mBall);
        mBall = fr::NullEntity;
        return;
    }
    if(mBall == fr::NullEntity)
    {
        if(!fg::Prefab::Load(*mAssets, *mScene, "Prefabs/Items/Pokeball.prefab",
                             fr::NullEntity, mBall) || mBall == fr::NullEntity) return;
        if(shot.capturing())
        {
            if(!mBallAnimation) mBallAnimation = std::make_shared<BallAnimation>();
            mBallAnimation->bind(*mRegistry, *mAssets, mBall);
        }
        if(shot.capturing() && shot.ball.id == Bag::Id::GreatBall && mPrimitives)
        {
            if(!mBlueShell)
            {
                fg::MaterialCreateInfo info {};
                info.albedoFactor = {.025f, .18f, .85f, 1.f};
                info.roughnessFactor = .32f;
                mBlueShell = mPrimitives->CreateMaterial(info);
            }
            mRegistry->ForEachDescendantWithParent(mBall, [&](fr::Entity child, fr::Entity) {
                mRegistry->TryGetComponents<fg::NameComponent, fg::MaterialComponent>(
                    child, [&](fg::NameComponent &name, fg::MaterialComponent &mat) {
                        if(name.name == "Casco") mat.materialId = mBlueShell;
                    });
            });
        }
        mRegistry->TryGetComponents<fg::AnimatorComponent>(mBall, [](fg::AnimatorComponent &anim) {
            anim.playing = false;
            anim.timeSec = 0.f;
        });
    }
    if(resolving && mBallAnimation) mBallAnimation->apply(*mRegistry, shot.capture);
    const glm::vec3 pos = shot.position(shot.progress);
    glm::quat spin = glm::angleAxis(shot.progress * 12.56637f, glm::vec3(1, 0, 0));
    if(resolving)
    {
        const auto back = shot.origin - shot.landing;
        spin = glm::angleAxis(std::atan2(back.x, back.z), glm::vec3(0, 1, 0));
    }
    mRegistry->TryGetComponents<fg::TransformComponent>(mBall, [&](fg::TransformComponent &t) {
        t.position = pos;
        t.rotation = spin;
        t.scale = glm::vec3(resolving ? .11f : .072f);
    });
    fg::TransformUtil::MarkDirty(*mRegistry, mBall);
}
