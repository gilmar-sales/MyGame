#include <gtest/gtest.h>
#include "components/PokemonParty.hpp"

TEST(PartyThrowSpec, ClockwiseFromTopWithNeutralCenter)
{
    PartyThrow shot;
    shot.point({1, 0});
    EXPECT_EQ(shot.slot, -1);
    const fra::Vec2 directions[] = {{0,-1}, {1,-.5f}, {1,.5f}, {0,1}, {-1,.5f}, {-1,-.5f}};
    for(int i = 0; i < 6; ++i)
    {
        shot.point(directions[i] * 120.f);
        EXPECT_EQ(shot.slot, i);
        shot.point(-shot.cursor * 12.f);
        EXPECT_EQ(shot.slot, -1);
    }
}

TEST(PartyThrowSpec, ArcEndsAtTargetWithAQuickFlight)
{
    PartyThrow shot;
    shot.origin = {1, 0, 3};
    shot.landing = {1, 0, 19};
    EXPECT_EQ(shot.position(0), shot.origin);
    // A low, flat arc: about 35 cm at the top, and a quick flight.
    EXPECT_NEAR(shot.position(.5f).y, .35f, 1e-5f);
    EXPECT_EQ(shot.position(1), shot.landing);
    EXPECT_LE(shot.flightTime(), .3f);
}

TEST(PartyThrowSpec, ReleaseUsesLastPalmPositionAndKeepsThePreviewTarget)
{
    PartyThrow shot;
    shot.phase = PartyThrow::Phase::Windup;
    shot.landing = {4, 0, 10};
    shot.origin = {1, 1.5f, 0};
    shot.advanceWindup(.1f, .1f);
    EXPECT_EQ(shot.phase, PartyThrow::Phase::Windup);
    shot.origin = {1.25f, 1.7f, .6f};
    shot.advanceWindup(.14f, .24f);
    EXPECT_EQ(shot.phase, PartyThrow::Phase::Flight);
    EXPECT_EQ(shot.position(shot.progress), shot.origin);
    EXPECT_EQ(shot.position(1.f), fra::Vec3(4, 0, 10));
}

TEST(PartyThrowSpec, MissingReleaseClipCannotTrapTheThrow)
{
    PartyThrow shot;
    shot.phase = PartyThrow::Phase::Windup;
    shot.advanceWindup(.5f, 0.f);
    EXPECT_EQ(shot.phase, PartyThrow::Phase::Flight);
}

TEST(PartyThrowSpec, TapSkipsWheelAndScrollReturnsToCapture)
{
    PartyThrow shot;
    shot.ball = {Bag::Id::Ball, 20};
    shot.wheelInput(.05f, {}, 0);
    EXPECT_FALSE(shot.showWheel());
    EXPECT_TRUE(shot.capturing());
    // A slow tap is still a tap, and moving the mouse meanwhile picks nothing.
    shot.wheelInput(.4f, {0, -20}, 0);
    EXPECT_FALSE(shot.showWheel());
    EXPECT_EQ(shot.slot, -1);
    shot.wheelInput(.1f, {0, -20}, 0);
    EXPECT_TRUE(shot.showWheel());
    EXPECT_FALSE(shot.capturing());
    EXPECT_EQ(shot.slot, 0);
    shot.wheelInput(.02f, {1, 2}, -1);
    EXPECT_TRUE(shot.capturing());
    EXPECT_EQ(shot.slot, -1);
    shot.wheelInput(.02f, {0, 20}, 0);
    EXPECT_EQ(shot.slot, 3);
}

TEST(PartyThrowSpec, CapturePlaysOpenCloseAndThreeChecksBeforeSuccess)
{
    CaptureSequence seq;
    seq.chance = .125f;
    int rolls = 0;
    auto pass = [&] { ++rolls; return .49f; };
    EXPECT_STREQ(seq.clip(), "Open");
    EXPECT_FLOAT_EQ(seq.visibility(), 1.f);
    seq.advance(seq.duration(), pass);
    EXPECT_STREQ(seq.clip(), "Close");
    EXPECT_FLOAT_EQ(seq.visibility(), 0.f);
    seq.advance(seq.duration(), pass);
    EXPECT_EQ(rolls, 0);
    for(int i = 0; i < 3; ++i)
    {
        EXPECT_STREQ(seq.clip(), "Catch Shake");
        seq.advance(seq.duration(), pass);
        EXPECT_EQ(seq.passed, i + 1);
    }
    EXPECT_STREQ(seq.clip(), "Catch Success");
    seq.advance(seq.duration(), pass);
    EXPECT_EQ(seq.stage, CaptureSequence::Stage::Finished);
    EXPECT_EQ(rolls, 3);
}

