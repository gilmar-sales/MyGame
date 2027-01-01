#include "CharacterControllerComponent.hpp"
#include "PartyFollow.hpp"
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
#include <optional>
#include <string>
namespace
{
    // Red's animator is on the trainer, but the skinned body carries the model scale.
    bool SamplePalm(fr::Registry &registry, fg::AssetRegistry &assets, fg::AnimationController *animation,
                    fr::Entity trainer, fra::Vec3 &point, float &releaseTime)
    {
        fr::Entity body = fr::NullEntity;
        for(auto child : registry.Children(trainer))
            registry.TryGetComponents<fg::NameComponent>(child, [&](fg::NameComponent &name) {
                if(name.name == "Red Body") body = child;
            });
        if(body == fr::NullEntity) return false;
        bool found = false;
        registry.TryGetComponents<fg::AnimatorComponent>(trainer, [&](fg::AnimatorComponent &anim) {
            // The throw plays on an upper-body layer over the locomotion clip.
            const auto *layer = animation ? animation->GetLayer(trainer) : nullptr;
            if(layer && layer->clip.starts_with("Throw_Release")) releaseTime = layer->timeSec;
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
            if(layer) pose = fg::ApplyAnimationLayer(*layer, *model, std::move(pose));
            const auto joints = fra::LocalToGlobal(skeleton, pose);
            const auto wrist = fg::TransformUtil::GetWorldMatrix(registry, body) *
                               joints[hand - skeleton.names.begin()];
            // Centre between the thumb and curled middle finger in Hand.R space.
            point = fra::Vec3(wrist * fra::Vec4(-.004f, .046f, -.028f, 1.f));
            found = true;
        });
        return found;
    }

    bool LandingClear(fg::Physics &physics, fra::Vec3 point)
    {
        // Probe the character volume above the floor, including on the frame of arrival.
        fg::QueryFilter filter {};
        filter.collideWithLayers = PartyFollow::kQueryMask;
        return physics.OverlapSphere(point + fra::Vec3(0, .75f, 0), .45f, filter).empty();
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
        shot.landing = fg::TransformUtil::GetWorldPose(registry, entity).position + fra::Vec3(0, .5f, 0);
        shot.valid = false;
        registry.TryGetComponents<PokemonVitals>(entity, [&](PokemonVitals &v) {
            shot.capture.chance = Bag::CatchChance(shot.ball.id, v.hp, v.maxHp, level, bonus);
            shot.valid = !v.knockedOut && shot.capture.chance > 0.f;
        });
        shot.wildTarget = shot.valid;
        return true;
    }

