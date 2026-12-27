#pragma once

#include "MenuSettings.hpp"
#include "map/MapUi.hpp"

#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/Audio/IAudioEngine.hpp>
#include <Frigga/Core/FrameDispatcher.hpp>
#include <Frigga/Input/Input.hpp>
#include <Frigga/Scene/Scene.hpp>
#include <Frigga/Scene/SceneLoader.hpp>
#include <Frigga/Scene/SceneSimulationState.hpp>

#include <Freya/Asset/TexturePool.hpp>
#include <Freya/Core/UiContext.hpp>
#include <Freya/Events/EventManager.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

#include <Freyr/Core/SystemManager.hpp>

#include <filesystem>
#include <span>
#include <string_view>

/// Title screen and options on Scenes/menu.json; pause menu and map of Scenes/Kanto.json.
class MainMenuSystem: public fr::System
{
  public:
    MainMenuSystem(const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::Scene> &scene,
                   const skr::Arc<fg::AssetRegistry> &assets,
                   const skr::Arc<fg::SceneSimulationState> &simulation,
                   const skr::Arc<fg::Input> &input, const skr::Arc<fg::IAudioEngine> &audio,
                   const skr::Arc<fg::SceneLoader> &loader,
                   const skr::Arc<fg::FrameDispatcher> &dispatcher,
                   const skr::Arc<fr::SystemManager> &systems,
                   const skr::Arc<fra::TexturePool> &textures,
                   const skr::Arc<fra::EventManager> &events);
    ~MainMenuSystem() override;

    void Update(float deltaTime) override;

  private:
    enum class Screen
    {
        Title,
        Options,
        Loading,
        Pause,
        Map,
    };
    /// Reports the release of a key that was pressed after the latch was armed.
    struct KeyLatch
    {
        bool held    = true;
        bool pressed = false;

        bool Released(bool down)
        {
            pressed |= down && !held;
            held = down;
            const bool released = pressed && !down;
            pressed &= !released;
            return released;
        }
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

    void drawPause(fra::UiContext &ui);
    void pause();
    void resume();
    void freezeGameplay(bool frozen);
    bool pauseKeyDown() const;
    bool partyBusy();
    bool bagOpen();
    void playing(float deltaTime);
    void openMap(bool fromPause);
    void updateMap(fra::UiContext &ui, float deltaTime);
    fra::Vec2 pointer(fra::UiContext &ui);
    /// Where "back" leads from the options.
    [[nodiscard]] Screen homeScreen() const;

    void quit();

    skr::Arc<fg::Scene>                mScene;
    skr::Arc<fg::AssetRegistry>        mAssets;
    skr::Arc<fg::SceneSimulationState> mSimulation;
    skr::Arc<fg::Input>                mInput;
    skr::Arc<fg::IAudioEngine>         mAudio;
    skr::Arc<fg::SceneLoader>          mLoader;
    skr::Arc<fg::FrameDispatcher>      mDispatcher;
    skr::Arc<fr::SystemManager>        mSystems;
    skr::Arc<fra::TexturePool>         mTextures;
    skr::Arc<fra::EventManager>        mEvents;
    fra::EventSubscription             mWheelSubscription {};
    map::MapUi                         mMap;
    float                              mWheel = 0.f;
    fra::Vec2                          mPointer {0.f, 0.f};
    KeyLatch                           mBackKey;
    KeyLatch                           mMapKey;
    bool                               mMapFromPause = false;

    MenuSettings  mSettings;
    MenuSettings  mDefaults;
    fg::InputMap  mBaseBindings;
    bool          mInitialised   = false;
    bool          mDirty         = false;
    int           mAppliedWidth  = 0;
    int           mAppliedHeight = 0;
    Screen        mScreen        = Screen::Title;
    Tab           mTab           = Tab::Display;

    bool mPaused            = false; ///< Paused by this menu.
    bool mFrozen            = false;
    bool mBack              = false;
    bool mPartyBusy         = false;
    bool mRestoreCursorLock = false;
};
