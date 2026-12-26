#include "MainMenuSystem.hpp"

#include <Freya/Advanced.hpp>
#include <Freya/Core/Renderer.hpp>
#include <Frigga/Graphics/GraphicsConfigIO.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    constexpr std::string_view kMenuScene    = "menu.json";
    constexpr std::string_view kGameScene    = "Scenes/Kanto.json";
    constexpr std::string_view kSettingsFile = "settings.cfg";

    constexpr fra::Vec4 kInk {0.075f, 0.13f, 0.21f, 1.f};
    constexpr fra::Vec4 kPanel {0.13f, 0.22f, 0.32f, 0.96f};
    constexpr fra::Vec4 kWhite {1.f};
    constexpr fra::Vec4 kMuted {0.74f, 0.84f, 0.9f, 1.f};
    constexpr fra::Vec4 kGold {1.f, 0.81f, 0.24f, 1.f};

    constexpr float kRowStep = 44.f;

    constexpr std::array<std::string_view, 5> kLevels {"Desligado", "Baixo", "Médio", "Alto", "Ultra"};
    constexpr std::array<std::string_view, 2> kToggle {"Desligado", "Ligado"};
    constexpr std::array<std::string_view, 2> kModes {"Janela", "Tela cheia"};
    constexpr std::array<std::string_view, 5> kPresets {"Personalizado", "Baixo", "Médio", "Alto", "Ultra"};

    template <typename Quality>
    int ToLevel(Quality quality)
    {
        return quality == Quality::Off ? MenuSettings::Off : static_cast<int>(quality) + 1;
    }

    template <typename Quality>
    Quality ToQuality(int level)
    {
        return level == MenuSettings::Off ? Quality::Off : static_cast<Quality>(level - 1);
    }

    /// Level for a graphics.json quality name.
    int LevelFromName(std::string_view name, int fallback)
    {
        constexpr std::array<std::string_view, 5> kNames {"Off", "Low", "Medium", "High", "Ultra"};
        for(int level = 0; level < static_cast<int>(kNames.size()); ++level)
        {
            if(kNames[level] == name)
            {
                return level;
            }
        }
        return fallback;
    }

    std::filesystem::path SettingsPath(const fg::AssetRegistry &assets)
    {
        return assets.ResourcesRoot().parent_path() / kSettingsFile;
    }

    void Text(fra::UiContext &ui, fra::UiRect box, std::string_view text, float size,
              fra::Vec4 color)
    {
        if(ui.Style().font)
        {
            ui.GetDraw()->Text(box, text, *ui.Style().font, size, color);
        }
    }

    bool ButtonAt(fra::UiContext &ui, fra::UiRect box, std::string_view label)
    {
        ui.PushParent(box);
        const bool clicked = ui.Button(label, {box.w, box.h});
        ui.PopParent();
        return clicked;
    }
} // namespace

MainMenuSystem::MainMenuSystem(const skr::Arc<fr::Registry> &registry,
                               const skr::Arc<fg::Scene> &scene,
                               const skr::Arc<fg::AssetRegistry> &assets,
                               const skr::Arc<fg::SceneSimulationState> &simulation,
                               const skr::Arc<fg::Input> &input,
                               const skr::Arc<fg::IAudioEngine> &audio,
                               const skr::Arc<fg::SceneLoader> &loader,
                               const skr::Arc<fg::FrameDispatcher> &dispatcher)
    : fr::System(registry), mScene(scene), mAssets(assets), mSimulation(simulation), mInput(input),
      mAudio(audio), mLoader(loader), mDispatcher(dispatcher)
{
}

