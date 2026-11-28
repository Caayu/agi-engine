#pragma once

#include "agi/core/SlotMap.hpp"
#include "agi/core/Types.hpp"
#include "agi/renderer/Material.hpp"
#include "agi/renderer/Mesh.hpp"
#include "agi/scene/Transform.hpp"
#include <memory>
#include <string>

namespace agi {

struct EntityTag;
// Generational runtime identity of a Scene entity (ADR 0003). Replaces the
// v0.2 monotonic u32 EntityId, which could not detect reuse and forced linear
// lookups. Default-constructed handles are null.
using EntityHandle = Handle<EntityTag>;

// Hot/cold analysis (v0.3): every field except `name` is read by the render
// loop; `name` is only read by findEntityByName. Splitting it out would shrink
// the iterated record from 144 to 112 bytes (MSVC x64). Measured in steady
// state over 32768 records (v0.3.0 closure, stride probe, 7 pinned runs each):
// 112 B -> 28.2 us, 144 B -> 28.8 us, 152 B (v0.2) -> 31.0 us, against
// ~21.9 us for the scalar reduction of the loop itself (64 B stride) and
// ~140 ns per entity in render submission. A 2% gain on a loop nobody runs
// alone does not justify a second array to keep in sync, so the record stays
// whole.
struct Entity {
    std::string           name;
    Transform             transform{};
    std::shared_ptr<Mesh> mesh{nullptr};
    Material              material{};
    bool                  castsShadow{true};
    bool                  visible{true};
};

} // namespace agi
