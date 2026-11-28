#include "PhysicsDemoApp.hpp"
#include <algorithm>
#include <cmath>
#include <format>

namespace agi::physics_demo {

namespace {

constexpr f32   kCellSize   = 40.0f;
constexpr usize kMaxLines   = 9000;  // debug line entities (each line is one thin box)
constexpr u32   kMaxTreeBoxes = 700; // 12 lines each
constexpr f32   kRayLength  = 600.0f;

using Clock = std::chrono::steady_clock;
[[nodiscard]] f64 elapsedUs(Clock::time_point t0) {
    return std::chrono::duration<f64, std::micro>(Clock::now() - t0).count();
}

// xorshift64*: deterministic world layout for a given set of options.
[[nodiscard]] f32 nextUnit(u64& state) {
    state ^= state >> 12u;
    state ^= state << 25u;
    state ^= state >> 27u;
    const u64 r = state * 2685821657736338717ULL;
    return static_cast<f32>((r >> 40u) & 0xFFFFFFu) / static_cast<f32>(0x1000000u);
}

[[nodiscard]] math::Quat rotationFromZ(const math::Vec3& dir) {
    const math::Vec3 z{0.0f, 0.0f, 1.0f};
    const f32 d = math::Vec3::dot(z, dir);
    if (d > 0.99999f) return math::Quat::identity();
    if (d < -0.99999f) return math::Quat::fromAxisAngle({1.0f, 0.0f, 0.0f}, math::kPi);
    return math::Quat::fromAxisAngle(math::Vec3::cross(z, dir), std::acos(std::clamp(d, -1.0f, 1.0f)));
}

[[nodiscard]] math::Vec4 depthColor(u32 depth) {
    static constexpr math::Vec4 kPalette[6] = {
        {1.00f, 0.35f, 0.30f, 1.0f}, {1.00f, 0.75f, 0.20f, 1.0f}, {0.45f, 0.95f, 0.35f, 1.0f},
        {0.25f, 0.85f, 1.00f, 1.0f}, {0.55f, 0.50f, 1.00f, 1.0f}, {1.00f, 0.40f, 0.90f, 1.0f}};
    return kPalette[depth % 6u];
}

constexpr math::Vec4 kColorGroundA{0.36f, 0.46f, 0.32f, 1.0f};
constexpr math::Vec4 kColorGroundB{0.42f, 0.50f, 0.36f, 1.0f};
constexpr math::Vec4 kColorRock{0.55f, 0.53f, 0.50f, 1.0f};
constexpr math::Vec4 kColorHouse{0.72f, 0.62f, 0.50f, 1.0f};
constexpr math::Vec4 kColorCrate{0.95f, 0.58f, 0.22f, 1.0f};
constexpr math::Vec4 kColorBall{0.30f, 0.62f, 1.00f, 1.0f};
constexpr math::Vec4 kColorPlatform{0.30f, 0.90f, 0.45f, 1.0f};
constexpr math::Vec4 kColorProbeHit{1.00f, 0.20f, 0.85f, 1.0f};
constexpr math::Vec4 kColorRayHit{1.00f, 0.90f, 0.10f, 1.0f};
constexpr math::Vec4 kColorCastHit{0.10f, 1.00f, 1.00f, 1.0f};

} // namespace

PhysicsDemoApp::PhysicsDemoApp(const DemoOptions& options)
    : Application(ApplicationConfig{
          .title     = "AGI v0.4 - Physics Demo",
          .width     = 1600,
          .height    = 900,
          .vsync     = options.vsync,
          .resizable = true}),
      m_options(options) {}

bool PhysicsDemoApp::onInit() {
    m_cubeMesh   = Primitives::createCube(device(), 1.0f);
    m_sphereMesh = Primitives::createSphere(device(), 0.5f, 18, 12);
    if (!m_cubeMesh || !m_sphereMesh) {
        AGI_LOG_ERROR("Failed to create demo meshes.");
        return false;
    }
    m_physics.config().broadphaseMode = m_options.bruteForce ? BroadphaseMode::BruteForce : BroadphaseMode::DynamicTree;
    buildWorld();
    if (m_options.headlessSteps > 0u) {
        // Reproducible timing of the same scene without rendering (one fixed
        // step per line every 60 steps; CCD substeps included in the step).
        f64 total = 0.0, worst = 0.0;
        for (u32 s = 1; s <= m_options.headlessSteps; ++s) {
            CpuProfiler::beginFrame();
            m_time += m_physics.config().fixedDeltaTime;
            for (const Platform& p : m_platforms) {
                if (RigidBody* b = m_physics.getBodyMut(p.body)) {
                    b->linearVelocity = {p.amplitude * 0.4f * std::cos(0.4f * m_time + p.phase), 0.0f, 0.0f};
                }
            }
            const auto t0 = Clock::now();
            m_physics.stepFixed(m_physics.config().fixedDeltaTime);
            const f64 us = elapsedUs(t0);
            CpuProfiler::endFrame();
            total += us;
            worst = std::max(worst, us);
            if (s % 60u == 0u || s == 1u) {
                const BroadphaseStats& bp = m_physics.lastBroadphaseStats();
                const CpuFrameProfile prof = CpuProfiler::lastFrameProfile();
                u32 awake = 0;
                f32 maxSpeed = 0.0f;
                for (const RigidBody& b : m_physics.bodies()) {
                    awake += (b.type == BodyType::Dynamic && !b.isSleeping) ? 1u : 0u;
                    if (b.type == BodyType::Dynamic) maxSpeed = std::max(maxSpeed, b.linearVelocity.length());
                }
                AGI_LOG_INFO("step {:5d}: {:8.1f} us | ccd {:2d} | broad {:7.1f} narrow {:7.1f} solver {:7.1f} us | pairs {:5d} cand {:6d} manifolds {:5d} | awake {} | max speed {:.1f} m/s",
                             s, us, m_physics.lastStepStats().ccdSubSteps,
                             prof.zone(ProfileZoneId::PhysicsBroadphase).totalUs, prof.zone(ProfileZoneId::PhysicsNarrowphase).totalUs,
                             prof.zone(ProfileZoneId::PhysicsSolver).totalUs, bp.pairs, bp.candidates,
                             m_physics.activeManifolds().size(), awake, maxSpeed);
            }
        }
        AGI_LOG_INFO("headless: {} steps, mean {:.1f} us, worst {:.1f} us", m_options.headlessSteps,
                     total / m_options.headlessSteps, worst);
        return false;
    }
    if (!m_overlay.create(window().nativeHandle())) {
        AGI_LOG_WARN("Metrics overlay unavailable; metrics go to the window title only.");
    }

    AGI_LOG_INFO("=== AGI v{} Physics Demo ===", kEngineVersion);
    AGI_LOG_INFO("  Botao direito + mouse: olhar | WASD: mover | Espaco/Ctrl: subir/descer | Shift: rapido");
    AGI_LOG_INFO("  Clique esquerdo: raycast do cursor | 1/2/3/4: sonda esfera/caixa/capsula/nenhuma | Scroll: raio");
    AGI_LOG_INFO("  F: impulso radial na sonda | N: lote de estresse | M: remover lote | T: arvore <-> forca bruta");
    AGI_LOG_INFO("  F1: arvore movel/estatica/oculta | Z/X: profundidade | P: pausar | G: sombras | H: overlay | Home: recriar");
    return true;
}

void PhysicsDemoApp::onShutdown() {
    m_overlay.destroy();
}

void PhysicsDemoApp::onResize(u32 width, u32 height) {
    if (height > 0) {
        m_scene.camera().setAspectRatio(static_cast<f32>(width) / static_cast<f32>(height));
    }
}

BodyHandle PhysicsDemoApp::addBody(BodyType type, const Collider& collider, const math::Vec3& pos, const math::Quat& rot,
                                   const math::Vec4& color, bool castsShadow, bool spawned) {
    const EntityHandle eh = m_scene.createEntity();
    Entity& e             = *m_scene.get(eh);
    e.castsShadow         = castsShadow;
    e.transform.position  = pos;
    e.transform.rotation  = rot;
    if (collider.type == ColliderType::Sphere) {
        e.mesh            = m_sphereMesh;
        e.transform.scale = math::Vec3{collider.radius * 2.0f};
    } else {
        e.mesh            = m_cubeMesh;
        e.transform.scale = collider.halfExtents * 2.0f;
    }
    e.material.baseColor        = color;
    e.material.specularStrength = 0.15f;
    e.material.shininess        = 16.0f;

    const PhysicsMaterial mat = (type == BodyType::Static) ? PhysicsMaterial::stone() : PhysicsMaterial::wood();
    const BodyHandle bh       = m_physics.createBody(type, collider, mat, pos, rot, eh);
    m_bodies.push_back(DemoBody{bh, eh, color, spawned});
    return bh;
}

void PhysicsDemoApp::buildWorld() {
    m_scene.clearEntities();
    m_physics.clear();
    m_bodies.clear();
    m_platforms.clear();
    m_lines.clear();
    m_lineCount = m_linesShown = 0;
    m_probeResults.clear();
    m_hasClick = false;
    m_castHit  = {};
    m_rng      = 0x9E3779B97F4A7C15ULL;

    const f32 worldSize = static_cast<f32>(m_options.cells) * kCellSize;
    Camera& cam = m_scene.camera();
    cam.setPerspective(math::radians(60.0f), window().aspectRatio(), 0.2f, 900.0f);
    EnvironmentSettings& env = m_scene.environment();
    env.skyColor         = {0.40f, 0.55f, 0.75f};
    env.groundColor      = {0.16f, 0.15f, 0.13f};
    env.ambientIntensity = 0.55f;
    env.fogColor         = {0.55f, 0.65f, 0.78f};
    env.fogStart         = 120.0f;
    env.fogEnd           = 650.0f;
    DirectionalLight& sun = m_scene.directionalLight();
    sun.direction       = math::Vec3{0.35f, -0.85f, 0.4f}.normalized();
    sun.intensity       = 1.25f;
    sun.castsShadows    = true;
    sun.shadowOrthoSize = 60.0f;
    sun.shadowDistance  = 90.0f;
    m_scene.pointLight().enabled = false;

    // Terrain cells; every fifth cell is a "village" with four times the props.
    for (u32 cz = 0; cz < m_options.cells; ++cz) {
        for (u32 cx = 0; cx < m_options.cells; ++cx) {
            const f32 ox = (static_cast<f32>(cx) + 0.5f) * kCellSize - 0.5f * worldSize;
            const f32 oz = (static_cast<f32>(cz) + 0.5f) * kCellSize - 0.5f * worldSize;
            addBody(BodyType::Static, Collider::makeBox({0.5f * kCellSize, 0.5f, 0.5f * kCellSize}), {ox, -0.5f, oz},
                    math::Quat::identity(), ((cx + cz) % 2u) ? kColorGroundA : kColorGroundB, false, false);
            const bool village = ((cx * 7u + cz * 3u) % 5u) == 0u;
            const u32 props    = village ? m_options.propsPerCell * 4u : m_options.propsPerCell;
            for (u32 p = 0; p < props; ++p) {
                const f32 px = ox + (nextUnit(m_rng) - 0.5f) * (kCellSize - 2.0f);
                const f32 pz = oz + (nextUnit(m_rng) - 0.5f) * (kCellSize - 2.0f);
                const f32 kind = nextUnit(m_rng);
                if (village && kind < 0.35f) { // houses
                    const math::Vec3 he{1.0f + 1.5f * nextUnit(m_rng), 1.0f + 1.5f * nextUnit(m_rng), 1.0f + 1.5f * nextUnit(m_rng)};
                    addBody(BodyType::Static, Collider::makeBox(he), {px, he.y, pz},
                            math::Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, nextUnit(m_rng) * math::kPi), kColorHouse, true, false);
                } else if (kind < 0.75f) { // rocks
                    const math::Vec3 he{0.2f + 0.8f * nextUnit(m_rng), 0.15f + 0.5f * nextUnit(m_rng), 0.2f + 0.8f * nextUnit(m_rng)};
                    addBody(BodyType::Static, Collider::makeBox(he), {px, he.y * 0.6f, pz},
                            math::Quat::fromEuler(nextUnit(m_rng) * 0.6f, nextUnit(m_rng) * 3.0f, nextUnit(m_rng) * 0.6f),
                            kColorRock, true, false);
                } else if (kind < 0.9f) { // boulders
                    const f32 r = 0.3f + 1.2f * nextUnit(m_rng);
                    addBody(BodyType::Static, Collider::makeSphere(r), {px, r * 0.5f, pz}, math::Quat::identity(), kColorRock, true, false);
                } else { // pillars / trees
                    const math::Vec3 he{0.25f, 1.5f + 2.5f * nextUnit(m_rng), 0.25f};
                    addBody(BodyType::Static, Collider::makeBox(he), {px, he.y, pz}, math::Quat::identity(),
                            {0.45f, 0.36f, 0.25f, 1.0f}, true, false);
                }
            }
        }
    }

