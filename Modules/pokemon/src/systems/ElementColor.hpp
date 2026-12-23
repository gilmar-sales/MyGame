#pragma once

#include "data/ElementType.hpp"
#include <Freya/Math/Math.hpp>

inline fra::Vec4 ElementColor(ElementType type)
{
    switch(type)
    {
    case ElementType::Fire:
        return {0.86f, 0.27f, 0.12f, 1.0f};
    case ElementType::Water:
        return {0.24f, 0.47f, 0.86f, 1.0f};
    case ElementType::Grass:
        return {0.27f, 0.71f, 0.31f, 1.0f};
    case ElementType::Electric:
        return {0.90f, 0.78f, 0.16f, 1.0f};
    case ElementType::Ice:
        return {0.47f, 0.78f, 0.90f, 1.0f};
    case ElementType::Poison:
        return {0.63f, 0.31f, 0.78f, 1.0f};
    case ElementType::Fighting:
        return {0.71f, 0.27f, 0.20f, 1.0f};
    case ElementType::Psychic:
        return {0.86f, 0.35f, 0.63f, 1.0f};
    case ElementType::Ground:
        return {0.71f, 0.55f, 0.27f, 1.0f};
    case ElementType::Flying:
        return {0.55f, 0.67f, 0.86f, 1.0f};
    case ElementType::Bug:
        return {0.55f, 0.71f, 0.16f, 1.0f};
    case ElementType::Rock:
        return {0.63f, 0.55f, 0.35f, 1.0f};
    case ElementType::Ghost:
        return {0.39f, 0.31f, 0.55f, 1.0f};
    case ElementType::Dragon:
        return {0.35f, 0.24f, 0.78f, 1.0f};
    case ElementType::Normal:
    default:
        return {0.70f, 0.67f, 0.59f, 1.0f};
    }
}
