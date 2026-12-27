#pragma once

#include "MapArt.hpp"
#include "MapModel.hpp"

#include <Freya/Core/UiContext.hpp>
#include <Freyr/Freyr.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace map
{
    /// What the expanded map reads from the devices. Held states; the map finds the edges.
    struct MapInput
    {
        fra::Vec2 mouse {0.f, 0.f}; ///< UI logical pixels
        bool      primary   = false;
        bool      secondary = false;
        float     wheel     = 0.f;
        fra::Vec2 pan {0.f, 0.f}; ///< Keys and left stick, -1..1
        float     zoom      = 0.f; ///< Keys and triggers, -1..1
        bool      place     = false;
        bool      remove    = false;
        bool      follow    = false;
        bool      center    = false;
    };

    /// The minimap, the followed waypoint in the world and the expanded map.
    class MapUi
    {
      public:
        /// @p file keeps pins, choices and explored ground between sessions.
        void Bind(fra::TexturePool *textures, std::filesystem::path file);
        /// Reads the world around the player. Call once per game frame; false without a map.
        bool Gather(fr::Registry &registry, float deltaTime);
        void CycleZoom();
        /// Writes pending changes now.
        void Save();
        /// Forgets the session's scene (new scene, or back to the menu).
        void Leave();

        /// Minimap and world marker, drawn over the running game.
        void DrawHud(fra::UiContext &ui, const fra::UiStyle &style);
        /// Resets pan and zoom around the player.
        void Open();
        /// The expanded map. True when the player asked to close it.
        bool DrawExpanded(fra::UiContext &ui, const MapInput &input, float deltaTime);

      private:
        struct Marker
        {
            Category    category = Category::Place;
            Glyph       glyph    = Glyph::Town;
            fra::Vec4   color {1.f};
            fra::Vec2   position {0.f, 0.f};
            std::string label;
            int         pin = -1;
        };

        struct Actor
        {
            bool      present = false;
            fra::Vec2 position {0.f, 0.f};
            fra::Vec2 forward {0.f, 1.f};
        };

        [[nodiscard]] std::vector<Marker> visibleMarkers();
        [[nodiscard]] bool                followed(const Marker &marker) const;
        [[nodiscard]] std::string         placeName() const;
        void changed() { mDirty = true; }

        void badge(fra::UiDraw &draw, fra::Vec2 at, float radius, Glyph glyph, fra::Vec4 color,
                   float alpha = 1.f);
        void glyph(fra::UiDraw &draw, fra::Vec2 at, float side, Glyph glyph, fra::Vec4 color,
                   float radians = 0.f);
        void actors(fra::UiDraw &draw, const Projection &view, float scale);
        void drawMinimap(fra::UiContext &ui, const fra::UiStyle &style);
        void drawWorldMarker(fra::UiContext &ui, const fra::UiStyle &style);
        void drawPanel(fra::UiContext &ui, fra::UiRect panel, bool &close);

        MapState              mState;
        MapArt                mArt;
        std::filesystem::path mFile;

        Actor               mPlayer;
        Actor               mTrainer; ///< Only while a Pokémon is controlled
        std::vector<Marker> mWorld;
        fra::Vec2           mCameraForward {0.f, 1.f};
        fra::Vec3           mCameraPosition {0.f, 0.f, 0.f};
        fra::Quat           mCameraRotation {};
        float               mCameraFov = 60.f;

        // Expanded map
        Projection  mView;
        bool        mFitted   = false;
        PinType     mPinType  = PinType::Flag;
        bool        mHasSelection = false;
        Marker      mSelected;
        bool        mPrimary = false, mSecondary = false, mPlace = false, mRemove = false,
             mFollow = false, mCenter = false;
        bool      mPressedOnMap = false;
        bool      mDragging     = false;
        fra::Vec2 mPressAt {0.f, 0.f};
        fra::Vec2 mLastMouse {0.f, 0.f};
        bool      mKeyboardCursor = false;

        std::string mNotice;
        float       mNoticeTime = 0.f;
        float       mFogTime    = 0.f;
        float       mSaveTime   = 0.f;
        bool        mFogStale   = true;
        bool        mDirty      = false;
        bool        mLoaded     = false;
    };
} // namespace map
