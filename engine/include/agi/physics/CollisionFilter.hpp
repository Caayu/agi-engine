#pragma once

#include "agi/core/Types.hpp"

namespace agi {

// Category/mask collision filtering (v0.4). Two bodies may form a broadphase
// pair only if each one's category is accepted by the other's mask. The
// defaults (category 1, mask all) accept every pair, which keeps the v0.3
// behaviour for bodies that never set a filter.
struct CollisionFilter {
    u32 categoryBits{0x00000001u};
    u32 maskBits{0xFFFFFFFFu};

    [[nodiscard]] static constexpr bool shouldCollide(const CollisionFilter& a, const CollisionFilter& b) noexcept {
        return (a.categoryBits & b.maskBits) != 0u && (b.categoryBits & a.maskBits) != 0u;
    }
    friend constexpr bool operator==(const CollisionFilter&, const CollisionFilter&) noexcept = default;
};

// v0.6.6: category of bodies that are solid barriers although they move:
// doors, gates, shutters. Static geometry always stops a blade and hides what
// is behind it; a dynamic or kinematic body does so only if it carries a
// category the weapon was told to treat as a barrier
// (combat::SwordConfig::blockerCategories, this one by default). A crate in
// the way is struck; a door in the way is in the way.
inline constexpr u32 kBarrierCollisionCategory = 0x40000000u;

} // namespace agi
