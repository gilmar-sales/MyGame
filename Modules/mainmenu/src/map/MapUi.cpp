#include "MapUi.hpp"

#include "components/Inventory.hpp"
#include "components/PokemonComponents.hpp"
#include "components/TrainerComponents.hpp"
#include "systems/HealingMachine.hpp"
#include "ui/HudTheme.hpp"

#include <Frigga/ECS/Components/CameraComponent.hpp>
#include <Frigga/ECS/Components/LayerComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>

namespace map
{
    namespace
    {
        using namespace HudTheme;

        constexpr std::string_view kTownLayer = "Town Positions";
        constexpr float            kWildRange = 50.f;
        constexpr float            kItemRange = 70.f;

        constexpr std::array<std::string_view, 5> kPinNames {"Bandeira", "Favorito", "Perigo", "Item",
                                                             "Pokémon"};
        constexpr std::array<Glyph, 5> kPinGlyphs {Glyph::Flag, Glyph::Star, Glyph::Danger,
                                                   Glyph::Item, Glyph::Pokemon};
        constexpr std::array<fra::Vec4, 5> kPinColors {{{.93f, .29f, .33f, 1.f},
                                                        {.93f, .66f, .09f, 1.f},
                                                        {.86f, .38f, .10f, 1.f},
                                                        {.30f, .45f, .90f, 1.f},
                                                        {.07f, .60f, .48f, 1.f}}};
        constexpr std::array<std::string_view, 6> kCategoryNames {
            "Cidades", "Construções", "Cura", "Pokémon selvagens", "Itens", "Meus marcadores"};
        constexpr fra::Vec4 kPlaceColor {.25f, .29f, .42f, 1.f};
        constexpr fra::Vec4 kBuildingColor {.80f, .45f, .36f, 1.f};
        constexpr fra::Vec4 kHealColor {.92f, .27f, .45f, 1.f};

        struct Building
        {
            std::string_view entity;
            std::string_view label;
        };
        constexpr std::array<Building, 10> kBuildings {{{"Casa", "Casa"},
                                                        {"Celeiro", "Celeiro"},
                                                        {"Estufa", "Estufa"},
                                                        {"Mercado", "Mercado"},
                                                        {"Silo", "Silo"},
                                                        {"Loja", "Loja"},
                                                        {"Lanchonete", "Lanchonete"},
                                                        {"Taverna", "Taverna"},
                                                        {"LaboratorioOak", "Laboratório do Oak"},
                                                        {"EntradaCidade", "Entrada da cidade"}}};

        float Gap(fra::Vec2 a, fra::Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

        fra::Vec2 Flat(fra::Vec3 v, fra::Vec2 fallback)
        {
            const float length = std::hypot(v.x, v.z);
            return length < 1e-4f ? fallback : fra::Vec2 {v.x / length, v.z / length};
        }

        /// Screen rotation of an upward glyph that should point along the world direction.
        float ScreenAngle(const Projection &view, fra::Vec2 forward)
        {
            const fra::Vec2 d = view.ToScreen(view.world + forward) - view.screen;
            return std::atan2(d.x, -d.y);
        }

        void Centered(fra::UiDraw &draw, const fra::UiStyle &style, fra::Vec2 at, std::string_view text,
                      float size, fra::Vec4 color)
        {
            if(!style.font) return;
            const float width = TextWidth(*style.font, text, size);
            draw.Text({at.x - width / 2.f, at.y, 0.f, size}, text, *style.font, size, color, 0.f,
                      kTextWeight, color);
        }

        /// A label on its own small surface, readable over any scenery.
        void Chip(fra::UiDraw &draw, const fra::UiStyle &style, fra::Vec2 at, std::string_view text,
                  float size)
        {
            if(!style.font || text.empty()) return;
            const float width = TextWidth(*style.font, text, size) + 24.f;
            Card(draw, {at.x - width / 2.f, at.y, width, size + 14.f}, (size + 14.f) / 2.f);
            Centered(draw, style, {at.x, at.y + 6.f}, text, size, kInk);
        }

        bool ButtonAt(fra::UiContext &ui, fra::UiRect box, std::string_view label, bool on = false)
        {
            if(on) ui.SetNextVariant("primary");
            ui.PushParent(box);
            const bool clicked = ui.Button(label, {box.w, box.h});
            ui.PopParent();
            return clicked;
        }
    } // namespace