    // Kinematic platforms sweeping above the props (at ground level they crush
    // dynamic bodies against statics; see the v0.4 Performance Backlog).
    for (int i = 0; i < 4; ++i) {
        const math::Vec3 pos{-30.0f + 20.0f * static_cast<f32>(i), 8.0f, -12.0f + 8.0f * static_cast<f32>(i)};
        const BodyHandle bh = addBody(BodyType::Kinematic, Collider::makeBox({2.5f, 0.3f, 2.5f}), pos,
                                      math::Quat::identity(), kColorPlatform, true, false);
        m_platforms.push_back(Platform{bh, static_cast<f32>(i) * 1.3f, 8.0f});
    }

    spawnBatch(m_options.dynamicBodies, {0.0f, 0.0f, 0.0f});
    for (DemoBody& b : m_bodies) b.spawned = false; // the initial population survives M
    m_physics.updateBroadphase();

    m_camPos   = {0.0f, 35.0f, -55.0f};
    m_camYaw   = 0.0f;
    m_camPitch = math::radians(30.0f);
    AGI_LOG_INFO("World: {} bodies ({} cells, {} m wide)", m_physics.bodyCount(), m_options.cells * m_options.cells, worldSize);
}

void PhysicsDemoApp::spawnBatch(u32 count, const math::Vec3& center) {
    // A rain of crates and balls over a 36 m square, spread in height so they
    // arrive over a few seconds.
    for (u32 i = 0; i < count; ++i) {
        const math::Vec3 pos{center.x + (nextUnit(m_rng) - 0.5f) * 36.0f, center.y + 6.0f + 40.0f * nextUnit(m_rng),
                             center.z + (nextUnit(m_rng) - 0.5f) * 36.0f};
        if (nextUnit(m_rng) < 0.5f) {
            const f32 s = 0.25f + 0.35f * nextUnit(m_rng);
            addBody(BodyType::Dynamic, Collider::makeBox({s, s, s}), pos,
                    math::Quat::fromEuler(nextUnit(m_rng) * 3.0f, nextUnit(m_rng) * 3.0f, 0.0f), kColorCrate, true, true);
        } else {
            addBody(BodyType::Dynamic, Collider::makeSphere(0.25f + 0.35f * nextUnit(m_rng)), pos, math::Quat::identity(),
                    kColorBall, true, true);
        }
    }
}

