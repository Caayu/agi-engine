#pragma once

// ============================================================================
// AGI Engine — Advanced Graphics & Interaction
// Modern C++20 3D Rendering (Direct3D 12) & Rigid-Body Physics Engine
// ============================================================================

#include <string_view>

namespace agi {

inline constexpr std::string_view kEngineAcronym  = "AGI";
inline constexpr std::string_view kEngineFullName = "Advanced Graphics & Interaction";
inline constexpr std::string_view kEngineVersion  = "0.6.6";

} // namespace agi

// Core
#include "agi/core/Application.hpp"
#include "agi/core/BuildConfig.hpp"
#include "agi/core/Log.hpp"
#include "agi/core/MemoryStats.hpp"
#include "agi/core/NonCopyable.hpp"
#include "agi/core/Profiler.hpp"
#include "agi/core/SlotMap.hpp"
#include "agi/core/Time.hpp"
#include "agi/core/Types.hpp"

// Math
#include "agi/math/Mat3.hpp"
#include "agi/math/Mat4.hpp"
#include "agi/math/Math.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec2.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/math/Vec4.hpp"

// Input
#include "agi/input/InputMap.hpp"

// Motion
#include "agi/motion/CharacterCamera.hpp"
#include "agi/motion/CharacterController.hpp"

// Platform
#include "agi/platform/Gamepad.hpp"
#include "agi/platform/Input.hpp"
#include "agi/platform/KeyCodes.hpp"
#include "agi/platform/Window.hpp"

// Physics
#include "agi/physics/Collider.hpp"
#include "agi/physics/CollisionFilter.hpp"
#include "agi/physics/CollisionShapes.hpp"
#include "agi/physics/Contact.hpp"
#include "agi/physics/DynamicAabbTree.hpp"
#include "agi/physics/Joint.hpp"
#include "agi/physics/Narrowphase.hpp"
#include "agi/physics/PhysicsMaterial.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include "agi/physics/RigidBody.hpp"
#include "agi/physics/Sensor.hpp"
#include "agi/physics/SpatialQuery.hpp"

// Renderer
#include "agi/renderer/GraphicsDevice.hpp"
#include "agi/renderer/Material.hpp"
#include "agi/renderer/Mesh.hpp"
#include "agi/renderer/Primitives.hpp"
#include "agi/renderer/Renderer.hpp"
#include "agi/renderer/Shader.hpp"
#include "agi/renderer/ShadowMap.hpp"
#include "agi/renderer/Texture2D.hpp"
#include "agi/renderer/Vertex.hpp"

// Scene
#include "agi/scene/Camera.hpp"
#include "agi/scene/Entity.hpp"
#include "agi/scene/Light.hpp"
#include "agi/scene/Scene.hpp"
#include "agi/scene/Transform.hpp"

// Assets & Scene Loading
#include "agi/assets/GltfAsset.hpp"
#include "agi/assets/SceneManifest.hpp"

// Gameplay foundations (v0.6): systemic magic and melee; (v0.6.1) the RPG core;
// (v0.6.2) matter: heat, water, ice, charge and wind; (v0.6.3) organic progression;
// (v0.6.4) inventory and equipment; (v0.6.5) identity, social knowledge, law and rumours.
// v0.6.6 added no gameplay module: joints, sensors, contact events, capsule, hull and
// compound colliders and swept continuous collision are part of agi/physics above.
#include "agi/elements/Elements.hpp"
#include "agi/arcana/Arcana.hpp"
#include "agi/combat/SwordCombat.hpp"
#include "agi/rpg/RpgWorld.hpp"
#include "agi/progression/Progression.hpp"
#include "agi/inventory/Inventory.hpp"
#include "agi/identity/Identity.hpp"
#include "agi/social/Social.hpp"

// Screen-space UI (v0.6.3.1): canvas of rectangles, images and text, and its D3D12 pass
#include "agi/ui/Ui.hpp"