void MainMenuSystem::loadSettings()
{
    const auto &renderer = mScene->GetRenderer();
    const auto &window   = mScene->GetWindow();

    // The defaults are what graphics.json booted the game with.
    mSettings.fullscreen   = window->IsFullscreen();
    mSettings.width        = static_cast<int>(window->GetWidth());
    mSettings.height       = static_cast<int>(window->GetHeight());
    mSettings.vsync        = renderer->GetVSync();
    mSettings.shadows      = ToLevel(renderer->GetShadowQuality());
    mSettings.ssao         = ToLevel(renderer->GetSsaoQuality());
    mSettings.bloom        = ToLevel(renderer->GetBloomQuality());
    mSettings.fxaa         = renderer->IsFxaaEnabled();
    mSettings.drawDistance = renderer->GetDrawDistance();

    // The renderer's quality getters do not reflect the boot options, so read the file.
    const auto         root = mAssets->ResourcesRoot().parent_path();
    fg::GraphicsConfig project;
    if(fg::LoadGraphicsConfigFile(root / fg::kGraphicsConfigFileName, project))
    {
        mSettings.shadows = LevelFromName(project.shadowQuality, mSettings.shadows);
        mSettings.ssao    = LevelFromName(project.ssaoQuality, mSettings.ssao);
        mSettings.bloom   = LevelFromName(project.bloomQuality, mSettings.bloom);
    }
    mDefaults      = mSettings;
    mAppliedWidth  = mSettings.width;
    mAppliedHeight = mSettings.height;
    mBaseBindings = mInput->GetBindings();

    if(std::ifstream file(SettingsPath(*mAssets)); file)
    {
        std::ostringstream contents;
        contents << file.rdbuf();
        mSettings.Parse(contents.str());
    }
    // Always applied, so the renderer's own quality state matches what the menu shows.
    mDispatcher->Post([this] { applySettings(); });
}

void MainMenuSystem::saveSettings() const
{
    std::ofstream(SettingsPath(*mAssets), std::ios::trunc) << mSettings.Serialize();
}

/// Must run between frames: several setters rebuild the swapchain or the render targets.
void MainMenuSystem::applySettings()
{
    const auto &renderer = mScene->GetRenderer();
    const auto &window   = mScene->GetWindow();

    renderer->SetVSync(mSettings.vsync);
    if(ToLevel(renderer->GetShadowQuality()) != mSettings.shadows)
    {
        renderer->SetShadowQuality(ToQuality<fra::ShadowQuality>(mSettings.shadows));
    }
    renderer->SetSsaoQuality(ToQuality<fra::SsaoQuality>(mSettings.ssao));
    renderer->SetBloomQuality(ToQuality<fra::BloomQuality>(mSettings.bloom));
    if(renderer->IsFxaaEnabled() != mSettings.fxaa)
    {
        renderer->SetFxaaEnabled(mSettings.fxaa);
    }
    renderer->SetDrawDistance(mSettings.drawDistance);

    mAudio->SetBusVolume("bus:/Master", mSettings.masterVolume);
    mAudio->SetBusVolume("bus:/SFX", mSettings.sfxVolume);

    // Always scale the project bindings, never the previously scaled ones.
    fg::InputMap map = mBaseBindings;
    for(const char *name : {"LookX", "LookY"})
    {
        if(const auto axis = map.axes.find(name); axis != map.axes.end())
        {
            axis->second.scale *= mSettings.sensitivity;
            axis->second.mouseScale *= mSettings.sensitivity;
            if(mSettings.invertY && std::string_view(name) == "LookY")
            {
                axis->second.invertMouse   = !axis->second.invertMouse;
                axis->second.invertGamepad = !axis->second.invertGamepad;
            }
        }
    }
    mInput->LoadBindings(map);

    // Last: the renderer picks up the new size on the next event pump, so nothing above may
    // rebuild the swapchain after the window has already changed.
    if(window->IsFullscreen() != mSettings.fullscreen)
    {
        window->SetFullscreen(mSettings.fullscreen);
    }
    // Only when the choice itself changes: a window the player maximised or resized stays so.
    if(!mSettings.fullscreen &&
       (mSettings.width != mAppliedWidth || mSettings.height != mAppliedHeight))
    {
        mAppliedWidth  = mSettings.width;
        mAppliedHeight = mSettings.height;
        SDL_SetWindowSize(static_cast<SDL_Window *>(window->NativeWindow()), mSettings.width,
                          mSettings.height);
    }
}

