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
// the iterated record by 32 of 144 bytes (MSVC x64) but the measured dense
// iteration is ~1 ns/entity versus ~0.45 µs per submitted draw, so the split
// is not justified by evidence yet (see v0.3.0 closure report).
struct Entity {
    std::string           name;
    Transform             transform{};
    std::shared_ptr<Mesh> mesh{nullptr};
    Material              material{};
    bool                  castsShadow{true};
    bool                  visible{true};
};

} // namespace agi
