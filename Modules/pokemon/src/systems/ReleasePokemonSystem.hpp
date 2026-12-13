#pragma once
#include <Frigga/Input/Input.hpp>
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/Scene/Scene.hpp>
#include <Frigga/Physics/Physics.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

class ReleasePokemonSystem : public fr::System
{
public:
    ReleasePokemonSystem(const skr::Arc<fr::Registry>& registry, const skr::Arc<fg::Input>& input,
                         const skr::Arc<fg::AssetRegistry>& assets, const skr::Arc<fg::Scene>& scene,
                         const skr::Arc<fg::Physics>& physics);
    void Update(float) override;
private:
    skr::Arc<fg::Input> mInput;
    skr::Arc<fg::AssetRegistry> mAssets;
    skr::Arc<fg::Scene> mScene;
    skr::Arc<fg::Physics> mPhysics;
    bool mReleased = false;
    bool mRedMaterialsReady = false;
};
