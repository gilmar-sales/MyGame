#pragma once
#include "systems/PartyThrow.hpp"
#include <Frigga/Asset/PrimitiveMeshFactory.hpp>
#include <random>
#include <memory>
#include <Frigga/Animation/AnimationController.hpp>
#include <Frigga/Input/Input.hpp>
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/Scene/Scene.hpp>
#include <Frigga/Physics/Physics.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

/// Controls wheel selection, targeting and flight until PartyOps commits the landing.
class ReleasePokemonSystem : public fr::System
{
public:
    ReleasePokemonSystem(const skr::Arc<fr::Registry>& registry, const skr::Arc<fg::Input>& input,
                         const skr::Arc<fg::AssetRegistry>& assets, const skr::Arc<fg::Scene>& scene,
                         const skr::Arc<fg::Physics>& physics,
                         const skr::Arc<fg::AnimationController>& animation,
                         const skr::Arc<fg::PrimitiveMeshFactory>& primitives);
    void Update(float) override;
private:
    skr::Arc<fg::Input> mInput;
    skr::Arc<fg::AssetRegistry> mAssets;
    skr::Arc<fg::Scene> mScene;
    skr::Arc<fg::Physics> mPhysics;
    skr::Arc<fg::AnimationController> mAnimation;
    skr::Arc<fg::PrimitiveMeshFactory> mPrimitives;
    std::uint32_t mBlueShell = 0;
    std::mt19937 mRandom {std::random_device{}()};
    std::shared_ptr<class BallAnimation> mBallAnimation;
    PartyButton mPartyButton;
    fr::Entity mBall = fr::NullEntity;
    void updateBall(const struct PartyThrow &shot);
    bool mRedMaterialsReady = false;
};
