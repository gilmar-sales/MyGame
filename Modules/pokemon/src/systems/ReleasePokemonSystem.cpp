#include "systems/ReleasePokemonSystem.hpp"
#include "components/PokemonParty.hpp"
#include "components/TrainerComponents.hpp"
#include "data/PokemonCatalog.hpp"
#include "systems/PokemonPartyOps.hpp"

#include <Frigga/ECS/Components/MaterialComponent.hpp>
#include <Frigga/ECS/Components/MeshComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>

#include <cstdio>
#include <string>

namespace
{
    constexpr const char *kPartySlotActions[PokemonParty::kSlotCount] = {
        "PartySlot1", "PartySlot2", "PartySlot3", "PartySlot4", "PartySlot5", "PartySlot6",
    };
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

    if(!mInput || !mAssets || !mScene || !mPhysics || !mInput->IsDown("ReleaseModifier"))
    {
        return;
    }

    int requested = -1;
    for(std::size_t slot = 0; slot < PokemonParty::kSlotCount; ++slot)
    {
        if(mInput->WasPressed(kPartySlotActions[slot]))
        {
            requested = static_cast<int>(slot);
            break;
        }
    }
    if(requested < 0)
    {
        return;
    }

    const fr::Entity trainer = PartyOps::FindTrainer(*mRegistry);
    if(trainer == fr::NullEntity)
    {
        return;
    }

    PokemonParty party;
    if(!PartyOps::LoadParty(*mRegistry, trainer, party))
    {
        return;
    }

    const PartyServices services {*mRegistry, mPhysics, mAssets, mScene};
    PartyOps::HandleSlotRequest(services, party, trainer, requested);
    PartyOps::StoreParty(*mRegistry, trainer, party);
}
