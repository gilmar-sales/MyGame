#pragma once

#include <Frigga/Macro.hpp>
#include <Frigga/Physics/Physics.hpp>
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Freya/Asset/TexturePool.hpp>
#include <Freya/Core/PostProcess.hpp>
#include <Frigga/Scene/Scene.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

/// Render side of combat visuals (Render pipeline). Draws the MoveFxInstance strips, rings,
/// vine ropes and StatusFxInstance stun stars. Particle emitters are ticked by the engine.
class MoveFxRenderSystem: public fr::System
{
  public:
    MoveFxRenderSystem(const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::Scene> &scene,
                       const skr::Arc<fra::TexturePool> &textures,
                       const skr::Arc<fg::AssetRegistry> &assets,
                       const skr::Arc<fg::Physics> &physics,
                       const skr::Arc<skr::ServiceProvider> &services);
    ~MoveFxRenderSystem() override;

    void PostUpdate(float deltaTime) override;

  private:
    skr::Arc<fg::Scene> mScene;
    skr::Arc<fg::Physics> mPhysics;
    std::uint32_t mFlameTexture = 0;
    std::uint32_t mHeadbutt = 0;
    std::uint32_t mSpeed = 0;
    std::uint32_t mJet = 0;
    std::uint32_t mClaw = 0;
    skr::Arc<fra::PostProcess> mTailHeat;
    bool mReverseZ = false;
    float mFlameTime = 0.f;
    std::uint32_t mTailFlame = 0;
    std::uint32_t mCenterFlame = 0;
    std::uint32_t mForkFlame = 0;
    std::uint32_t mDrain = 0;
    std::uint32_t mLeaf = 0;
    std::uint32_t mSandDust = 0;
    std::uint32_t mBubble = 0;
    std::uint32_t mSplash = 0;
    std::uint32_t mScorch = 0;
};