bool MainMenuSystem::choiceRow(fra::UiContext &ui, float y, std::string_view id,
                               std::string_view label, std::span<const std::string_view> items,
                               int &selected)
{
    const float x = ui.LogicalSize().x * 0.5f - 300.f;
    Text(ui, {x, y + 4.f, 280.f, 32.f}, label, 20.f, kWhite);
    ui.PushParent({x + 300.f, y, 300.f, 32.f});
    const bool changed = ui.ComboBox(id, items, &selected, {300.f, 32.f});
    ui.PopParent();
    return changed;
}

void MainMenuSystem::drawTitle(fra::UiContext &ui)
{
    auto       &draw = *ui.GetDraw();
    const float h    = ui.LogicalSize().y;
    const float x    = 96.f;

    draw.Rect({x - 40.f, h * 0.5f - 250.f, 440.f, 500.f}, kPanel, 20.f, 3.f, kInk);
    Text(ui, {x, h * 0.5f - 210.f, 360.f, 90.f}, "Pokemon", 72.f, kGold);

    if(ButtonAt(ui, {x, h * 0.5f - 60.f, 360.f, 60.f}, "Jogar") &&
       mLoader->Request(kGameScene, {.minimumSeconds = 0.5f}))
    {
        mScreen = Screen::Loading;
    }
    if(ButtonAt(ui, {x, h * 0.5f + 20.f, 360.f, 60.f}, "Opções"))
    {
        mScreen = Screen::Options;
        mTab    = Tab::Display;
    }
    if(ButtonAt(ui, {x, h * 0.5f + 100.f, 360.f, 60.f}, "Sair"))
    {
        quit();
    }
}