void PhysicsDemoApp::removeSpawned() {
    usize removed = 0;
    for (const DemoBody& b : m_bodies) {
        if (b.spawned) {
            m_physics.removeBody(b.body);
            m_scene.destroyEntity(b.entity);
            ++removed;
        }
    }
    std::erase_if(m_bodies, [](const DemoBody& b) { return b.spawned; });
    m_status = std::format("removidos {} corpos do estresse", removed);
}

math::Vec3 PhysicsDemoApp::cursorRayDirection() {
    const Camera& cam = m_scene.camera();
    const f32 w = static_cast<f32>(std::max(window().width(), 1u));
    const f32 h = static_cast<f32>(std::max(window().height(), 1u));
    const math::Vec2 mouse = input().mousePosition();
    const f32 ndcX = 2.0f * mouse.x / w - 1.0f;
    const f32 ndcY = 1.0f - 2.0f * mouse.y / h;
    const f32 tanHalf = std::tan(0.5f * cam.fovY());
    return (cam.forward() + cam.right() * (ndcX * tanHalf * cam.aspectRatio()) + cam.up() * (ndcY * tanHalf)).normalized();
}

void PhysicsDemoApp::updateCamera(f32 dt) {
    if (input().isMouseButtonDown(MouseButton::Right)) {
        const math::Vec2 d = input().mouseDelta();
        m_camYaw += d.x * 0.0035f;
        m_camPitch = std::clamp(m_camPitch + d.y * 0.0035f, math::radians(-85.0f), math::radians(85.0f));
    }
    Camera& cam = m_scene.camera();
    cam.setOrientation(m_camPitch, m_camYaw);
    const f32 speed = m_camSpeed * (input().isKeyDown(Key::Shift) ? 4.0f : 1.0f);
    math::Vec3 move{};
    const math::Vec3 fwd = cam.forward();
    const math::Vec3 right = cam.right();
    if (input().isKeyDown(Key::W)) move += fwd;
    if (input().isKeyDown(Key::S)) move -= fwd;
    if (input().isKeyDown(Key::D)) move += right;
    if (input().isKeyDown(Key::A)) move -= right;
    if (input().isKeyDown(Key::Space)) move.y += 1.0f;
    if (input().isKeyDown(Key::Control)) move.y -= 1.0f;
    if (move.lengthSquared() > 1.0e-6f) {
        m_camPos += move.normalized() * (speed * dt);
    }
    cam.setPosition(m_camPos);
}