TEST(PartyThrowSpec, FailureOnAnyShakeOpensBallAndStopsRolling)
{
    for(int fail = 1; fail <= 3; ++fail)
    {
        CaptureSequence seq;
        seq.chance = .125f;
        int rolls = 0;
        auto roll = [&] { return ++rolls == fail ? .51f : .01f; };
        while(seq.stage != CaptureSequence::Stage::Escape && seq.stage != CaptureSequence::Stage::Finished)
            seq.advance(seq.duration(), roll);
        ASSERT_EQ(seq.stage, CaptureSequence::Stage::Escape);
        EXPECT_STREQ(seq.clip(), "Open");
        seq.advance(seq.duration() * .9f, roll);
        EXPECT_GT(seq.visibility(), .5f);
        seq.advance(1.f, roll);
        EXPECT_EQ(seq.stage, CaptureSequence::Stage::Finished);
        EXPECT_EQ(rolls, fail);
        EXPECT_EQ(seq.passed, fail-1);
    }
}

TEST(PartyThrowSpec, ThreeChecksPreserveOverallOdds)
{
    // Ten equally spaced values per check. 5^3 of 10^3 combinations must pass.
    int caught = 0;
    for(int i = 0; i < 1000; ++i)
    {
        CaptureSequence seq;
        seq.chance = .125f;
        int digits = i;
        seq.advance(10.f, [&] {
            const float value = ((digits % 10) + .5f) / 10.f;
            digits /= 10;
            return value;
        });
        caught += seq.passed == 3;
    }
    EXPECT_EQ(caught, 125);
}

TEST(PartyThrowSpec, CenterOnlyStartsCaptureForTrainer)
{
    PokemonParty party;
    for(int slot = 0; slot < int(PokemonParty::kSlotCount); ++slot)
    {
        party.activeSlot = slot;
        party.controllingPokemon = true;
        party.launch.phase = PartyThrow::Phase::Wheel;
        party.launch.ball = {Bag::Id::GreatBall, 10};
        party.confirmWheelCenter();
        EXPECT_FALSE(party.launch.busy());
        EXPECT_FALSE(party.launch.capturing());
        EXPECT_EQ(party.activeSlot, slot);
    }
    // A Pokémon following the trainer does not stop a capture.
    party.controllingPokemon = false;
    party.launch.phase = PartyThrow::Phase::Wheel;
    party.launch.ball = {Bag::Id::Ball, 20};
    party.confirmWheelCenter();
    EXPECT_TRUE(party.launch.aiming());
    EXPECT_TRUE(party.launch.capturing());
}

TEST(PartyThrowSpec, WheelAndRecallHaveSeparateButtons)
{
    PartyButton button;
    using Action = PartyButton::Action;
    // The wheel button never recalls: from a Pokémon it only hands control back.
    EXPECT_EQ(button.update(true, false, false, false), Action::BackToTrainer);
    EXPECT_EQ(button.update(true, true, false, false), Action::Recall);
    EXPECT_EQ(button.update(true, true, true, false), Action::None);
    EXPECT_EQ(button.update(false, false, true, false), Action::None);
    // The recall button does nothing for the trainer.
    EXPECT_EQ(button.update(false, true, true, false), Action::None);
    EXPECT_EQ(button.update(true, true, true, false), Action::Wheel);
}

TEST(PartyThrowSpec, WheelButtonSwitchesBackAndTrainerCanRecallAFollower)
{
    PartyButton button;
    using Action = PartyButton::Action;
    EXPECT_EQ(button.update(true, false, false, false, true), Action::BackToTrainer);
    // Held after the switch, it does not reopen the wheel.
    EXPECT_EQ(button.update(true, false, true, false, true), Action::None);
    EXPECT_EQ(button.update(false, true, true, false, true), Action::Recall);
}

TEST(PartyThrowSpec, BagKeepsRecallUntilRelease)
{
    PartyButton button;
    using Action = PartyButton::Action;
    EXPECT_EQ(button.update(false, true, false, true), Action::None);
    EXPECT_EQ(button.update(false, true, false, false), Action::None);
    EXPECT_EQ(button.update(false, false, false, false), Action::None);
    EXPECT_EQ(button.update(false, true, false, false), Action::Recall);
}