    void MapUi::Bind(fra::TexturePool *textures, std::filesystem::path file)
    {
        mArt.Bind(textures);
        if(mLoaded) return;
        mLoaded = true;
        mFile   = std::move(file);
        if(std::ifstream in(mFile); in)
        {
            std::ostringstream contents;
            contents << in.rdbuf();
            mState.Parse(contents.str());
        }
    }

    void MapUi::Save()
    {
        if(!mDirty || mFile.empty()) return;
        std::ofstream(mFile, std::ios::trunc) << mState.Serialize();
        mDirty    = false;
        mSaveTime = 0.f;
    }

    void MapUi::Leave()
    {
        Save();
        mWorld.clear();
        mPlayer = mTrainer = {};
        mHasSelection = false;
        mNoticeTime   = 0.f;
    }

    void MapUi::CycleZoom()
    {
        mState.zoom = (mState.zoom + 1) % MapState::kSteps;
        changed();
    }

    bool MapUi::Gather(fr::Registry &registry, float deltaTime)
    {
        mArt.Collect();
        mPlayer = mTrainer = {};
        mWorld.clear();
        if(!mArt.Update(registry)) return false;
        if(!mArt.Fog().IsValid()) mFogStale = true;

        fr::Entity player = fr::NullEntity;
        registry.CreateMutation()->Each([&](fr::Entity entity, fg::NameComponent &name) {
            if(name.name == "Player") player = entity;
        });
        const auto actor = [&](fr::Entity entity) {
            const auto pose = fg::TransformUtil::GetWorldPose(registry, entity);
            // Character meshes face +Z.
            return Actor {true, {pose.position.x, pose.position.z},
                          Flat(pose.rotation * fra::Vec3 {0.f, 0.f, 1.f}, {0.f, 1.f})};
        };
        if(player == fr::NullEntity) return false;
        mPlayer = actor(player);
        registry.CreateMutation()->Each([&](fr::Entity entity, TrainerTag &) {
            if(entity != player) mTrainer = actor(entity);
        });

        registry.CreateMutation()->Each([&](fr::Entity entity, fg::CameraComponent &camera) {
            if(!camera.primary) return;
            const auto pose = fg::TransformUtil::GetWorldPose(registry, entity);
            mCameraPosition = pose.position;
            mCameraRotation = pose.rotation;
            mCameraFov      = camera.fovDegrees;
            mCameraForward  = Flat(pose.rotation * fra::Vec3 {0.f, 0.f, -1.f}, mCameraForward);
        });

        const auto at = [&](fr::Entity entity) {
            const auto pose = fg::TransformUtil::GetWorldPose(registry, entity);
            return fra::Vec2 {pose.position.x, pose.position.z};
        };
        registry.CreateMutation()->Each(
            [&](fr::Entity entity, fg::LayerComponent &layer, fg::NameComponent &name) {
                if(layer.layer == kTownLayer)
                    mWorld.push_back({Category::Place, Glyph::Town, kPlaceColor, at(entity), name.name});
            });
        registry.CreateMutation()->Each([&](fr::Entity entity, fg::NameComponent &name) {
            for(const auto &building : kBuildings)
            {
                if(name.name == building.entity)
                    mWorld.push_back({Category::Building, Glyph::House, kBuildingColor, at(entity),
                                      std::string(building.label)});
            }
        });
        registry.CreateMutation()->Each([&](fr::Entity entity, HealingMachine &) {
            mWorld.push_back({Category::Healing, Glyph::Cross, kHealColor, at(entity), "Centro de cura"});
        });
        registry.CreateMutation()->Each([&](fr::Entity entity, ItemPickup &) {
            if(const auto p = at(entity); Gap(p, mPlayer.position) < kItemRange)
                mWorld.push_back({Category::Item, Glyph::Item, kPinColors[3], p, "Item"});
        });
        registry.CreateMutation()->Each(
            [&](fr::Entity entity, WildPokemonAI &wild, PokemonVitals &vitals) {
                if(entity == player || vitals.knockedOut) return;
                const auto p = at(entity);
                if(Gap(p, mPlayer.position) >= kWildRange) return;
                const bool aggressive = wild.personality == 0;
                mWorld.push_back({Category::Wild, aggressive ? Glyph::Danger : Glyph::Pokemon,
                                  aggressive ? kPinColors[0] : kPinColors[2], p,
                                  aggressive ? "Pokémon agressivo" : "Pokémon selvagem"});
            });

        if(mState.explored.Reveal(mPlayer.position.x, mPlayer.position.y))
        {
            mFogStale = true;
            changed();
        }
        mFogTime += deltaTime;
        if(mFogStale && (mFogTime > .5f || !mArt.Fog().IsValid()))
        {
            mArt.PaintFog(mState.explored);
            mFogStale = false;
            mFogTime  = 0.f;
        }

        if(mState.waypoint.active)
        {
            const std::string label = mState.waypoint.label;
            if(mState.Arrive(mPlayer.position.x, mPlayer.position.y))
            {
                mNotice     = "Você chegou: " + label;
                mNoticeTime = 3.f;
                changed();
            }
        }
        mNoticeTime = std::max(0.f, mNoticeTime - deltaTime);
        mSaveTime += deltaTime;
        if(mSaveTime > 5.f) Save();
        return true;
    }