void PhysicsDemoApp::updateQueries() {
    const Camera& cam = m_scene.camera();
    const math::Vec3 dir = cursorRayDirection();

    // Cursor ray: anchors the region probes and the stress spawner.
    const auto t0 = Clock::now();
    const RaycastHit cursor = m_physics.raycast(cam.position(), dir, kRayLength);
    m_rayUs = elapsedUs(t0);
    m_cursorHit   = cursor.hit;
    m_cursorPoint = cursor.hit ? cursor.point : cam.position() + dir * 60.0f;

    if (input().wasMouseButtonPressed(MouseButton::Left)) {
        m_clickOrigin = cam.position();
        m_clickDir    = dir;
        m_clickHit    = cursor;
        m_hasClick    = true;
        m_status = cursor.hit ? std::format("raycast: corpo #{} a {:.2f} m", cursor.body.index, cursor.distance)
                              : std::string("raycast: nada em 600 m");
    }

    m_probeResults.clear();
    m_castHit = {};
    const auto t1 = Clock::now();
    switch (m_probe) {
        case Probe::Sphere:
            m_physics.overlapSphere(m_cursorPoint, m_probeRadius, m_probeResults);
            break;
        case Probe::Box: {
            const math::Quat q = math::Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, m_camYaw);
            m_physics.overlapBox(m_cursorPoint, {m_probeRadius, 0.5f * m_probeRadius, 0.5f * m_probeRadius}, q, m_probeResults);
            break;
        }
        case Probe::Capsule: {
            // A character-sized capsule cast from the camera along the cursor ray.
            const math::Vec3 start = cam.position() + dir * 2.0f;
            m_castStart = Capsule::upright(start, 0.6f, 0.35f);
            m_castDir   = dir;
            m_castHit   = m_physics.capsuleCast(m_castStart, dir, kRayLength);
            break;
        }
        case Probe::None:
            break;
    }
    m_probeUs = (m_probe == Probe::None) ? 0.0 : elapsedUs(t1);
}

