#pragma once

#include <Frigga/Input/Input.hpp>
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/Physics/Physics.hpp>
#include <Frigga/Scene/Scene.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

/// Trainer bookkeeping for the party: attaches the trainer components once, counts down the
/// knock-out of the field Pokémon (then recalls it) and handles manual healing.
/// Summon, switch and recall commands are issued by ReleasePokemonSystem.
class PokemonPartySystem : public fr::System
{
public:
    PokemonPartySystem(const skr::Arc<fr::Registry>& registry,
                       const skr::Arc<fg::Input>& input,
                       const skr::Arc<fg::AssetRegistry>& assets,
                       const skr::Arc<fg::Scene>& scene,
                       const skr::Arc<fg::Physics>& physics);
    void Update(float deltaTime) override;

private:
    void attachTrainer();

    skr::Arc<fg::Input>         mInput;
    skr::Arc<fg::AssetRegistry> mAssets;
    skr::Arc<fg::Scene>         mScene;
    skr::Arc<fg::Physics>       mPhysics;
};