    std::vector<MapUi::Marker> MapUi::visibleMarkers()
    {
        std::vector<Marker> markers;
        for(const Marker &marker : mWorld)
        {
            const bool hidden = mState.fog && !mState.explored.Seen(marker.position.x, marker.position.y);
            if(mState.Shows(marker.category) && !hidden) markers.push_back(marker);
        }
        if(mState.Shows(Category::Pin))
        {
            for(int i = 0; i < static_cast<int>(mState.pins.size()); ++i)
            {
                const Pin &pin  = mState.pins[i];
                const auto type = static_cast<std::size_t>(pin.type);
                markers.push_back({Category::Pin, kPinGlyphs[type], kPinColors[type], {pin.x, pin.z},
                                   std::string(kPinNames[type]), i});
            }
        }
        return markers;
    }

    bool MapUi::followed(const Marker &marker) const
    {
        const Waypoint &w = mState.waypoint;
        if(!w.active) return false;
        if(marker.pin >= 0 || w.pin >= 0) return marker.pin == w.pin;
        return Gap(marker.position, {w.x, w.z}) < .5f;
    }

    std::string MapUi::placeName() const
    {
        const Marker *best     = nullptr;
        float         distance = 110.f;
        for(const Marker &marker : mWorld)
        {
            if(marker.category != Category::Place) continue;
            if(const float d = Gap(marker.position, mPlayer.position); d < distance)
            {
                distance = d;
                best     = &marker;
            }
        }
        return best ? best->label : std::string {};
    }

    void MapUi::glyph(fra::UiDraw &draw, fra::Vec2 at, float side, Glyph which, fra::Vec4 color,
                      float radians)
    {
        fra::UiMaterial material;
        material.tint = color;
        fra::UiPose pose;
        pose.radians = radians;
        draw.Sprite({at.x - side / 2.f, at.y - side / 2.f, side, side}, mArt.Icon(which), material, pose);
    }

    void MapUi::badge(fra::UiDraw &draw, fra::Vec2 at, float radius, Glyph which, fra::Vec4 color,
                      float alpha)
    {
        const fra::UiRect circle {at.x - radius, at.y - radius, 2.f * radius, 2.f * radius};
        draw.Shadow(circle, radius, 4.f, {kShadow.x, kShadow.y, kShadow.z, .35f * alpha}, {0.f, 2.f});
        draw.Rect(circle, {color.x, color.y, color.z, alpha}, radius, 2.f, {1.f, 1.f, 1.f, alpha});
        glyph(draw, at, radius * 1.25f, which, {1.f, 1.f, 1.f, alpha});
    }

    void MapUi::actors(fra::UiDraw &draw, const Projection &view, float scale)
    {
        if(mTrainer.present)
        {
            badge(draw, view.ToScreen(mTrainer.position), 9.f * scale, Glyph::Pokemon, kPlaceColor);
        }
        if(!mPlayer.present) return;
        const fra::Vec2 at = view.ToScreen(mPlayer.position);
        glyph(draw, at, 90.f * scale, Glyph::Cone, {1.f, 1.f, 1.f, .9f}, ScreenAngle(view, mCameraForward));
        const float heading = ScreenAngle(view, mPlayer.forward);
        glyph(draw, at, 32.f * scale, Glyph::Arrow, kWhite, heading);
        glyph(draw, at, 22.f * scale, Glyph::Arrow, kAccent, heading);
    }

    void MapUi::DrawHud(fra::UiContext &ui, const fra::UiStyle &style)
    {
        if(!ui.GetDraw() || !mPlayer.present) return;
        drawWorldMarker(ui, style);
        if(mState.visible) drawMinimap(ui, style);
    }