void PhysicsDemoApp::applyBlast() {
    std::vector<BodyHandle> hits;
    m_physics.overlapSphere(m_cursorPoint, m_probeRadius, hits);
    u32 pushed = 0;
    for (const BodyHandle h : hits) {
        RigidBody* b = m_physics.getBodyMut(h);
        if (b == nullptr || !b->hasFiniteMass()) continue;
        math::Vec3 away = b->position - m_cursorPoint;
        const f32 dist  = away.length();
        away = (dist > 1.0e-3f) ? away / dist : math::Vec3{0.0f, 1.0f, 0.0f};
        away.y += 0.8f;
        const f32 falloff = 1.0f - std::min(dist / std::max(m_probeRadius, 0.1f), 1.0f);
        b->applyImpulse(away.normalized() * (b->mass * (4.0f + 10.0f * falloff)));
        ++pushed;
    }
    m_status = std::format("impulso radial: {} corpos acordados", pushed);
}

void PhysicsDemoApp::recolorBodies() {
    for (const DemoBody& d : m_bodies) {
        const RigidBody* b = m_physics.getBody(d.body);
        Entity* e          = m_scene.get(d.entity);
        if (b == nullptr || e == nullptr) continue;
        math::Vec4 c = d.color;
        if (b->type == BodyType::Dynamic && b->isSleeping) {
            c = {c.x * 0.45f + 0.10f, c.y * 0.45f + 0.12f, c.z * 0.45f + 0.30f, 1.0f}; // asleep: dim and blue
        }
        e->material.baseColor = c;
    }
    auto tint = [&](BodyHandle h, const math::Vec4& c) {
        if (const RigidBody* b = m_physics.getBody(h)) {
            if (Entity* e = m_scene.get(b->linkedEntity)) e->material.baseColor = c;
        }
    };
    for (const BodyHandle h : m_probeResults) tint(h, kColorProbeHit);
    if (m_castHit.hit) tint(m_castHit.body, kColorCastHit);
    if (m_hasClick && m_clickHit.hit) tint(m_clickHit.body, kColorRayHit);
}

void PhysicsDemoApp::line(const math::Vec3& a, const math::Vec3& b, const math::Vec4& color, f32 thickness) {
    if (m_lineCount >= kMaxLines) return;
    const math::Vec3 d = b - a;
    const f32 len      = d.length();
    if (!(len > 1.0e-4f)) return;
    if (m_lineCount == m_lines.size()) {
        const EntityHandle eh = m_scene.createEntity();
        Entity& e             = *m_scene.get(eh);
        e.mesh                = m_cubeMesh;
        e.castsShadow         = false;
        e.material.specularStrength = 0.0f;
        m_lines.push_back(eh);
    }
    Entity* e = m_scene.get(m_lines[m_lineCount++]);
    if (e == nullptr) return;
    const math::Vec3 mid = (a + b) * 0.5f;
    if (thickness <= 0.0f) {
        const f32 camDist = (mid - m_camPos).length();
        thickness = 0.02f + 0.0022f * camDist; // stays visible at distance
    }
    e->visible            = true;
    e->transform.position = mid;
    e->transform.rotation = rotationFromZ(d / len);
    e->transform.scale    = {thickness, thickness, len};
    e->material.baseColor = color;
}

