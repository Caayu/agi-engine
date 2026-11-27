#include "agi/scene/Scene.hpp"

namespace agi {

Entity& Scene::createEntity(std::string name) {
    Entity entity{};
    entity.id   = m_nextId++;
    entity.name = std::move(name);
    m_entities.push_back(std::move(entity));
    return m_entities.back();
}

Entity* Scene::findEntity(EntityId id) noexcept {
    for (auto& entity : m_entities) {
        if (entity.id == id) {
            return &entity;
        }
    }
    return nullptr;
}

const Entity* Scene::findEntity(EntityId id) const noexcept {
    for (const auto& entity : m_entities) {
        if (entity.id == id) {
            return &entity;
        }
    }
    return nullptr;
}

Entity* Scene::findEntityByName(std::string_view name) noexcept {
    for (auto& entity : m_entities) {
        if (entity.name == name) {
            return &entity;
        }
    }
    return nullptr;
}

} // namespace agi
