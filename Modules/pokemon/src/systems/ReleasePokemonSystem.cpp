#include "systems/ReleasePokemonSystem.hpp"
#include "components/PokemonComponents.hpp"
#include "data/PokemonCatalog.hpp"
#include <cstdio>
#include <string>
#include "systems/WildPhysicsUtil.hpp"
#include "ThirdPersonCameraComponent.hpp"
#include <Frigga/ECS/Components/AnimatorComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/MeshComponent.hpp>
#include <Frigga/ECS/Components/MaterialComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>
#include <Frigga/Scene/Prefab.hpp>

#include "LocomotionClips.hpp"

namespace
{
    /// Locomotion clip overrides for a species, taken from its catalog clips. Crouch falls back
    /// to idle/walk and the idle fidget is disabled: the Gen1 GLBs have no matching clips.
    LocomotionClips LocomotionFor(std::string_view speciesId)
    {
        LocomotionClips clips;
        clips.idle      = std::string(ClipFor(speciesId, ClipRole::Idle));
        clips.walk      = std::string(ClipFor(speciesId, ClipRole::Walk));
        clips.run       = std::string(ClipFor(speciesId, ClipRole::Run));
        clips.jumpStart = std::string(ClipFor(speciesId, ClipRole::JumpStart));
        clips.jumpRise  = std::string(ClipFor(speciesId, ClipRole::JumpRise));
        clips.jumpApex  = std::string(ClipFor(speciesId, ClipRole::JumpApex));
        clips.jumpFall  = std::string(ClipFor(speciesId, ClipRole::JumpFall));
        clips.jumpLand  = std::string(ClipFor(speciesId, ClipRole::JumpLand));
        return clips;
    }
} // namespace

ReleasePokemonSystem::ReleasePokemonSystem(const skr::Arc<fr::Registry>& registry,
    const skr::Arc<fg::Input>& input, const skr::Arc<fg::AssetRegistry>& assets,
    const skr::Arc<fg::Scene>& scene, const skr::Arc<fg::Physics>& physics)
    : fr::System(registry), mInput(input), mAssets(assets), mScene(scene), mPhysics(physics)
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

void ReleasePokemonSystem::Update(float)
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
    if(mReleased || !mInput || !mAssets || !mScene || !mPhysics ||
       !mInput->IsDown("ReleaseModifier") || !mInput->IsDown("ReleasePokemon")) return;

    fr::Entity trainer = fr::NullEntity;
    mRegistry->CreateMutation()->Each([&](fr::Entity e, fg::NameComponent& name,
                                          CharacterControllerComponent&, fg::TransformComponent&) {
        if(name.name == "Player") trainer = e;
    });
    if(trainer == fr::NullEntity) return;
    const auto pose = fg::TransformUtil::GetWorldPose(*mRegistry, trainer);
    const glm::vec3 pos = pose.position + pose.rotation * glm::vec3(0.0f, 0.0f, 2.0f);
    const auto pokemon = mRegistry->CreateEntity(fg::NameComponent {.name = "BulbasaurPending"},
        fg::TransformComponent {.position = pos, .rotation = pose.rotation}, PokemonIdentity {},
        PokemonIVs {}, PokemonStats {}, PokemonTypes {}, PokemonVitals {}, PokemonMoveset {},
        PokemonInventory {}, PokemonCombatState {}, PokemonStatus {}, PokemonTeam {}, PlayerTag {},
        LocomotionFor("bulbasaur"));
    mRegistry->ExecuteTasks();
    fr::Entity visual = fr::NullEntity;
    const SpeciesDef *playerSpecies = FindSpecies("bulbasaur");
    if(playerSpecies == nullptr ||
       !fg::Prefab::Load(*mAssets, *mScene, playerSpecies->prefab, pokemon, visual) || visual == fr::NullEntity)
    {
        mRegistry->DestroyEntity(pokemon);
        return;
    }
    mRegistry->TryGetComponents<fg::TransformComponent>(visual, [&](fg::TransformComponent& t) {
        // Keep the prefab's authored scale (per-species size).
        t.position = {}; t.rotation = glm::quat(1, 0, 0, 0);
    });
    fg::TransformUtil::MarkDirty(*mRegistry, visual);
    mRegistry->TryGetComponents<fg::AnimatorComponent>(visual, [&](fg::AnimatorComponent& a) {
        a.useGpu = true; a.playing = true; a.loop = true; a.clipName = std::string(ClipFor("bulbasaur", ClipRole::Idle));
    });
    if(!WildPhysics::AttachCharacter(*mRegistry, mPhysics, pokemon)) return;
    mPhysics->MoveCharacter(trainer, glm::vec3(0.0f));
    mRegistry->TryGetComponents<fg::NameComponent>(trainer, [](fg::NameComponent& n) { n.name = "Red"; });
    mRegistry->TryGetComponents<fg::NameComponent>(pokemon, [](fg::NameComponent& n) { n.name = "Player"; });
    mRegistry->CreateMutation()->Each([&](fr::Entity, ThirdPersonCameraComponent& camera) {
        if(camera.target.id == trainer) camera.target.id = pokemon;
    });
    mReleased = true;
}