void PhysicsDemoApp::wireBox(const AABB& box, const math::Vec4& color) {
    const math::Vec3 lo = box.min, hi = box.max;
    const math::Vec3 c[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z},
                             {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
    static constexpr int kEdges[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto& e : kEdges) line(c[e[0]], c[e[1]], color);
}

void PhysicsDemoApp::wireOrientedBox(const math::Vec3& center, const math::Vec3& he, const math::Quat& q, const math::Vec4& color) {
    math::Vec3 c[8];
    for (int i = 0; i < 8; ++i) {
        const math::Vec3 local{(i & 1) ? he.x : -he.x, (i & 2) ? he.y : -he.y, (i & 4) ? he.z : -he.z};
        c[i] = center + q.rotate(local);
    }
    static constexpr int kEdges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto& e : kEdges) line(c[e[0]], c[e[1]], color);
}

void PhysicsDemoApp::wireSphere(const math::Vec3& center, f32 r, const math::Vec4& color) {
    constexpr int kSegments = 28;
    for (int axis = 0; axis < 3; ++axis) {
        for (int s = 0; s < kSegments; ++s) {
            const f32 a0 = 2.0f * math::kPi * static_cast<f32>(s) / kSegments;
            const f32 a1 = 2.0f * math::kPi * static_cast<f32>(s + 1) / kSegments;
            auto point = [&](f32 a) {
                const f32 u = std::cos(a) * r, v = std::sin(a) * r;
                return axis == 0 ? center + math::Vec3{u, v, 0.0f}
                     : axis == 1 ? center + math::Vec3{u, 0.0f, v}
                                 : center + math::Vec3{0.0f, u, v};
            };
            line(point(a0), point(a1), color);
        }
    }
}

void PhysicsDemoApp::linesEnd() {
    for (usize i = m_lineCount; i < m_linesShown; ++i) {
        if (Entity* e = m_scene.get(m_lines[i])) e->visible = false;
    }
    m_linesShown = m_lineCount;
}

void PhysicsDemoApp::drawBroadphaseTree() {
    m_treeBoxesDrawn = 0;
    if (m_treeView == 0) return;
    const DynamicAabbTree& tree = (m_treeView == 1) ? m_physics.movableTree() : m_physics.staticTree();
    const i32 height     = tree.height();
    const bool leaves    = m_treeDepth > height;
    const f32 maxDist    = leaves ? 80.0f : 400.0f;
    tree.forEachNode([&](const AABB& box, u32 depth, bool leaf, u32) {
        if (m_treeBoxesDrawn >= kMaxTreeBoxes) return;
        const bool selected = leaves ? leaf : (static_cast<i32>(depth) == m_treeDepth || (leaf && static_cast<i32>(depth) < m_treeDepth));
        if (!selected) return;
        const math::Vec3 c = (box.min + box.max) * 0.5f;
        if (!std::isfinite(c.x + c.y + c.z) || (c - m_camPos).length() > maxDist) return;
        wireBox(box, leaves ? math::Vec4{0.95f, 0.95f, 0.30f, 1.0f} : depthColor(depth));
        ++m_treeBoxesDrawn;
    });
}

void PhysicsDemoApp::drawProbe() {
    if (m_hasClick) {
        const math::Vec3 from = m_clickOrigin + m_clickDir * 1.0f;
        const math::Vec3 to   = m_clickHit.hit ? m_clickHit.point : m_clickOrigin + m_clickDir * kRayLength;
        line(from, to, kColorRayHit, 0.04f);
        if (m_clickHit.hit) {
            line(m_clickHit.point, m_clickHit.point + m_clickHit.normal * 1.5f, {1.0f, 0.3f, 0.1f, 1.0f}, 0.06f);
            wireSphere(m_clickHit.point, 0.15f, kColorRayHit);
        }
    }
    switch (m_probe) {
        case Probe::Sphere:
            wireSphere(m_cursorPoint, m_probeRadius, kColorProbeHit);
            break;
        case Probe::Box:
            wireOrientedBox(m_cursorPoint, {m_probeRadius, 0.5f * m_probeRadius, 0.5f * m_probeRadius},
                            math::Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, m_camYaw), kColorProbeHit);
            break;
        case Probe::Capsule: {
            const f32 travel = m_castHit.hit ? m_castHit.distance : 60.0f;
            const math::Vec3 shift = m_castDir * travel;
            const math::Vec3 a = m_castStart.pointA + shift, b = m_castStart.pointB + shift;
            wireSphere(a, m_castStart.radius, kColorCastHit);
            wireSphere(b, m_castStart.radius, kColorCastHit);
            for (int k = 0; k < 4; ++k) {
                const f32 ang = 0.5f * math::kPi * static_cast<f32>(k);
                const math::Vec3 off{std::cos(ang) * m_castStart.radius, 0.0f, std::sin(ang) * m_castStart.radius};
                line(a + off, b + off, kColorCastHit);
            }
            if (m_castHit.hit) {
                line(m_castHit.point, m_castHit.point + m_castHit.normal * 1.2f, {1.0f, 0.3f, 0.1f, 1.0f}, 0.05f);
            }
            break;
        }
        case Probe::None:
            break;
    }
}

