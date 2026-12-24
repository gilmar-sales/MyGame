#pragma once

#include "MenuSettings.hpp"

#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/Audio/IAudioEngine.hpp>
#include <Frigga/Core/FrameDispatcher.hpp>
#include <Frigga/Input/Input.hpp>
#include <Frigga/Scene/Scene.hpp>
#include <Frigga/Scene/SceneLoader.hpp>
#include <Frigga/Scene/SceneSimulationState.hpp>

#include <Freya/Core/UiContext.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

#include <filesystem>
#include <span>
#include <string_view>

/// Title screen and options, active while Scenes/menu.json is the loaded scene.
class MainMenuSystem: public fr::System
{
  public:
    MainMenuSystem(const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::Scene> &scene,
                   const skr::Arc<fg::AssetRegistry> &assets,
                   const skr::Arc<fg::SceneSimulationState> &simulation,
                   const skr::Arc<fg::Input> &input, const skr::Arc<fg::IAudioEngine> &audio,
                   const skr::Arc<fg::SceneLoader> &loader,
                   const skr::Arc<fg::FrameDispatcher> &dispatcher);

    void Update(float deltaTime) override;

  private:
    enum class Screen
    {
        Title,
        Options,
        Loading,
    };
    enum class Tab
    {
        Display,
        Graphics,
        Audio,
        Controls,
    };

    void loadSettings();
    void saveSettings() const;
    void applySettings();

    void drawTitle(fra::UiContext &ui);
    void drawOptions(fra::UiContext &ui);
    void drawLoading(fra::UiContext &ui);
    /// Label on the left and a drop-down on the right. Returns true when the choice changed.
    bool choiceRow(fra::UiContext &ui, float y, std::string_view id, std::string_view label,
                   std::span<const std::string_view> items, int &selected);

    void quit();

    skr::Arc<fg::Scene>                mScene;
    skr::Arc<fg::AssetRegistry>        mAssets;
    skr::Arc<fg::SceneSimulationState> mSimulation;
    skr::Arc<fg::Input>                mInput;
    skr::Arc<fg::IAudioEngine>         mAudio;
    skr::Arc<fg::SceneLoader>          mLoader;
    skr::Arc<fg::FrameDispatcher>      mDispatcher;

    MenuSettings  mSettings;
    MenuSettings  mDefaults;
    fg::InputMap  mBaseBindings;
    bool          mInitialised   = false;
    bool          mDirty         = false;
    int           mAppliedWidth  = 0;
    int           mAppliedHeight = 0;
    Screen        mScreen        = Screen::Title;
    Tab           mTab           = Tab::Display;
};
