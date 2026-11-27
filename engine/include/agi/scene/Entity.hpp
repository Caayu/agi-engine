#pragma once

#include "agi/core/Types.hpp"
#include "agi/renderer/Material.hpp"
#include "agi/renderer/Mesh.hpp"
#include "agi/scene/Transform.hpp"
#include <memory>
#include <string>

namespace agi {

using EntityId = u32;

struct Entity {
    EntityId              id{0};
    std::string           name;
    Transform             transform{};
    std::shared_ptr<Mesh> mesh{nullptr};
    Material              material{};
    bool                  castsShadow{true};
    bool                  visible{true};
};

} // namespace agi
