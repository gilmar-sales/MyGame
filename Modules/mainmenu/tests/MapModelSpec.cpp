#include <gtest/gtest.h>
#include "map/MapModel.hpp"

using namespace map;

TEST(MapModelSpec, ProjectionRoundTripsWithRotation)
{
    const Projection view {{100.f, -50.f}, {400.f, 300.f}, 2.5f, 1.1f};
    const fra::Vec2  back = view.ToWorld(view.ToScreen({130.f, -20.f}));
    EXPECT_NEAR(back.x, 130.f, 1e-3f);
    EXPECT_NEAR(back.y, -20.f, 1e-3f);
}

TEST(MapModelSpec, HeadingUpPutsForwardAtTheTop)
{
    for(const fra::Vec2 forward : {fra::Vec2 {1.f, 0.f}, fra::Vec2 {0.f, 1.f}, fra::Vec2 {-.6f, -.8f}})
    {
        const Projection view {{0.f, 0.f}, {0.f, 0.f}, 1.f, HeadingUpAngle(forward)};
        const fra::Vec2  ahead = view.ToScreen(forward);
        EXPECT_NEAR(ahead.x, 0.f, 1e-4f);
        EXPECT_NEAR(ahead.y, -1.f, 1e-4f);
    }
}

TEST(MapModelSpec, ZoomKeepsTheAnchorStill)
{
    Projection      view {{10.f, 10.f}, {200.f, 200.f}, 1.f, 0.f};
    const fra::Vec2 anchor {260.f, 150.f};
    const fra::Vec2 before = view.ToWorld(anchor);
    view.ZoomAt(anchor, 4.f);
    const fra::Vec2 after = view.ToWorld(anchor);
    EXPECT_NEAR(after.x, before.x, 1e-3f);
    EXPECT_NEAR(after.y, before.y, 1e-3f);
}

TEST(MapModelSpec, OffScreenMarkersStayOnTheRim)
{
    const auto [inside, wasInside] = ClampToCircle({0.f, 0.f}, {3.f, 4.f}, 10.f);
    EXPECT_FALSE(wasInside);
    const auto [rim, clamped] = ClampToCircle({0.f, 0.f}, {30.f, 40.f}, 10.f);
    EXPECT_TRUE(clamped);
    EXPECT_NEAR(rim.x, 6.f, 1e-4f);
    EXPECT_NEAR(rim.y, 8.f, 1e-4f);
}

TEST(MapModelSpec, RemovingPinsKeepsTheWaypointOnItsPin)
{
    MapState state;
    for(int i = 0; i < 3; ++i) state.AddPin({PinType::Flag, float(i), 0.f});
    state.Follow(2.f, 0.f, "Bandeira", 2);
    state.RemovePin(0);
    EXPECT_EQ(state.waypoint.pin, 1);
    state.RemovePin(1);
    EXPECT_FALSE(state.waypoint.active);
}

TEST(MapModelSpec, PinsAreLimited)
{
    MapState state;
    for(std::size_t i = 0; i < MapState::kMaxPins; ++i) EXPECT_TRUE(state.AddPin({}));
    EXPECT_FALSE(state.AddPin({}));
}

TEST(MapModelSpec, ArrivingStopsFollowing)
{
    MapState state;
    state.Follow(10.f, 10.f, "Pallet");
    EXPECT_FALSE(state.Arrive(30.f, 10.f));
    EXPECT_TRUE(state.Arrive(12.f, 11.f));
    EXPECT_FALSE(state.waypoint.active);
}

TEST(MapModelSpec, StateSurvivesSaving)
{
    MapState state;
    state.northUp = true;
    state.fog     = true;
    state.zoom    = 2;
    state.Toggle(Category::Wild);
    state.AddPin({PinType::Danger, -428.5f, 237.25f});
    state.Follow(-428.5f, 237.25f, "Perigo, cuidado", 0);
    state.explored.Reveal(-100.f, 50.f);

    MapState loaded;
    loaded.Parse(state.Serialize());
    EXPECT_EQ(loaded.pins, state.pins);
    EXPECT_EQ(loaded.waypoint.label, "Perigo, cuidado");
    EXPECT_EQ(loaded.waypoint.pin, 0);
    EXPECT_TRUE(loaded.northUp);
    EXPECT_TRUE(loaded.fog);
    EXPECT_EQ(loaded.zoom, 2);
    EXPECT_FALSE(loaded.Shows(Category::Wild));
    EXPECT_EQ(loaded.explored.Size(), state.explored.Size());
    EXPECT_TRUE(loaded.explored.Seen(-100.f, 50.f));
    EXPECT_FALSE(loaded.explored.Seen(300.f, 50.f));
}

TEST(MapModelSpec, BadFilesAreHarmless)
{
    MapState state;
    state.Parse("pin=99,1,2\npin=1,abc,2\nzoom=40\nseen=0,0,2000000000\nnonsense\n=\nfog=nan\n");
    EXPECT_TRUE(state.pins.empty());
    EXPECT_EQ(state.zoom, 2);
    EXPECT_FALSE(state.fog);
    EXPECT_LE(state.explored.Size(), 2001u);
}

TEST(MapModelSpec, Distances)
{
    EXPECT_EQ(FormatDistance(42.4f), "42 m");
    EXPECT_EQ(FormatDistance(1250.f), "1,3 km");
    EXPECT_EQ(NiceDistance(73.f), 50.f);
    EXPECT_EQ(NiceDistance(260.f), 200.f);
}