    void MapUi::drawMinimap(fra::UiContext &ui, const fra::UiStyle &style)
    {
        auto       &draw    = *ui.GetDraw();
        const float side    = mState.MinimapDiameter();
        const float radius  = side / 2.f;
        const float opacity = mState.MinimapOpacity();
        const float range   = mState.MinimapRange();
        Projection  view;
        view.world          = mPlayer.position;
        view.screen         = {ui.LogicalSize().x - 30.f - radius, 30.f + radius};
        view.pixelsPerMeter = radius / range;
        view.angle          = mState.northUp ? 0.f : HeadingUpAngle(mCameraForward);

        const fra::UiRect circle {view.screen.x - radius, view.screen.y - radius, side, side};
        const fra::UiRect frame {circle.x - 7.f, circle.y - 7.f, side + 14.f, side + 14.f};
        draw.Shadow(frame, frame.w / 2.f, 10.f, kShadow, {0.f, 4.f});
        Surface(draw, frame, frame.w / 2.f);
        draw.Rect(circle, {kSea.x, kSea.y, kSea.z, opacity}, radius);

        const fra::Vec2 low  = mArt.Area().Uv(mPlayer.position - fra::Vec2 {range, range});
        const fra::Vec2 high = mArt.Area().Uv(mPlayer.position + fra::Vec2 {range, range});
        fra::UiMaterial material;
        material.mask = fra::UiMask::Ellipse;
        material.tint = {1.f, 1.f, 1.f, opacity};
        fra::UiPose pose;
        pose.radians = view.angle;
        draw.Sprite(circle, {mArt.Ground(), {low.x, low.y, high.x, high.y}}, material, pose);
        if(mState.fog && mArt.Fog().IsValid())
        {
            material.tint = {1.f, 1.f, 1.f, 1.f};
            draw.Sprite(circle, {mArt.Fog(), {low.x, low.y, high.x, high.y}}, material, pose);
        }

        const Marker *target = nullptr;
        const auto    markers = visibleMarkers();
        for(const Marker &marker : markers)
        {
            if(followed(marker))
            {
                target = &marker;
                continue;
            }
            const fra::Vec2 at = view.ToScreen(marker.position);
            if(Gap(at, view.screen) < radius - 11.f)
                badge(draw, at, marker.category == Category::Wild ? 8.f : 10.f, marker.glyph,
                      marker.color);
        }
        actors(draw, view, 1.f);

        // The destination stays on the rim while out of range, even with its category hidden.
        if(const Waypoint &w = mState.waypoint; w.active)
        {
            const auto [at, outside] = ClampToCircle(view.screen, view.ToScreen({w.x, w.z}), radius - 6.f);
            const float pulse = outside ? 13.f : 14.f;
            draw.Rect({at.x - pulse - 3.f, at.y - pulse - 3.f, 2.f * pulse + 6.f, 2.f * pulse + 6.f},
                      {0.f, 0.f, 0.f, 0.f}, pulse + 3.f, 3.f, kGold);
            badge(draw, at, 11.f, target ? target->glyph : Glyph::Flag,
                  target ? target->color : kPinColors[0]);
        }

        // North, on the rim.
        const fra::Vec2 north = view.ToScreen(view.world + fra::Vec2 {0.f, -range}) - view.screen;
        const fra::Vec2 n     = view.screen + north * ((radius + 1.f) / radius);
        draw.Rect({n.x - 11.f, n.y - 11.f, 22.f, 22.f}, kInk, 11.f, 2.f, kWhite);
        Centered(draw, style, {n.x, n.y - 8.f}, "N", 15.f, kWhite);

        float y = circle.y + side + 18.f;
        if(const std::string place = placeName(); !place.empty())
        {
            Chip(draw, style, {view.screen.x, y}, place, 18.f);
            y += 38.f;
        }
        if(const Waypoint &w = mState.waypoint; w.active)
        {
            const float distance = Gap(mPlayer.position, {w.x, w.z});
            Chip(draw, style, {view.screen.x, y}, w.label + "  " + FormatDistance(distance), 17.f);
            y += 37.f;
        }
        if(mNoticeTime > 0.f) Chip(draw, style, {view.screen.x - 30.f, y}, mNotice, 17.f);
        Chip(draw, style, {circle.x + 4.f, circle.y + side - 30.f}, "M", 15.f);
    }

