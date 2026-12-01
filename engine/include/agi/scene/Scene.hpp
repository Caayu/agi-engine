#pragma once

#include "agi/core/SlotMap.hpp"
#include "agi/scene/Camera.hpp"
#include "agi/scene/Entity.hpp"
#include "agi/scene/Light.hpp"
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace agi {

class Scene {
public:
    Scene() = default;

    // Main-thread container backed by a generational SlotMap (ADR 0003).
    // Entities live in a dense array: get() is O(1) and stale handles return
    // nullptr. Returned pointers/references and spans expire on any create
    // (growth) or destroy (swap-and-pop moves the last entity into the hole);
    // keep EntityHandle and reacquire after structural changes.
    EntityHandle createEntity(std::string name = {});
    // Returns false for null/stale handles. Invalidates the handle immediately.
    bool destroyEntity(EntityHandle handle) noexcept;
    // Destroys every entity and invalidates all outstanding handles.
    void clearEntities() noexcept { m_entities.clear(); }

    [[nodiscard]] Entity* get(EntityHandle handle) noexcept { return m_entities.get(handle); }
    [[nodiscard]] const Entity* get(EntityHandle handle) const noexcept { return m_entities.get(handle); }
    [[nodiscard]] bool isAlive(EntityHandle handle) const noexcept { return m_entities.contains(handle); }

    // Linear scan over a cold field; for tooling/debug, not per-frame paths.
    [[nodiscard]] Entity* findEntityByName(std::string_view name) noexcept;
    [[nodiscard]] const Entity* findEntityByName(std::string_view name) const noexcept;
    [[nodiscard]] EntityHandle findHandleByName(std::string_view name) const noexcept;

    // Dense iteration; order is unspecified and changes on destroy.
    [[nodiscard]] std::span<Entity> entities() noexcept { return m_entities.dense(); }
    [[nodiscard]] std::span<const Entity> entities() const noexcept { return m_entities.dense(); }
    [[nodiscard]] EntityHandle handleAt(usize denseIndex) const noexcept { return m_entities.handleAt(denseIndex); }
    [[nodiscard]] usize entityCount() const noexcept { return m_entities.size(); }
    void reserveEntities(usize count) { m_entities.reserve(count); }
    // Container arrays only (excludes name payloads and mesh/material heap data).
    [[nodiscard]] usize entityStorageBytes() const noexcept { return m_entities.capacityBytes(); }
    [[nodiscard]] const SlotMap<Entity, EntityTag>& entityStore() const noexcept { return m_entities; }

    [[nodiscard]] Camera& camera() noexcept { return m_camera; }
    [[nodiscard]] const Camera& camera() const noexcept { return m_camera; }

    [[nodiscard]] DirectionalLight& directionalLight() noexcept { return m_directionalLight; }
    [[nodiscard]] const DirectionalLight& directionalLight() const noexcept { return m_directionalLight; }

    [[nodiscard]] PointLight& pointLight() noexcept { return m_pointLight; }
    [[nodiscard]] const PointLight& pointLight() const noexcept { return m_pointLight; }
    // More lights (hearths, candles, lanterns): the renderer takes the nearest
    // kMaxExtraPointLights to the camera each frame.
    [[nodiscard]] std::vector<PointLight>& extraPointLights() noexcept { return m_extraPointLights; }
    [[nodiscard]] const std::vector<PointLight>& extraPointLights() const noexcept { return m_extraPointLights; }

    [[nodiscard]] EnvironmentSettings& environment() noexcept { return m_environment; }
    [[nodiscard]] const EnvironmentSettings& environment() const noexcept { return m_environment; }

private:
    SlotMap<Entity, EntityTag> m_entities;
    Camera                     m_camera{};
    DirectionalLight           m_directionalLight{};
    PointLight                 m_pointLight{};
    std::vector<PointLight>    m_extraPointLights;
    EnvironmentSettings        m_environment{};
};

} // namespace agi