void PhysicsDemoApp::onUpdate(f32 dt) {
    m_time += dt;
    if (input().wasKeyPressed(Key::Escape)) {
        window().requestClose();
        return;
    }
    if (input().wasKeyPressed(Key::Home)) {
        buildWorld();
        return;
    }
    if (input().wasKeyPressed(Key::Num1)) m_probe = Probe::Sphere;
    if (input().wasKeyPressed(Key::Num2)) m_probe = Probe::Box;
    if (input().wasKeyPressed(Key::Num3)) m_probe = Probe::Capsule;
    if (input().wasKeyPressed(Key::Num4)) m_probe = Probe::None;
    if (input().wasKeyPressed(Key::P)) m_paused = !m_paused;
    if (input().wasKeyPressed(Key::H)) m_overlay.setVisible(!m_overlay.visible());
    if (input().wasKeyPressed(Key::G)) m_scene.directionalLight().castsShadows = !m_scene.directionalLight().castsShadows;
    if (input().wasKeyPressed(Key::F1)) m_treeView = (m_treeView + 1u) % 3u;
    if (input().wasKeyPressed(Key::Z)) m_treeDepth = std::max(m_treeDepth - 1, 0);
    if (input().wasKeyPressed(Key::X)) m_treeDepth = std::min(m_treeDepth + 1, 64);
    if (input().wasKeyPressed(Key::T)) {
        PhysicsConfig& cfg = m_physics.config();
        cfg.broadphaseMode = (cfg.broadphaseMode == BroadphaseMode::DynamicTree) ? BroadphaseMode::BruteForce : BroadphaseMode::DynamicTree;
        m_status = cfg.broadphaseMode == BroadphaseMode::DynamicTree ? "broadphase: arvores AABB" : "broadphase: forca bruta O(N^2)";
    }
    const f32 wheel = input().scrollDelta();
    if (std::fabs(wheel) > 1.0e-4f) {
        if (m_probe == Probe::None) {
            m_camSpeed = std::clamp(m_camSpeed * (wheel > 0.0f ? 1.25f : 0.8f), 2.0f, 200.0f);
        } else {
            m_probeRadius = std::clamp(m_probeRadius * (wheel > 0.0f ? 1.15f : 0.87f), 0.25f, 80.0f);
        }
    }

    updateCamera(dt);

    if (input().wasKeyPressed(Key::N)) {
        spawnBatch(m_options.stressBatch, {m_cursorPoint.x, std::max(m_cursorPoint.y, 0.0f), m_cursorPoint.z});
        m_status = std::format("estresse: +{} corpos (total {})", m_options.stressBatch, m_physics.bodyCount());
    }
    if (input().wasKeyPressed(Key::M)) removeSpawned();
    if (input().wasKeyPressed(Key::F)) applyBlast();

    // Kinematic platforms: velocity-driven so the solver sees their motion.
    for (const Platform& p : m_platforms) {
        if (RigidBody* b = m_physics.getBodyMut(p.body)) {
            b->linearVelocity = {p.amplitude * 0.4f * std::cos(0.4f * m_time + p.phase), 0.0f, 0.0f};
        }
    }

    const auto t0 = Clock::now();
    m_stepsThisFrame = m_paused ? 0u : m_physics.step(dt);
    m_stepUs = elapsedUs(t0);
    m_physics.syncToScene(m_scene);

    updateQueries();
    recolorBodies();
    linesBegin();
    drawBroadphaseTree();
    drawProbe();
    linesEnd();
    updateOverlay(dt);
}

