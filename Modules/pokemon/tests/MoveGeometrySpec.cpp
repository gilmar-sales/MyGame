#include <gtest/gtest.h>
#include "systems/MoveGeometry.hpp"

TEST(MoveGeometrySpec, StoneFacesPointOutwardAsItSpins)
{
    for(float angle : {0.f, 0.57f, 1.8f, 3.14f, 5.23f})
    {
        const auto faces = MoveGeometry::Rock(angle);
        for(const auto &face : faces)
        {
            EXPECT_NEAR(fra::Length(face.normal), 1.f, 1e-5f);
            EXPECT_GT(fra::Dot(face.normal, face.tip), 0.f);
            EXPECT_NEAR(fra::Dot(face.normal, face.a - face.tip), 0.f, 1e-5f);
            EXPECT_NEAR(fra::Dot(face.normal, face.b - face.tip), 0.f, 1e-5f);
        }
        for(int i = 0; i < 6; ++i)
        {
            EXPECT_LT(fra::Distance(faces[i].b, faces[(i + 1) % 6].a), 1e-5f);
            EXPECT_LT(fra::Distance(faces[i].a, faces[i + 6].a), 1e-5f);
        }
    }
}

TEST(MoveGeometrySpec, AtlasHasEightSeparateSquareTiles)
{
    using namespace MoveGeometry;
    for(int i = 0; i < 8; ++i)
    {
        const auto rect = TileRect(static_cast<Tile>(i));
        EXPECT_EQ((rect.z - rect.x) * kWidth, 128.f);
        EXPECT_EQ((rect.w - rect.y) * kHeight, 128.f);
        EXPECT_GE(rect.x, 0.f);
        EXPECT_GE(rect.y, 0.f);
        EXPECT_LE(rect.z, 1.f);
        EXPECT_LE(rect.w, 1.f);
        for(int j = 0; j < i; ++j)
        {
            const auto other = TileRect(static_cast<Tile>(j));
            EXPECT_TRUE(other.z <= rect.x || other.w <= rect.y);
        }
    }
}