void MainMenuSystem::drawOptions(fra::UiContext &ui)
{
    auto       &draw = *ui.GetDraw();
    const float cx   = ui.LogicalSize().x * 0.5f;
    const float top  = ui.LogicalSize().y * 0.5f - 300.f;
    const float x    = cx - 300.f;

    draw.Rect({cx - 340.f, top, 680.f, 600.f}, kPanel, 20.f, 3.f, kInk);
    Text(ui, {x, top + 20.f, 600.f, 48.f}, "Opções", 38.f, kGold);

    constexpr std::array<std::string_view, 4> kTabs {"Tela", "Gráficos", "Áudio", "Controles"};
    for(int i = 0; i < static_cast<int>(kTabs.size()); ++i)
    {
        const float tx = x + 152.f * static_cast<float>(i);
        if(ButtonAt(ui, {tx, top + 80.f, 144.f, 40.f}, kTabs[i]))
        {
            mTab = static_cast<Tab>(i);
        }
        if(static_cast<int>(mTab) == i)
        {
            draw.Rect({tx, top + 124.f, 144.f, 4.f}, kGold, 2.f);
        }
    }

    const MenuSettings before = mSettings;
    float              y      = top + 148.f;
    // Drop-downs open downwards over later rows, so rows are submitted top to bottom.
    if(mTab == Tab::Display)
    {
        int mode = mSettings.fullscreen ? 1 : 0;
        if(choiceRow(ui, y, "menu_mode", "Modo de exibição", kModes, mode))
        {
            mSettings.fullscreen = mode == 1;
        }
        y += kRowStep;
        if(mSettings.fullscreen)
        {
            Text(ui, {x, y + 4.f, 280.f, 32.f}, "Resolução", 20.f, kMuted);
            Text(ui, {x + 300.f, y + 4.f, 300.f, 32.f}, "A da área de trabalho", 20.f, kMuted);
        }
        else
        {
            std::array<std::string, MenuSettings::kResolutions.size()> names;
            std::array<std::string_view, MenuSettings::kResolutions.size()> views;
            for(std::size_t i = 0; i < names.size(); ++i)
            {
                const auto &r = MenuSettings::kResolutions[i];
                names[i]      = std::to_string(r.width) + " x " + std::to_string(r.height);
                views[i]      = names[i];
            }
            int index = mSettings.ResolutionIndex();
            if(choiceRow(ui, y, "menu_resolution", "Resolução", views, index))
            {
                mSettings.width  = MenuSettings::kResolutions[index].width;
                mSettings.height = MenuSettings::kResolutions[index].height;
            }
        }
        y += kRowStep;
        int vsync = mSettings.vsync ? 1 : 0;
        if(choiceRow(ui, y, "menu_vsync", "Sincronização vertical", kToggle, vsync))
        {
            mSettings.vsync = vsync == 1;
        }
    }
    else if(mTab == Tab::Graphics)
    {
        int preset = mSettings.Preset();
        if(choiceRow(ui, y, "menu_preset", "Qualidade geral", kPresets, preset) && preset > 0)
        {
            mSettings.ApplyPreset(preset);
        }
        y += kRowStep;
        choiceRow(ui, y, "menu_shadows", "Sombras", kLevels, mSettings.shadows);
        y += kRowStep;
        choiceRow(ui, y, "menu_ssao", "Oclusão de ambiente", kLevels, mSettings.ssao);
        y += kRowStep;
        choiceRow(ui, y, "menu_bloom", "Brilho (bloom)", kLevels, mSettings.bloom);
        y += kRowStep;
        int fxaa = mSettings.fxaa ? 1 : 0;
        if(choiceRow(ui, y, "menu_fxaa", "Suavização (FXAA)", kToggle, fxaa))
        {
            mSettings.fxaa = fxaa == 1;
        }
        y += kRowStep;
        ui.PushParent({x, y, 600.f, 40.f});
        ui.SliderFloat("Distância de visão", &mSettings.drawDistance, MenuSettings::kMinDrawDistance,
                       MenuSettings::kMaxDrawDistance, {380.f, 24.f});
        ui.PopParent();
    }
    else if(mTab == Tab::Audio)
    {
        ui.PushParent({x, y, 600.f, 40.f});
        ui.SliderFloat("Volume geral", &mSettings.masterVolume, 0.f, 1.f, {380.f, 24.f});
        ui.PopParent();
        ui.PushParent({x, y + kRowStep + 16.f, 600.f, 40.f});
        ui.SliderFloat("Efeitos sonoros", &mSettings.sfxVolume, 0.f, 1.f, {380.f, 24.f});
        ui.PopParent();
    }
    else
    {
        ui.PushParent({x, y, 600.f, 40.f});
        ui.SliderFloat("Sensibilidade da câmera", &mSettings.sensitivity,
                       MenuSettings::kMinSensitivity, MenuSettings::kMaxSensitivity, {340.f, 24.f});
        ui.PopParent();
        y += kRowStep + 16.f;
        int invert = mSettings.invertY ? 1 : 0;
        if(choiceRow(ui, y, "menu_invert", "Inverter eixo vertical", kToggle, invert))
        {
            mSettings.invertY = invert == 1;
        }
        y += kRowStep + 12.f;
        for(const char *line :
            {"WASD: andar    Shift: correr    Espaço: pular    Ctrl: agachar",
             "1 a 4: golpes (clique confirma, botão direito cancela)    Tab: equipe    B: mochila    E: curar",
             "Clique: lançar Pokémon    Esc: recolher    M: soltar o cursor"})
        {
            Text(ui, {x, y, 600.f, 28.f}, line, 20.f, kMuted);
            y += 34.f;
        }
    }
    mDirty |= !(mSettings == before);

    if(ButtonAt(ui, {x, top + 530.f, 290.f, 48.f}, "Restaurar padrão"))
    {
        mDirty |= !(mSettings == mDefaults);
        mSettings = mDefaults;
    }
    if(ButtonAt(ui, {x + 310.f, top + 530.f, 290.f, 48.f}, "Voltar") ||
       mInput->WasPressed("CancelThrow"))
    {
        mScreen = Screen::Title;
    }

    // Sliders change every frame while dragged; apply once the mouse button is up.
    const bool dragging = (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) != 0;
    if(mDirty && !dragging)
    {
        mDirty = false;
        saveSettings();
        mDispatcher->Post([this] { applySettings(); });
    }
}

