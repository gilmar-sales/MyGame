#pragma once

#include "components/PokemonComponents.hpp"

#include <Frigga/Macro.hpp>
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/Asset/PrimitiveMeshFactory.hpp>
#include <Frigga/Physics/Physics.hpp>
#include <Frigga/Scene/Scene.hpp>

#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

#include <Freya/Math/Math.hpp>

#include <unordered_map>
#include <vector>

class WildSpawnSystem: public fr::System
{
  public:
    WildSpawnSystem(const skr::Arc<fr::Registry> &registry,
                    const skr::Arc<fg::PrimitiveMeshFactory> &primitives,
                    const skr::Arc<fg::AssetRegistry> &assets, const skr::Arc<fg::Scene> &scene,
                    const skr::Arc<fg::Physics> &physics);

    void Update(float deltaTime) override;

  private:
    [[nodiscard]] bool SpawnOne(fr::Entity areaEntity, WildSpawnArea &area, const fra::Vec3 &center,
                                std::vector<fra::Vec3> &occupied);

    /// Areas whose last attempt found no free spot; retried after the interval elapses.
    std::unordered_map<fr::Entity, float> mDeferred;

    skr::Arc<fg::PrimitiveMeshFactory> mPrimitives;
    skr::Arc<fg::AssetRegistry>        mAssets;
    skr::Arc<fg::Scene>                mScene;
    skr::Arc<fg::Physics>              mPhysics;

};