    // Disabling the wild root does not disable its children. The tail flame
    // draws at world size even when the capture animation shrinks the mesh.
    void SetTailFlameEnabled(fr::Registry &registry, fr::Entity target, bool enabled)
    {
        registry.ForEachDescendant(target, [&](fr::Entity child) {
            registry.TryGetComponents<fg::NameComponent>(child, [&](fg::NameComponent &name) {
                if(name.name == "CharmanderTailFlame" && registry.IsEnabled(child) != enabled)
                    registry.SetEnabled(child, enabled);
            });
        });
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
        SetTailFlameEnabled(svc.registry, target, false);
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
            SetTailFlameEnabled(svc.registry, *target, true);
            svc.registry.ExecuteTasks();
            WildPhysics::AttachCharacter(svc.registry, svc.physics, *target);
            party.notice = cancelled ? "Captura cancelada." : !eligible ? "Pokémon desmaiado." :
                           seq.passed == 3 ? "Equipe cheia." : "O Pokémon escapou da bola!";
            party.noticeTimer = 2.5f;
        }
        shot = {};
    }

    bool ActiveWild(fr::Registry &registry, fr::Entity entity)
    {
        if(!registry.HasComponent<WildPokemonAI>(entity) || !registry.IsEnabled(entity)) return false;
        bool standing = false;
        registry.TryGetComponents<PokemonVitals>(entity, [&](PokemonVitals &v) {
            standing = !v.knockedOut && v.hp > 0.f;
        });
        return standing;
    }

    std::optional<fr::Entity> Opponent(fr::Registry &registry, const PartyThrow &shot)
    {
        if(shot.opponent.entity == fr::NullEntity) return std::nullopt;
        return registry.Resolve(shot.opponent);
    }

    /// Lands the Pokémon between the trainer and the wild, ready to fight it.
    bool AimForBattle(fr::Registry &registry, fg::Physics &physics, const fg::QueryFilter &filter,
                      fr::Entity wild, fra::Vec3 feet, PartyThrow &shot)
    {
        if(!ActiveWild(registry, wild)) return false;
        const auto foe = fg::TransformUtil::GetWorldPose(registry, wild).position;
        fra::Vec3 back {feet.x - foe.x, 0.f, feet.z - foe.z};
        back = fra::Length(back) > .001f ? fra::Normalize(back) : fra::Vec3(0, 0, 1);
        const auto spot = foe + back * 2.f;
        const auto ground = physics.Raycast(spot + fra::Vec3(0, 1.5f, 0), {0, -1, 0}, 8.f, filter);
        shot.opponent = registry.HandleOf(wild);
        shot.wildTarget = true;
        shot.spawn = ground.hit ? ground.point : spot;
        shot.valid = ground.hit && ground.normal.y > .65f && LandingClear(physics, shot.spawn);
        return true;
    }

    /// Releases the Pokémon at the landing and, when aimed at a wild, makes it fight.
    void ReleaseInto(const PartyServices &svc, PokemonParty &party, fr::Entity trainer,
                     const PartyThrow &shot)
    {
        const auto wild = Opponent(svc.registry, shot);
        if(shot.opponent.entity != fr::NullEntity && (!wild || !ActiveWild(svc.registry, *wild)))
        {
            party.notice = "O Pokémon selvagem não está mais em campo.";
            party.noticeTimer = 2.f;
            return;
        }
        if(!LandingClear(*svc.physics, shot.spawn))
        {
            party.notice = "O local de pouso foi ocupado.";
            party.noticeTimer = 2.f;
            return;
        }
        fra::Vec3 foe {};
        if(wild) foe = fg::TransformUtil::GetWorldPose(svc.registry, *wild).position;
        const auto pokemon = PartyOps::HandleSlotRequest(svc, party, trainer, shot.slot, shot.spawn,
                                                         wild ? &foe : nullptr);
        if(!wild || pokemon == fr::NullEntity) return;
        svc.registry.TryGetComponents<WildPokemonAI>(*wild, [&](WildPokemonAI &ai) {
            ai.challenger = static_cast<std::int64_t>(pokemon);
        });
        party.notice = PartyOps::DisplayName(party.slots[shot.slot]) + " desafiou o Pokémon selvagem!";
        party.noticeTimer = 2.5f;
    }

    /// First body the thrown arc touches, sampled the same way the flight sweeps it.
    fr::Entity FirstOnPath(fg::Physics &physics, const PartyThrow &shot, const fg::QueryFilter &filter)
    {
        constexpr int steps = 12;
        auto previous = shot.position(0.f);
        for(int i = 1; i <= steps; ++i)
        {
            const auto next = shot.position(float(i) / steps);
            const auto segment = next - previous;
            const float length = fra::Length(segment);
            if(length > .0001f)
            {
                const auto hit = physics.SphereCast(previous, segment / length, .14f, length, filter);
                if(hit.hit) return static_cast<fr::Entity>(hit.entityId);
            }
            previous = next;
        }
        return fr::NullEntity;
    }

    void UpdateTarget(fr::Registry &registry, fg::Physics &physics, fr::Entity source, PartyThrow &shot)
    {
        const auto feet = fg::TransformUtil::GetWorldPose(registry, source).position;
        fra::Vec3 eye {}, forward {};
        registry.CreateMutation()->Each([&](fr::Entity entity, fg::CameraComponent &camera) {
            if(!camera.primary) return;
            const auto pose = fg::TransformUtil::GetWorldPose(registry, entity);
            eye = pose.position;
            forward = pose.rotation * fra::Vec3(0, 0, -1);
        });
        shot.wildTarget = false;
        shot.opponent = {};
        if(fra::Length(forward) < .001f)
        {
            shot.valid = false;
            shot.landing = shot.spawn = feet;
            return;
        }
        forward = fra::Normalize(forward);
        fg::QueryFilter filter {};
        filter.ignoreEntity = static_cast<std::uint64_t>(source);
        filter.collideWithLayers = PartyFollow::kQueryMask;
        const bool capture = shot.capturing();

        // The ball goes where the crosshair points. The ray starts level with the hand so
        // nothing between the camera and the trainer catches it.
        const auto start = eye + forward * std::max(0.f, fra::Dot(shot.origin - eye, forward));
        const auto aim = physics.Raycast(start, forward, PartyThrow::kRange, filter);
        const bool onWild = aim.hit && ActiveWild(registry, static_cast<fr::Entity>(aim.entityId));
        // On a wild the arc ends just inside the body, so what is under the crosshair is hit.
        shot.landing = aim.hit ? aim.point + forward * (onWild ? .1f : -.1f) :
                                 start + forward * PartyThrow::kRange;
        bool blocked = aim.hit && !onWild && aim.normal.y <= .65f;
        // Whatever stands between the hand and that point stops the ball short.
        const auto path = shot.landing - shot.origin;
        const float length = fra::Length(path);
        if(length > .001f)
        {
            const auto wall = physics.SphereCast(shot.origin, path / length, .14f, length, filter);
            if(wall.hit && wall.distance < length - .3f &&
               !ActiveWild(registry, static_cast<fr::Entity>(wall.entityId)))
            {
                shot.landing = shot.origin + path / length * std::max(0.f, wall.distance - .1f);
                blocked = true;
            }
        }
        // A Pokémon stands on the floor under the landing, backed off any wall it struck.
        fra::Vec3 flat {forward.x, 0.f, forward.z};
        flat = fra::Length(flat) > .001f ? fra::Normalize(flat) : fra::Vec3(0.f);
        const auto above = shot.landing - flat * (blocked ? .4f : 0.f);
        const auto ground = physics.Raycast(above + fra::Vec3(0, 1.5f, 0), {0, -1, 0}, 40.f, filter);
        shot.spawn = ground.hit ? ground.point : above;
        const fra::Vec2 reach {shot.spawn.x - feet.x, shot.spawn.z - feet.z};
        // A ball needs no room to land; a Pokémon needs open floor.
        shot.valid = capture ? fra::Distance(shot.origin, shot.landing) >= 1.f :
                     fra::Length(reach) >= 1.3f && ground.hit && ground.normal.y > .65f &&
                     !registry.HasComponent<CharacterControllerComponent>(
                         static_cast<fr::Entity>(ground.entityId)) &&
                     LandingClear(physics, shot.spawn);

        // The preview only reports whether a wild currently stands on the path.
        const auto struck = FirstOnPath(physics, shot, filter);
        if(struck == fr::NullEntity || !ActiveWild(registry, struck)) return;
        if(capture)
        {
            PartyThrow probe = shot;
            if(!AimAtWild(registry, struck, probe) || !probe.valid) return;
            shot.capture.chance = probe.capture.chance;
        }
        shot.wildTarget = true;
        shot.valid = true;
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
    bool bagOpen = false;
    mRegistry->TryGetComponents<PokemonInventory>(trainer, [&](PokemonInventory &bag) {
        bagOpen = bag.open;
    });
    // On a gamepad the wheel button is also the fourth move, so it stays a move in battle.
    const bool down = mInput->IsDown("PartyWheel") &&
                      (party.trainerControlled() || !mInput->IsDown("Move4"));
    const auto action = mPartyButton.update(down, mInput->IsDown("RecallPokemon"),
                                            party.trainerControlled(), bagOpen, party.pokemonOut());
    // Cancel may share the party button: only a fresh press during a throw cancels, so the
    // press that opens the wheel does not also close it.
    const bool cancelDown = mInput->IsDown("CancelThrow");
    const bool cancel = cancelDown && !mCancelHeld && shot.busy();
    mCancelHeld = cancelDown;
    if(!shot.busy() && action == PartyButton::Action::None) return;

    const PartyServices services {*mRegistry, mPhysics, mAssets, mScene};
    const bool wasWheel = shot.phase == Phase::Wheel;
    const bool wasOpen = wasWheel && shot.showWheel();
    const auto recall = [&] {
        const int slot = PartyOps::RecallActive(services, party, trainer);
        if(slot < 0) return;
        party.notice = "Recolhido: " + PartyOps::DisplayName(party.slots[slot]);
        party.noticeTimer = 2.f;
    };
    if(!party.trainerControlled())
    {
        if(shot.phase == Phase::Resolving) ResolveCapture(services, party, dt, mRandom);
        shot = {};
        if(action == PartyButton::Action::Recall) recall();
        else if(action == PartyButton::Action::BackToTrainer)
            PartyOps::SetControl(services, party, trainer, false);
    }
    // While aiming, the recall button on a gamepad is the cancel button.
    else if(action == PartyButton::Action::Recall && !shot.busy())
        recall();
    else if(shot.phase == Phase::Resolving)
        ResolveCapture(services, party, dt, mRandom);
    else if(shot.phase == Phase::Windup)
    {
        float clipTime = 0.f;
        SamplePalm(*mRegistry, *mAssets, mAnimation.get(), trainer, shot.origin, clipTime);
        shot.advanceWindup(dt, clipTime);
    }
    else if(shot.phase == Phase::Flight)
    {
        const auto previous = shot.position(shot.progress);
        shot.progress = std::min(1.f, shot.progress + dt / shot.flightTime());
        // Test each section of the arc so a moving wild can enter or leave the path.
        const auto segment = shot.position(shot.progress) - previous;
        const float length = fra::Length(segment);
        fg::QueryFilter filter {};
        filter.ignoreEntity = static_cast<std::uint64_t>(trainer);
        filter.collideWithLayers = PartyFollow::kQueryMask;
        fg::RaycastHit hit {};
        if(length > .0001f)
            hit = mPhysics->SphereCast(previous, segment / length, .14f, length, filter);
        const auto struck = hit.hit ? static_cast<fr::Entity>(hit.entityId) : fr::NullEntity;
        if(shot.capturing())
        {
            if(hit.hit || shot.progress >= 1.f) BeginCapture(services, party, struck);
        }
        else if(struck != fr::NullEntity && ActiveWild(*mRegistry, struck))
        {
            // The Pokémon struck a wild on the way: it lands in front of it and battles.
            const auto feet = fg::TransformUtil::GetWorldPose(*mRegistry, trainer).position;
            if(AimForBattle(*mRegistry, *mPhysics, filter, struck, feet, shot) && shot.valid)
                ReleaseInto(services, party, trainer, shot);
            else
            {
                party.notice = "Sem espaço para lançar.";
                party.noticeTimer = 2.f;
            }
            shot = {};
        }
        else if(shot.progress >= 1.f)
        {
            ReleaseInto(services, party, trainer, shot);
            shot = {};
        }
    }
    else if(bagOpen || mInput->WasPressed("Bag") || cancel)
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
        shot.wheelInput(dt, {mInput->GetAxis("WheelX"), mInput->GetAxis("WheelY")}, step);
        shot.ball = {};
        mRegistry->TryGetComponents<PokemonInventory>(trainer, [&](PokemonInventory &bag) {
            shot.ball = Bag::SelectBall(bag, step);
        });
        if(!down)
        {
            if(!shot.showWheel()) shot.slot = -1;
            // A tap with a Pokémon out switches to it; capturing then takes a held wheel.
            if(!shot.showWheel() && party.pokemonOut())
            {
                PartyOps::SetControl(services, party, trainer, true);
                shot = {};
            }
            else if(shot.slot < 0) party.confirmWheelCenter();
            else if(party.slots[shot.slot].state != PartySlotState::Available)
            {
                PartyOps::HandleSlotRequest(services, party, trainer, shot.slot, {});
                shot = {};
            }
            else shot.phase = Phase::Aim;
        }
    }
    bool confirmed = false;
    if(shot.aiming())
    {
        float clipTime = 0.f;
        if(!SamplePalm(*mRegistry, *mAssets, mAnimation.get(), trainer,
                                            shot.origin, clipTime))
            shot.origin = fg::TransformUtil::GetWorldPose(*mRegistry, trainer).position +
                          fra::Vec3(0, 1.2f, 0);
        UpdateTarget(*mRegistry, *mPhysics, trainer, shot);
        if(mInput->WasPressed("ThrowPokemon"))
        {
            if(shot.valid && (shot.capturing() || party.switchTimer <= 0.f))
            {
                bool ready = !shot.capturing();
                if(shot.capturing() && party.trainerControlled() && party.hasRoom())
                    mRegistry->TryGetComponents<PokemonInventory>(trainer, [&](PokemonInventory &bag) {
                        ready = Bag::SpendBall(bag, shot.ball.id);
                    });
                if(ready)
                {
                    confirmed = true;
                    shot.phase = Phase::Windup;
                }
                else
                {
                    party.notice = "Captura indisponível.";
                    party.noticeTimer = 2.f;
                    shot = {};
                }
            }
            else
            {
                party.notice = shot.valid ? "Aguarde para trocar." : "Sem espaço para lançar.";
                party.noticeTimer = 2.f;
            }
        }
    }

    // The camera keeps turning until the wheel is actually on screen.
    const bool open = shot.phase == Phase::Wheel && shot.showWheel();
    if(wasOpen != open)
        mRegistry->CreateMutation()->Each([&](fr::Entity, ThirdPersonCameraComponent &camera) {
            camera.inputBlocked = bagOpen || open;
        });
    mRegistry->TryGetComponents<CharacterControllerComponent>(
        trainer, [&](CharacterControllerComponent &controller) {
            controller.throwAiming = party.trainerControlled() && shot.aiming();
            controller.throwReleasing = party.trainerControlled() &&
                (shot.phase == Phase::Windup || shot.phase == Phase::Flight);
            if(!controller.throwReleasing || shot.phase != Phase::Windup)
                controller.throwFacing = {};
            else if(confirmed)
            {
                // Sample once before the animated palm starts moving the origin.
                const auto direction = shot.landing - shot.origin;
                controller.throwFacing = {direction.x, direction.z};
            }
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
    // Party members always travel in a regular Poké Ball.
    const auto ballId = shot.capturing() ? shot.ball.id : Bag::Id::Ball;
    if(mBall != fr::NullEntity && mBallId != ballId)
    {
        mRegistry->DestroyEntity(mBall);
        mBall = fr::NullEntity;
    }
    if(mBall == fr::NullEntity)
    {
        const auto *type = Bag::FindBall(ballId);
        if(!type || !fg::Prefab::Load(*mAssets, *mScene, type->prefab, fr::NullEntity, mBall) ||
           mBall == fr::NullEntity) return;
        mBallId = ballId;
        if(!mBallAnimation) mBallAnimation = std::make_shared<BallAnimation>();
        mBallAnimation->bind(*mRegistry, *mAssets, mBall);
        mRegistry->TryGetComponents<fg::AnimatorComponent>(mBall, [](fg::AnimatorComponent &anim) {
            anim.playing = false;
            anim.timeSec = 0.f;
        });
    }
    if(resolving && mBallAnimation) mBallAnimation->apply(*mRegistry, shot.capture);
    const fra::Vec3 pos = shot.position(shot.progress);
    fra::Quat spin = fra::AngleAxis(shot.progress * 12.56637f, fra::Vec3(1, 0, 0));
    if(resolving)
    {
        const auto back = shot.origin - shot.landing;
        spin = fra::AngleAxis(std::atan2(back.x, back.z), fra::Vec3(0, 1, 0));
    }
    mRegistry->TryGetComponents<fg::TransformComponent>(mBall, [&](fg::TransformComponent &t) {
        t.position = pos;
        t.rotation = spin;
        t.scale = fra::Vec3(resolving ? .11f : .072f);
    });
    fg::TransformUtil::MarkDirty(*mRegistry, mBall);
}