void PhysicsDemoApp::updateOverlay(f32 dt) {
    m_frameUsAccum += static_cast<f64>(dt) * 1.0e6;
    m_stepUsAccum  += m_stepUs;
    ++m_framesAccum;
    m_overlayTimer += dt;
    if (m_overlayTimer < 0.25f) return;

    const f64 frameMs = m_frameUsAccum / m_framesAccum / 1000.0;
    const f64 stepMs  = m_stepUsAccum / m_framesAccum / 1000.0;
    m_overlayTimer = 0.0f;
    m_frameUsAccum = m_stepUsAccum = 0.0;
    m_framesAccum  = 0;

    u32 statics = 0, kinematics = 0, awake = 0, asleep = 0;
    for (const RigidBody& b : m_physics.bodies()) {
        if (b.type == BodyType::Static) ++statics;
        else if (b.type == BodyType::Kinematic) ++kinematics;
        else if (b.isSleeping) ++asleep;
        else ++awake;
    }
    const BroadphaseStats& bp = m_physics.lastBroadphaseStats();
    const bool tree = m_physics.config().broadphaseMode == BroadphaseMode::DynamicTree;
    const CpuFrameProfile prof = CpuProfiler::lastFrameProfile();
    std::string zones = "zonas: n/d (perfil sem profiler)";
    if constexpr (CpuProfiler::isEnabled()) {
        zones = std::format("broad {:.0f} us | narrow {:.0f} us | solver {:.0f} us",
                            prof.zone(ProfileZoneId::PhysicsBroadphase).totalUs,
                            prof.zone(ProfileZoneId::PhysicsNarrowphase).totalUs,
                            prof.zone(ProfileZoneId::PhysicsSolver).totalUs);
    }
    const char* probeName = m_probe == Probe::Sphere ? "esfera" : m_probe == Probe::Box ? "caixa" : m_probe == Probe::Capsule ? "capsula (cast)" : "nenhuma";
    std::string probeLine;
    if (m_probe == Probe::Capsule) {
        probeLine = m_castHit.hit ? std::format("capsula atinge #{} a {:.2f} m{}", m_castHit.body.index, m_castHit.distance,
                                                m_castHit.startPenetrating ? " (penetrando)" : "")
                                  : std::string("capsula: sem contato");
    } else if (m_probe != Probe::None) {
        probeLine = std::format("{} r={:.1f} m: {} corpos", probeName, m_probeRadius, m_probeResults.size());
    }
    const std::string treeName = m_treeView == 0 ? std::string("oculta")
        : std::format("{} prof. {} ({} caixas)", m_treeView == 1 ? "movel" : "estatica",
                      m_treeDepth > (m_treeView == 1 ? bp.movableHeight : bp.staticHeight) ? std::string("folhas") : std::to_string(m_treeDepth),
                      m_treeBoxesDrawn);

    const std::string text = std::format(
        "AGI v{} Physics Demo   {:.0f} FPS  frame {:.2f} ms{}\n"
        "Corpos {}  estaticos {} | cinematicos {} | dinamicos {} acordados, {} dormindo\n"
        "Broadphase [{}]  pares {}  candidatos {}  consultantes {}\n"
        "  atualizados {}  reinseridos {}  transferencias {}  fila {}\n"
        "  arvore estatica h={} ({} proxies) | movel h={} ({} proxies)\n"
        "Passo fisico {:.2f} ms ({} passos/frame)  manifolds {}\n"
        "  {}\n"
        "Consultas: raycast do cursor {:.1f} us | sonda {:.1f} us\n"
        "  {}\n"
        "Arvore: {}\n"
        "{}\n"
        "\n"
        "RMB+mouse olhar  WASD/Espaco/Ctrl mover  Shift rapido  LMB raycast\n"
        "1 esfera 2 caixa 3 capsula 4 nenhuma  Scroll raio  F impulso\n"
        "N +{} corpos  M remove lote  T arvore/forca bruta  P pausa\n"
        "F1 arvore movel/estatica/oculta  Z/X profundidade  G sombras  H overlay",
        kEngineVersion, 1000.0 / std::max(frameMs, 1.0e-3), frameMs, m_paused ? "  [PAUSADO]" : "",
        m_physics.bodyCount(), statics, kinematics, awake, asleep,
        tree ? "arvores AABB" : "FORCA BRUTA O(N^2)", bp.pairs, bp.candidates, bp.queriers,
        bp.proxiesRefreshed, bp.proxiesReinserted, bp.treeTransfers, m_physics.pendingProxyUpdates(),
        bp.staticHeight, bp.staticProxies, bp.movableHeight, bp.movableProxies,
        stepMs, m_stepsThisFrame, m_physics.activeManifolds().size(),
        zones, m_rayUs, m_probeUs, probeLine, treeName, m_status, m_options.stressBatch);
    m_overlay.update(text);
    window().setTitle(std::format("AGI v{} Physics Demo | {:.0f} FPS | {} corpos | passo {:.2f} ms | {}",
                                  kEngineVersion, 1000.0 / std::max(frameMs, 1.0e-3), m_physics.bodyCount(), stepMs,
                                  tree ? "arvores" : "forca bruta"));
}

void PhysicsDemoApp::onRender() {
    const math::Vec3& fog = m_scene.environment().fogColor;
    device().beginFrame({fog.x, fog.y, fog.z, 1.0f});
    const math::Vec3 focus = m_camPos + m_scene.camera().forward() * 30.0f;
    renderer().renderScene(device(), m_scene, {focus.x, 0.0f, focus.z});
    device().endFrame();
}

} // namespace agi::physics_demo
