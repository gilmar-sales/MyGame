#pragma once

#include <Frigga/Macro.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

/// Persistent status visuals on Pokémon (Simulation phase; drawn by MoveFxRenderSystem for
/// Stun and by the engine's particle ticking for the rest):
///  - Burn: flames at the trunk, smoke when it ends.
///  - Poison: rising violet bubbles, vapor when it ends.
///  - Stun: three stars orbiting the head (drawn by MoveFxRenderSystem).
/// Leech Seed's visuals belong to LeechSeedFxSystem / LeechSeedRenderSystem and are not
/// duplicated here. Reserved statuses appear only when kPreviewReserved is enabled.
class StatusFxSystem: public fr::System
{
  public:
    /// Art preview of the six reserved statuses. Gameplay never applies them, so they stay off.
    static constexpr bool kPreviewReserved = false;

    explicit StatusFxSystem(const skr::Arc<fr::Registry> &registry);

    void Update(float deltaTime) override;
};
