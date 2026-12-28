#pragma once

#include <Frigga/Macro.hpp>
#include <Frigga/Physics/Physics.hpp>
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Freya/Asset/TexturePool.hpp>
#include <Freya/Core/PostProcess.hpp>
#include <Freya/Core/ShaderPass.hpp>
#include <array>
#include <Freya/Compute/ComputeContext.hpp>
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
    // Scalar layout in Shaders/Post/flamethrower.frag.
    struct FireJets
    {
        struct Jet { fra::Vec4 originAge, axisReach, shape; };
        std::array<Jet, 8> jets {};
        std::array<fra::Vec4, 24> embers {}; // world center and heat radius
        std::uint32_t count = 0;
        std::uint32_t emberCount = 0;
    };
    skr::Arc<fra::Renderer> mJetRenderer;
    skr::Arc<fra::ShaderPass<FireJets>> mFirePass;
    std::uint32_t mHeadbutt = 0;
    std::uint32_t mSpeed = 0;
    std::uint32_t mJet = 0;
    std::uint32_t mClaw = 0;
    skr::Arc<fra::PostProcess> mTailHeat;
    bool mReverseZ = false;
    skr::Arc<fra::ComputeShader> mFireShader;
    skr::Arc<fra::ComputeImage> mFireImage;
    std::uint32_t mFireTexture = 0;
    skr::Arc<fra::ComputeShader> mMoveShader;
    skr::Arc<fra::ComputeImage> mMoveImage;
    std::uint32_t mMoveTexture = 0;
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