    void MapUi::drawWorldMarker(fra::UiContext &ui, const fra::UiStyle &style)
    {
        const Waypoint &w = mState.waypoint;
        if(!w.active) return;
        auto           &draw = *ui.GetDraw();
        const fra::Vec2 size = ui.LogicalSize();
        const fra::Vec2 c    = size * .5f;
        const fra::Vec3 target {w.x, mArt.Height(w.x, w.z) + 2.5f, w.z};
        const auto      v     = fra::Inverse(mCameraRotation) * (target - mCameraPosition);
        const float     focal = c.y / std::tan(fra::Radians(mCameraFov) * .5f);

        fra::Vec2 at;
        if(v.z < -.1f)
        {
            at = c + fra::Vec2 {v.x, -v.y} * (focal / -v.z);
        }
        else
        {
            // Behind: push it past the edge on the side to turn towards.
            at = c + fra::Vec2 {v.x >= 0.f ? size.x : -size.x, c.y * .5f};
        }
        at = {std::clamp(at.x, 60.f, size.x - 60.f), std::clamp(at.y, 70.f, size.y - 260.f)};
        badge(draw, at, 16.f, Glyph::Flag, kPinColors[0], .95f);
        Chip(draw, style, {at.x, at.y + 24.f},
             FormatDistance(Gap(mPlayer.position, {w.x, w.z})), 16.f);
    }

    void MapUi::Open()
    {
        mFitted         = false;
        mHasSelection   = false;
        mDragging       = false;
        mPressedOnMap   = false;
        mKeyboardCursor = false;
        // Whatever is held while opening is not a new press.
        mPrimary = mSecondary = mPlace = mRemove = mFollow = mCenter = true;
    }