void MainMenuSystem::drawLoading(fra::UiContext &ui)
{
    const auto &status = mLoader->Status();
    if(status.phase == fg::SceneLoadPhase::Failed || status.phase == fg::SceneLoadPhase::Idle)
    {
        // Failed (the engine logs the reason), or cancelled by Stop in the Editor.
        mScreen = Screen::Title;
        return;
    }

    auto       &draw = *ui.GetDraw();
    const auto  size = ui.LogicalSize();
    const float x    = size.x * 0.5f - 240.f;
    const float y    = size.y * 0.5f;
    draw.Rect({0.f, 0.f, size.x, size.y}, kInk);
    Text(ui, {x, y - 70.f, 480.f, 60.f}, "Carregando...", 40.f, kWhite);
    draw.Rect({x, y + 10.f, 480.f, 16.f}, kPanel, 8.f);
    if(status.progress > 0.f)
    {
        // Never narrower than its rounded ends.
        draw.Rect({x, y + 10.f, std::max(16.f, 480.f * status.progress), 16.f}, kGold, 8.f);
    }
}

void MainMenuSystem::quit()
{
    // Inside the Editor the window is the Editor itself: stop Play instead of closing it.
    const auto &window = mScene->GetWindow();
    const std::string_view title =
        SDL_GetWindowTitle(static_cast<SDL_Window *>(window->NativeWindow()));
    if(title.starts_with("Frigga"))
    {
        mSimulation->Stop();
    }
    else
    {
        window->Close();
    }
}

void MainMenuSystem::Update(float deltaTime)
{
    if(!mSimulation->IsPlaying() || mScene->GetPath().filename() != kMenuScene)
    {
        if(mScreen == Screen::Loading && mSimulation->IsPlaying())
        {
            mInput->SetCursorLocked(true); // The game has just loaded.
        }
        mScreen = Screen::Title;
        return;
    }
    const auto &renderer = mScene->GetRenderer();
    const auto &window   = mScene->GetWindow();
    if(!renderer || !window)
    {
        return;
    }

    if(!mInitialised)
    {
        mInitialised = true;
        loadSettings();
    }
    mInput->SetCursorLocked(false);

    const auto    viewport = fra::Advanced(*renderer).GetViewportImage();
    std::uint32_t width    = viewport.valid ? viewport.width : window->GetWidth();
    std::uint32_t height   = viewport.valid ? viewport.height : window->GetHeight();
    auto         &ui       = renderer->GetUiContext();
    if(width == 0 || height == 0 || !ui.GetDraw())
    {
        return;
    }

    // The context is shared with the HUD: theme it for this frame only.
    const fra::UiStyle previousStyle = ui.Style();
    auto &vars = ui.Style().vars;
    vars[static_cast<std::size_t>(fra::UiVar::FontSizeSmall)] = 22.f;
    vars[static_cast<std::size_t>(fra::UiVar::Rounding)]      = 8.f;
    auto &colors = ui.Style().colors;
    const auto color = [&colors](fra::UiCol slot, fra::Vec4 value) {
        colors[static_cast<std::size_t>(slot)] = value;
    };
    color(fra::UiCol::Button, {0.2f, 0.33f, 0.47f, 1.f});
    color(fra::UiCol::ButtonHovered, {0.27f, 0.46f, 0.64f, 1.f});
    color(fra::UiCol::ButtonActive, {0.16f, 0.27f, 0.39f, 1.f});
    color(fra::UiCol::FrameBg, kInk);
    color(fra::UiCol::PanelBg, kInk);
    color(fra::UiCol::Text, kWhite);
    color(fra::UiCol::SliderGrab, kGold);
    color(fra::UiCol::CheckMark, kGold);
    color(fra::UiCol::ListSelected, {0.27f, 0.46f, 0.64f, 1.f});
    color(fra::UiCol::FocusRing, kGold);
    if(const auto *font = mAssets->FindFont("Fonts/OpenSans.ttf"))
    {
        ui.Style().font = font;
    }

    ui.Begin(deltaTime, {width, height});
    switch(mScreen)
    {
    case Screen::Title:
        drawTitle(ui);
        break;
    case Screen::Options:
        drawOptions(ui);
        break;
    case Screen::Loading:
        drawLoading(ui);
        break;
    }
    ui.End();
    ui.Style() = previousStyle;
}
