#pragma once

#include "OceanStyle.hpp"
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>
#include <Frigga/Scene/Scene.hpp>
#include <Frigga/Scene/SceneSimulationState.hpp>
#include <Frigga/Scene/SimulationEvents.hpp>
#include <Freya/Core/Renderer.hpp>
#include <Freyr/Freyr.hpp>
#include <filesystem>
#include <optional>

// The scene marker controls the waterline. The renderer is shared across scenes.
class OceanRenderSystem final : public fr::System
{
    using Pass = skr::Arc<fra::ShaderPass<ocean::OceanParams>>;

  public:
    OceanRenderSystem(const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::Scene> &scene,
                      const skr::Arc<fg::AssetRegistry> &assets,
                      const skr::Arc<fg::SceneSimulationState> &simulation)
        : fr::System(registry), mScene(scene), mAssets(assets), mSimulation(simulation)
    {
        // Drop what Play drew; PostUpdate creates it again if the edit scene asks for it.
        mPlayStopped = registry->AddEventListener<fg::PlayStopped>(
            [this](const fg::PlayStopped &) { release(); });
    }

    ~OceanRenderSystem() override { release(); }

    void PostUpdate(float) override
    {
        std::optional<ocean::OceanParams> params;
        const bool playing = mSimulation->IsPlaying();
        mRegistry->CreateMutation()->Each(
            [&](fr::Entity entity, ocean::OceanStyle &style, fg::TransformComponent &) {
                if(!style.enabled || (!playing && !style.renderInEditor) || params) return;
                auto &water = params.emplace();
                ocean::ApplyStyle(style, water);
                water.seaLevel = fg::TransformUtil::GetWorldPose(*mRegistry, entity).position.y;
            });
        const auto &renderer = mScene->GetRenderer();
        if(!params || renderer != mRenderer)
            release();
        if(!params || !renderer || !mAssets)
            return;
        // Retried until it works: pass creation can fail while the renderer is not ready.
        if(!mSea)
        {
            mRenderer = renderer;
            create();
        }
        if(mSea && mUnderwater)
            mSea->params = mUnderwater->params = *params;
    }

  private:
    void create()
    {
        const auto root = std::filesystem::absolute(mAssets->ResourcesRoot() / "Shaders/Ocean");
        const auto vertex = root / "sea.vert.spv";
        const auto fragment = root / "sea.frag.spv";
        const auto underwater = root / "underwater.frag.spv";
        if(!exists(vertex) || !exists(fragment) || !exists(underwater))
            return;

        mSea = mRenderer->CreatePass<ocean::OceanParams>({
            .name = "Kanto Sea",
            .vertex = vertex.generic_string(),
            .fragment = fragment.generic_string(),
            .geometry = fra::CameraGrid{.spacing = 0.35f, .extent = 3000.f, .cells = 384},
            .stage = fra::PassStage::AfterLighting,
            .depth = fra::PassDepth::TestWrite,
            .readsScene = true,
            .writesVelocity = true,
        });
        if(!mSea) return;
        mUnderwater = mRenderer->CreatePass<ocean::OceanParams>({
            .name = "Kanto Underwater",
            .fragment = underwater.generic_string(),
            .stage = fra::PassStage::AfterTransparency,
            .depth = fra::PassDepth::TestWrite,
            .readsScene = true,
        });
        if(!mUnderwater)
        {
            mRenderer->RemovePass(mSea);
            mSea = {};
            return;
        }
    }

    void release()
    {
        if(mUnderwater) mRenderer->RemovePass(mUnderwater);
        if(mSea) mRenderer->RemovePass(mSea);
        mUnderwater = {};
        mSea = {};
        mRenderer = {};
    }

    skr::Arc<fg::Scene> mScene;
    skr::Arc<fg::AssetRegistry> mAssets;
    skr::Arc<fg::SceneSimulationState> mSimulation;
    skr::Arc<fr::ListenerHandle> mPlayStopped;
    skr::Arc<fra::Renderer> mRenderer;
    Pass mSea, mUnderwater;
};
