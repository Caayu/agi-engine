#pragma once

#include "agi/motion/ActionLayer.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace agi::motion {

// ============================================================================
// AGI Motion M7 — what a production clip must say about itself to be used as
// an action, whatever made it (motion capture, Blender, a generator such as
// NVIDIA Kimodo, a licensed library, hand animation). Plain text next to the
// asset (`<asset>.actions`), one block per action:
//
//   action light_attack            # what it means to the game (fixed names)
//     clip Sword_Attack            # the clip in the asset
//     rig game_engine              # the skeleton family it was authored on
//     duration 1.533               # s as authored (checked against the clip)
//     mode one_shot                # one_shot | loop
//     window enter 0.25 0.45       # clip seconds shown over a gameplay phase
//     window active 0.45 0.62      #   (enter, active, recover, hold, exit)
//     window recover 0.62 1.20
//     override off_arm             # region the clip replaces (none, arms, off_arm,
//     additive torso               #   torso, upper_body, dominant_hand, full_body)
//                                  #   (off_arm: the arm that does not hold; the
//                                  #   holding arm is the equipment's)
//     reference 0.0                # clip time the additive change is measured from
//                                  #   (or: reference Idle_Loop 0.0, another clip's)
//     additive_weight 0.35         # share of that change that is added
//     hold_rate 1.0                # a hold window loops at this rate
//     contacts locomotion          # the feet: locomotion (the legs walk) | none
//     facing model                 # the clip's front is the model's (measured)
//     equipment one_handed_blade   # authored with: none | any | one_handed_blade ...
//     grip dominant                # the hand that holds (its hold is the rig's)
//     source "..."                 # where it came from (tool, library, take)
//     license CC0-1.0
//   end
//
// Nothing here is a rule of the game: replacing a clip, its windows or its
// regions changes what the body shows, never when an action begins, hits,
// costs or ends (the gameplay's clock drives every window).
// ============================================================================

struct ActionClipSpec {
    std::string action;
    std::string clip;
    std::string rig;
    f32 duration{0.0f};
    bool loop{false};
    std::array<ClipWindow, kActionPhaseCount> windows{};
    std::string overrideRegion{"none"};
    std::string additiveRegion{"none"};
    f32 referenceTime{0.0f};
    std::string referenceClip;          // empty: the action's own clip
    f32 additiveWeight{1.0f};
    f32 holdRate{1.0f};
    std::string contacts{"locomotion"};
    std::string facing{"model"};
    std::string equipment{"any"};
    std::string grip{"dominant"};
    std::string source;
    std::string license;
    u32 line{0}; // where the block began (messages)
};

// Parses a manifest. On any error nothing is kept and `error` says the line
// and why (unknown key, missing value, a window outside the duration, a block
// without clip, rig, duration or license...). Allocates (load time).
[[nodiscard]] bool parseActionManifest(std::string_view text, std::vector<ActionClipSpec>& out, std::string* error);

// The region names a manifest may use.
[[nodiscard]] bool isActionRegion(std::string_view name) noexcept;

} // namespace agi::motion
