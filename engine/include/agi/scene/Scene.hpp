#pragma once

#include "agi/scene/Camera.hpp"
#include "agi/scene/Entity.hpp"
#include "agi/scene/Light.hpp"
#include <string>
#include <string_view>
#include <vector>

namespace agi {

class Scene {
public:
    Scene() = default;

    // Main-thread container. Returned references/pointers expire on vector
    // growth/erasure; retain EntityId and reacquire after structural changes.
    Entity& createEntity(std::string name);
    [[nodiscard]] Entity* findEntity(EntityId id) noexcept;
    [[nodiscard]] const Entity* findEntity(EntityId id) const noexcept;
    [[nodiscard]] Entity* findEntityByName(std::string_view name) noexcept;

    [[nodiscard]] std::vector<Entity>& entities() noexcept { return m_entities; }
    [[nodiscard]] const std::vector<Entity>& entities() const noexcept { return m_entities; }

    [[nodiscard]] Camera& camera() noexcept { return m_camera; }
    [[nodiscard]] const Camera& camera() const noexcept { return m_camera; }

    [[nodiscard]] DirectionalLight& directionalLight() noexcept { return m_directionalLight; }
    [[nodiscard]] const DirectionalLight& directionalLight() const noexcept { return m_directionalLight; }

    [[nodiscard]] PointLight& pointLight() noexcept { return m_pointLight; }
    [[nodiscard]] const PointLight& pointLight() const noexcept { return m_pointLight; }

    [[nodiscard]] EnvironmentSettings& environment() noexcept { return m_environment; }
    [[nodiscard]] const EnvironmentSettings& environment() const noexcept { return m_environment; }

private:
    EntityId            m_nextId{1};
    std::vector<Entity> m_entities;
    Camera              m_camera{};
    DirectionalLight    m_directionalLight{};
    PointLight          m_pointLight{};
    EnvironmentSettings m_environment{};
};

} // namespace agi
