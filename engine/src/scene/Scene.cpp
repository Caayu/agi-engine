#include "agi/scene/Scene.hpp"

namespace agi {

EntityHandle Scene::createEntity(std::string name) {
    Entity entity{};
    entity.name = std::move(name);
    return m_entities.insert(std::move(entity));
}

bool Scene::destroyEntity(EntityHandle handle) noexcept {
    return m_entities.erase(handle);
}

Entity* Scene::findEntityByName(std::string_view name) noexcept {
    for (Entity& entity : m_entities.dense()) {
        if (entity.name == name) {
            return &entity;
        }
    }
    return nullptr;
}

const Entity* Scene::findEntityByName(std::string_view name) const noexcept {
    for (const Entity& entity : m_entities.dense()) {
        if (entity.name == name) {
            return &entity;
        }
    }
    return nullptr;
}

EntityHandle Scene::findHandleByName(std::string_view name) const noexcept {
    const auto all = m_entities.dense();
    for (usize i = 0; i < all.size(); ++i) {
        if (all[i].name == name) {
            return m_entities.handleAt(i);
        }
    }
    return {};
}

} // namespace agi
