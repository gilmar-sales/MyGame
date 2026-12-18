#include "CharacterControllerComponent.hpp"
#include "ThirdPersonCameraComponent.hpp"
#include <Frigga/ECS/Components/CameraComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>
#include "systems/ReleasePokemonSystem.hpp"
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
        const auto wall = physics.SphereCast(shot.origin, forward, .45f, shot.range(), filter);
        const float distance = wall.hit ? wall.distance - .25f : shot.range();
        const auto target = feet + forward * distance;
        const auto ground = physics.Raycast(target + glm::vec3(0, 1.5f, 0),
                                               {0, -1, 0}, 8.f, filter);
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
    const skr::Arc<fg::AnimationController>& animation)
    : fr::System(registry), mInput(input), mAssets(assets), mScene(scene), mPhysics(physics), mAnimation(animation)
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
    const bool wheel = mInput->WasPressed("PartyWheel");
    if(!shot.busy() && !wheel) return;

    bool bagOpen = false;
    mRegistry->TryGetComponents<PokemonInventory>(trainer, [&](PokemonInventory &bag) {
        bagOpen = bag.open;
    });
    const PartyServices services {*mRegistry, mPhysics, mAssets, mScene};
    const bool wasWheel = shot.phase == Phase::Wheel;
    if(party.koTimer > 0.f)
        shot = {};
    else if(shot.phase == Phase::Windup)
    {
        float clipTime = 0.f;
        SamplePalm(*mRegistry, *mAssets, mAnimation.get(), trainer, shot.origin, clipTime);
        shot.advanceWindup(dt, clipTime);
    }
    else if(shot.phase == Phase::Flight)
    {
        shot.progress += dt / (.32f + .48f * shot.power);
        if(shot.progress >= 1.f)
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
    else if(wheel || wasWheel)
    {
        if(!wasWheel)
        {
            shot = {};
            shot.phase = Phase::Wheel;
        }
        shot.point({mInput->GetAxis("LookX"), -mInput->GetAxis("LookY")});
        if(!mInput->IsDown("PartyWheel"))
        {
            if(shot.slot < 0) shot = {};
            else if(party.slots[shot.slot].state != PartySlotState::Available)
            {
                // Active recalls immediately. PartyOps also explains unavailable slots.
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

        const auto source = party.activeSlot < 0 ? trainer : PartyOps::FindActive(*mRegistry);
        if(source == fr::NullEntity) shot = {};
        else
        {
            float clipTime = 0.f;
            if(source != trainer || !SamplePalm(*mRegistry, *mAssets, mAnimation.get(), trainer,
                                                shot.origin, clipTime))
                shot.origin = fg::TransformUtil::GetWorldPose(*mRegistry, source).position +
                              glm::vec3(0, 1.2f, 0);
            UpdateTarget(*mRegistry, *mPhysics, source, shot);
            if(shot.phase == Phase::Charge && !held)
            {
                if(shot.valid && party.switchTimer <= 0.f)
                    shot.phase = source == trainer ? Phase::Windup : Phase::Flight;
                else
                {
                    shot.phase = Phase::Aim;
                    shot.power = 0.f;
                    party.notice = shot.valid ? "Aguarde para trocar." : "Sem espaço para lançar.";
                    party.noticeTimer = 2.f;
                }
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
    if(!shot.aiming() && shot.phase != Phase::Windup && shot.phase != Phase::Flight)
    {
        if(mBall != fr::NullEntity) mRegistry->DestroyEntity(mBall);
        mBall = fr::NullEntity;
        return;
    }
    if(mBall == fr::NullEntity)
    {
        if(!fg::Prefab::Load(*mAssets, *mScene, "Prefabs/Items/Pokeball.prefab",
                             fr::NullEntity, mBall) || mBall == fr::NullEntity) return;
        mRegistry->TryGetComponents<fg::AnimatorComponent>(mBall, [](fg::AnimatorComponent &anim) {
            anim.playing = false;
            anim.timeSec = 0.f;
        });
    }
    const glm::vec3 pos = shot.position(shot.progress);
    const glm::quat spin = glm::angleAxis(shot.progress * 12.56637f, glm::vec3(1, 0, 0));
    mRegistry->TryGetComponents<fg::TransformComponent>(mBall, [&](fg::TransformComponent &t) {
        t.position = pos;
        t.rotation = spin;
        t.scale = glm::vec3(.072f);
    });
    fg::TransformUtil::MarkDirty(*mRegistry, mBall);
}