    bool MapUi::DrawExpanded(fra::UiContext &ui, const MapInput &input, float deltaTime)
    {
        auto &draw = *ui.GetDraw();
        mArt.Collect();
        const fra::Vec2   size = ui.LogicalSize();
        const fra::UiRect card {40.f, 40.f, size.x - 80.f, size.y - 80.f};
        const fra::UiRect area {card.x + 24.f, card.y + 76.f, card.w - 408.f, card.h - 100.f};
        const fra::UiRect panel {area.x + area.w + 20.f, area.y, 340.f, area.h};

        Card(draw, card, 28.f);
        Text(draw, ui.Style(), {card.x + 28.f, card.y + 22.f, 300.f, 44.f}, "Mapa", 34.f, kInk);
        Text(draw, ui.Style(), {card.x + 150.f, card.y + 36.f, card.w - 190.f, 26.f},
             "Clique: marcar ou escolher    Botão direito: apagar    Arraste: mover    Scroll: zoom    "
             "F: seguir    C: centralizar    M / Esc: fechar",
             17.f, kMuted);

        const Bounds &bounds  = mArt.Area();
        const float   minimum = std::min(area.w, area.h) / bounds.Size().x;
        constexpr float kMaximum = 8.f;
        const fra::Vec2 middle {area.x + area.w / 2.f, area.y + area.h / 2.f};
        if(!mFitted)
        {
            mFitted             = true;
            mView               = {};
            mView.world         = mPlayer.position;
            mView.screen        = middle;
            mView.pixelsPerMeter = std::max(minimum, 1.6f);
        }
        mView.screen = middle;

        const auto pressed = [](bool now, bool &before) {
            const bool edge = now && !before;
            before          = now;
            return edge;
        };
        const bool wasPrimary = mPrimary;
        const bool click      = pressed(input.primary, mPrimary);
        const bool release    = wasPrimary && !input.primary;
        const bool erase      = pressed(input.secondary, mSecondary);
        const bool place      = pressed(input.place, mPlace);
        const bool remove     = pressed(input.remove, mRemove);
        const bool follow     = pressed(input.follow, mFollow);
        const bool center     = pressed(input.center, mCenter);

        const fra::UiRect zoomIn {area.x + area.w - 56.f, area.y + 12.f, 44.f, 44.f};
        const fra::UiRect zoomOut {zoomIn.x, zoomIn.y + 52.f, 44.f, 44.f};
        const bool overMap = area.Contains(input.mouse.x, input.mouse.y) &&
                             !zoomIn.Contains(input.mouse.x, input.mouse.y) &&
                             !zoomOut.Contains(input.mouse.x, input.mouse.y);
        if(Gap(input.mouse, mLastMouse) > 2.f || input.primary) mKeyboardCursor = false;
        mLastMouse = input.mouse;

        // Move and zoom.
        if(input.pan.x != 0.f || input.pan.y != 0.f)
        {
            mView.world += input.pan * (700.f * deltaTime / mView.pixelsPerMeter);
            mKeyboardCursor = true;
        }
        float     factor = std::pow(1.2f, input.wheel) * std::pow(3.f, input.zoom * deltaTime);
        fra::Vec2 anchor = input.wheel != 0.f && overMap ? input.mouse : middle;
        if(click && zoomIn.Contains(input.mouse.x, input.mouse.y)) factor *= 1.4f;
        if(click && zoomOut.Contains(input.mouse.x, input.mouse.y)) factor /= 1.4f;
        if(factor != 1.f)
            mView.ZoomAt(anchor, std::clamp(mView.pixelsPerMeter * factor, minimum, kMaximum));
        if(center) mView.world = mPlayer.position;

        if(click && overMap)
        {
            mPressedOnMap = true;
            mDragging     = false;
            mPressAt      = input.mouse;
        }
        if(mPressedOnMap && input.primary)
        {
            mDragging |= Gap(input.mouse, mPressAt) > 6.f;
            if(mDragging)
            {
                mView.world = mView.ToWorld(middle - (input.mouse - mPressAt));
                mPressAt    = input.mouse;
            }
        }
        mView.world = {std::clamp(mView.world.x, bounds.min.x, bounds.max.x),
                       std::clamp(mView.world.y, bounds.min.y, bounds.max.y)};

        // Ground: only the part of the texture inside the view, as it repeats outside.
        draw.Rect(area, kSea, 16.f);
        const fra::Vec2 first = mView.ToScreen(bounds.min), last = mView.ToScreen(bounds.max);
        const float     left = std::max(area.x, first.x), top = std::max(area.y, first.y);
        const float     right = std::min(area.x + area.w, last.x), bottom = std::min(area.y + area.h, last.y);
        if(right > left && bottom > top)
        {
            const fra::Vec2 low  = bounds.Uv(mView.ToWorld({left, top}));
            const fra::Vec2 high = bounds.Uv(mView.ToWorld({right, bottom}));
            fra::UiImageOpts opts;
            opts.uvRect = {low.x, low.y, high.x, high.y};
            draw.Image({left, top, right - left, bottom - top}, mArt.Ground(), opts);
            if(mState.fog && mArt.Fog().IsValid())
                draw.Image({left, top, right - left, bottom - top}, mArt.Fog(), opts);
        }

        const auto markers = visibleMarkers();
        const fra::Vec2 cursor = mKeyboardCursor ? middle : input.mouse;
        const Marker *hovered  = nullptr;
        float         nearest  = 18.f;
        for(const Marker &marker : markers)
        {
            const float d = Gap(mView.ToScreen(marker.position), cursor);
            if(d <= nearest && (overMap || mKeyboardCursor))
            {
                nearest = d;
                hovered = &marker;
            }
        }

        const auto inside = [&](fra::Vec2 p, float margin) {
            return p.x > area.x + margin && p.x < area.x + area.w - margin && p.y > area.y + margin &&
                   p.y < area.y + area.h - margin;
        };
        draw.PushClip(area);
        for(const Marker &marker : markers)
        {
            const fra::Vec2 at = mView.ToScreen(marker.position);
            if(!inside(at, 4.f)) continue;
            const float radius = &marker == hovered ? 16.f : 13.f;
            if(followed(marker))
                draw.Rect({at.x - radius - 5.f, at.y - radius - 5.f, 2.f * radius + 10.f, 2.f * radius + 10.f},
                          {0.f, 0.f, 0.f, 0.f}, radius + 5.f, 4.f, kGold);
            badge(draw, at, radius, marker.glyph, marker.color);
        }
        // Town names go on top: icons around a town would cover them.
        for(const Marker &marker : markers)
        {
            const fra::Vec2 at = mView.ToScreen(marker.position);
            if(marker.category == Category::Place && inside(at, 4.f))
                Chip(draw, ui.Style(), {at.x, at.y + 18.f}, marker.label, 16.f);
        }
        if(const Waypoint &w = mState.waypoint; w.active)
        {
            // A dashed line from the player to the destination.
            const fra::Vec2 from = mView.ToScreen(mPlayer.position), to = mView.ToScreen({w.x, w.z});
            const float     length = Gap(from, to);
            for(float d = 22.f; d < length - 20.f && d < 6000.f; d += 18.f)
                draw.Line(from + (to - from) * (d / length),
                          from + (to - from) * (std::min(d + 9.f, length) / length), 4.f, kInk);
        }
        actors(draw, mView, 1.3f);
        draw.PopClip();

        // Scale bar, zoom buttons and the cursor of keys and gamepad.
        const float meters = NiceDistance(140.f / mView.pixelsPerMeter);
        const float bar    = meters * mView.pixelsPerMeter;
        Card(draw, {area.x + 12.f, area.y + area.h - 52.f, bar + 28.f, 40.f}, 12.f);
        draw.Rect({area.x + 26.f, area.y + area.h - 24.f, bar, 4.f}, kInk, 2.f);
        Text(draw, ui.Style(), {area.x + 26.f, area.y + area.h - 47.f, 120.f, 22.f},
             FormatDistance(meters), 15.f, kInk);
        for(const auto &[box, label] : {std::pair {zoomIn, "+"}, std::pair {zoomOut, "-"}})
        {
            Card(draw, box, 14.f);
            Centered(draw, ui.Style(), {box.x + 22.f, box.y + 8.f}, label, 26.f, kInk);
        }
        if(mKeyboardCursor)
        {
            draw.Rect({middle.x - 14.f, middle.y - 14.f, 28.f, 28.f}, {0.f, 0.f, 0.f, 0.f}, 14.f, 3.f, kInk);
            draw.Rect({middle.x - 3.f, middle.y - 3.f, 6.f, 6.f}, kInk, 3.f);
        }
        if(hovered)
        {
            const fra::Vec2 at = mView.ToScreen(hovered->position);
            Chip(draw, ui.Style(), {at.x, at.y - 46.f},
                 hovered->label + "  " + FormatDistance(Gap(mPlayer.position, hovered->position)), 16.f);
        }

        // Pick, mark and erase.
        const bool tapped = release && mPressedOnMap && !mDragging && overMap;
        if(release) mPressedOnMap = mDragging = false;
        if(tapped || place)
        {
            if(hovered)
            {
                mSelected     = *hovered;
                mHasSelection = true;
            }
            else
            {
                const fra::Vec2 p = mView.ToWorld(tapped ? input.mouse : middle);
                if(mState.AddPin({mPinType, p.x, p.y}))
                {
                    if(!mState.Shows(Category::Pin)) mState.Toggle(Category::Pin);
                    const auto type = static_cast<std::size_t>(mPinType);
                    mSelected = {Category::Pin, kPinGlyphs[type], kPinColors[type], p,
                                 std::string(kPinNames[type]), static_cast<int>(mState.pins.size()) - 1};
                    mHasSelection = true;
                    changed();
                }
            }
        }
        if((erase && overMap) || remove)
        {
            if(hovered && hovered->pin >= 0)
            {
                mState.RemovePin(hovered->pin);
                mHasSelection = false;
                changed();
            }
            else if(hovered && followed(*hovered))
            {
                mState.waypoint = {};
                changed();
            }
        }
        if(follow && mHasSelection)
        {
            if(followed(mSelected)) mState.waypoint = {};
            else mState.Follow(mSelected.position.x, mSelected.position.y, mSelected.label, mSelected.pin);
            changed();
        }

        bool close = false;
        drawPanel(ui, panel, close);
        return close;
    }

    void MapUi::drawPanel(fra::UiContext &ui, fra::UiRect panel, bool &close)
    {
        auto &draw = *ui.GetDraw();
        float y    = panel.y;
        const auto title = [&](std::string_view text) {
            Text(draw, ui.Style(), {panel.x, y, panel.w, 26.f}, text, 19.f, kMuted);
            y += 30.f;
        };

        title("Novo marcador: " + std::string(kPinNames[static_cast<std::size_t>(mPinType)]));
        for(int i = 0; i < static_cast<int>(PinType::Count); ++i)
        {
            const fra::UiRect box {panel.x + i * 69.f, y, 62.f, 52.f};
            const std::string id = "##pin" + std::to_string(i);
            const bool chosen = static_cast<int>(mPinType) == i;
            // The button takes the click; the icon goes on top of it.
            if(ButtonAt(ui, box, std::string_view(id), false)) mPinType = static_cast<PinType>(i);
            Surface(draw, box, 14.f, chosen ? kAccentSoft : kSurface, chosen ? kAccentSoft : kSurfaceEnd,
                    chosen ? kAccent : kBorder, chosen ? 3.f : 1.f);
            badge(draw, {box.x + 31.f, box.y + 26.f}, 15.f, kPinGlyphs[i], kPinColors[i]);
        }
        y += 66.f;

        title("Selecionado");
        if(mHasSelection)
        {
            Card(draw, {panel.x, y, panel.w, 112.f}, 16.f);
            badge(draw, {panel.x + 28.f, y + 30.f}, 15.f, mSelected.glyph, mSelected.color);
            Text(draw, ui.Style(), {panel.x + 54.f, y + 12.f, panel.w - 64.f, 24.f}, mSelected.label, 19.f, kInk);
            Text(draw, ui.Style(), {panel.x + 54.f, y + 36.f, panel.w - 64.f, 22.f},
                 FormatDistance(Gap(mPlayer.position, mSelected.position)), 16.f, kMuted);
            const bool active = followed(mSelected);
            const float half = (panel.w - 30.f) / 2.f;
            const bool deletable = mSelected.pin >= 0;
            if(ButtonAt(ui, {panel.x + 10.f, y + 66.f, deletable ? half : panel.w - 20.f, 36.f},
                        active ? "Parar de seguir" : "Seguir", !active))
            {
                if(active) mState.waypoint = {};
                else mState.Follow(mSelected.position.x, mSelected.position.y, mSelected.label, mSelected.pin);
                changed();
            }
            if(deletable &&
               ButtonAt(ui, {panel.x + 20.f + half, y + 66.f, half, 36.f}, "Excluir"))
            {
                mState.RemovePin(mSelected.pin);
                mHasSelection = false;
                changed();
            }
        }
        else
        {
            Text(draw, ui.Style(), {panel.x, y, panel.w, 22.f}, "Clique em um ponto do mapa.", 16.f, kMuted);
        }
        y += 126.f;

        title("Legenda (" + std::to_string(mState.pins.size()) + "/" +
              std::to_string(MapState::kMaxPins) + " marcadores)");
        constexpr std::array<Glyph, 6> kIcons {Glyph::Town, Glyph::House, Glyph::Cross,
                                               Glyph::Pokemon, Glyph::Item, Glyph::Flag};
        const std::array<fra::Vec4, 6> colors {kPlaceColor, kBuildingColor, kHealColor,
                                               kPinColors[2], kPinColors[3], kPinColors[0]};
        for(int i = 0; i < static_cast<int>(Category::Count); ++i)
        {
            const auto category = static_cast<Category>(i);
            const bool shown    = mState.Shows(category);
            const fra::UiRect row {panel.x + 34.f, y, panel.w - 34.f, 32.f};
            badge(draw, {panel.x + 14.f, y + 16.f}, 12.f, kIcons[i], colors[i], shown ? 1.f : .35f);
            if(ButtonAt(ui, row, kCategoryNames[i], shown))
            {
                mState.Toggle(category);
                changed();
            }
            y += 37.f;
        }
        y += 8.f;

        title("Minimapa");
        const float half = (panel.w - 8.f) / 2.f;
        const auto  option = [&](int column, std::string_view label, bool on) {
            return ButtonAt(ui, {panel.x + column * (half + 8.f), y, half, 34.f}, label, on);
        };
        if(option(0, "Exibir", mState.visible)) mState.visible = !mState.visible, changed();
        if(option(1, "Norte fixo", mState.northUp)) mState.northUp = !mState.northUp, changed();
        y += 40.f;
        constexpr std::array<std::string_view, 3> kSizes {"Tamanho: P", "Tamanho: M", "Tamanho: G"};
        constexpr std::array<std::string_view, 3> kZooms {"Alcance: 35 m", "Alcance: 70 m", "Alcance: 140 m"};
        constexpr std::array<std::string_view, 3> kAlphas {"Opacidade: 60%", "Opacidade: 80%",
                                                           "Opacidade: 100%"};
        if(option(0, kSizes[mState.size], false))
            mState.size = (mState.size + 1) % MapState::kSteps, changed();
        if(option(1, kZooms[mState.zoom], false)) CycleZoom();
        y += 40.f;
        if(option(0, kAlphas[mState.opacity], false))
            mState.opacity = (mState.opacity + 1) % MapState::kSteps, changed();
        if(option(1, "Névoa", mState.fog)) mState.fog = !mState.fog, changed();

        const float bottom = panel.y + panel.h - 48.f;
        if(ButtonAt(ui, {panel.x, bottom, half, 48.f}, "Centralizar")) mView.world = mPlayer.position;
        if(ButtonAt(ui, {panel.x + half + 8.f, bottom, half, 48.f}, "Fechar", true)) close = true;
    }
} // namespace map
