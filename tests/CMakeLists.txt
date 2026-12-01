add_executable(agi_tests EngineTests.cpp)

target_link_libraries(agi_tests
    PRIVATE
        agi_engine
        agi_project_warnings
)

agi_apply_optimization_policy(agi_tests)

add_test(NAME agi_engine_tests COMMAND agi_tests)

add_executable(agi_motion_math_tests MotionMathTests.cpp)
target_link_libraries(agi_motion_math_tests PRIVATE agi_project_warnings)
target_include_directories(agi_motion_math_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_math_tests)
add_test(NAME agi_motion_math_tests COMMAND agi_motion_math_tests)

add_executable(agi_motion_skeleton_tests SkeletonTests.cpp)
target_link_libraries(agi_motion_skeleton_tests PRIVATE agi_project_warnings)
target_include_directories(agi_motion_skeleton_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_skeleton_tests)
add_test(NAME agi_motion_skeleton_tests COMMAND agi_motion_skeleton_tests)

add_executable(agi_motion_sampling_tests AnimationSamplingTests.cpp)
target_link_libraries(agi_motion_sampling_tests PRIVATE agi_project_warnings)
target_include_directories(agi_motion_sampling_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_sampling_tests)
add_test(NAME agi_motion_sampling_tests COMMAND agi_motion_sampling_tests)

add_executable(agi_motion_blending_tests PoseBlendingTests.cpp)
target_link_libraries(agi_motion_blending_tests PRIVATE agi_project_warnings)
target_include_directories(agi_motion_blending_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_blending_tests)
add_test(NAME agi_motion_blending_tests COMMAND agi_motion_blending_tests)

add_executable(agi_motion_anchor_continuity_tests MotionAnchorContinuityTests.cpp)
target_link_libraries(agi_motion_anchor_continuity_tests PRIVATE agi_project_warnings)
target_include_directories(agi_motion_anchor_continuity_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_anchor_continuity_tests)
add_test(NAME agi_motion_anchor_continuity_tests COMMAND agi_motion_anchor_continuity_tests)

add_executable(agi_motion_transition_tests MotionTransitionTests.cpp)
target_link_libraries(agi_motion_transition_tests PRIVATE agi_project_warnings)
target_include_directories(agi_motion_transition_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_transition_tests)
add_test(NAME agi_motion_transition_tests COMMAND agi_motion_transition_tests)

add_executable(agi_motion_mask_tests MotionMaskTests.cpp)
target_link_libraries(agi_motion_mask_tests PRIVATE agi_project_warnings)
target_include_directories(agi_motion_mask_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_mask_tests)
add_test(NAME agi_motion_mask_tests COMMAND agi_motion_mask_tests)

add_executable(agi_motion_additive_tests MotionAdditiveTests.cpp)
target_link_libraries(agi_motion_additive_tests PRIVATE agi_project_warnings)
target_include_directories(agi_motion_additive_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_additive_tests)
add_test(NAME agi_motion_additive_tests COMMAND agi_motion_additive_tests)

# AGI Motion M7: the two-bone limb solver, the hand's hold and grip, sockets
# and the mapping of gameplay phases to clip windows (synthetic arm, no asset).
add_executable(agi_motion_equipment_tests MotionEquipmentTests.cpp)
target_link_libraries(agi_motion_equipment_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_motion_equipment_tests)
add_test(NAME agi_motion_equipment_tests COMMAND agi_motion_equipment_tests)

# AGI Motion: skinned glTF import, bind pose, rejection of unsupported data,
# scalar skinning reference (CesiumMan, RiggedFigure and generated files).
add_executable(agi_motion_skinned_import_tests MotionSkinnedImportTests.cpp)
target_link_libraries(agi_motion_skinned_import_tests PRIVATE agi_engine agi_project_warnings)
target_compile_definitions(agi_motion_skinned_import_tests PRIVATE AGI_SOURCE_ROOT="${PROJECT_SOURCE_DIR}")
agi_apply_optimization_policy(agi_motion_skinned_import_tests)
add_test(NAME agi_motion_skinned_import_tests COMMAND agi_motion_skinned_import_tests)

# AGI Motion: GPU skinning (compute) against the CPU reference on a headless
# device with the Debug Layer and GPU-based validation; frames in flight,
# destruction, rejection, no allocation per frame. Desktop resource (below).
add_executable(agi_motion_gpu_skinning_tests MotionGpuSkinningTests.cpp)
target_link_libraries(agi_motion_gpu_skinning_tests PRIVATE agi_engine agi_project_warnings)
target_compile_definitions(agi_motion_gpu_skinning_tests PRIVATE AGI_SOURCE_ROOT="${PROJECT_SOURCE_DIR}")
agi_apply_optimization_policy(agi_motion_gpu_skinning_tests)
add_test(NAME agi_motion_gpu_skinning_tests COMMAND agi_motion_gpu_skinning_tests)
set_tests_properties(agi_motion_gpu_skinning_tests PROPERTIES SKIP_RETURN_CODE 77)

# AGI Motion: locomotion runtime on the real character, headless (planted feet,
# no jumps across ramps and dodges, independence, no allocation per update).
add_executable(agi_motion_character_tests MotionCharacterTests.cpp)
target_link_libraries(agi_motion_character_tests PRIVATE agi_animated_character agi_engine agi_project_warnings)
target_compile_definitions(agi_motion_character_tests PRIVATE AGI_SOURCE_ROOT="${PROJECT_SOURCE_DIR}")
agi_apply_optimization_policy(agi_motion_character_tests)
add_test(NAME agi_motion_character_tests COMMAND agi_motion_character_tests)

# AGI Motion M6: the real controller walks a floor, a ramp and steps; the
# player's body (VillageMotion) is measured against the ground in the world
# (planted-foot slide, depth, float, per-tick jumps). --report prints them.
add_executable(agi_motion_locomotion_tests MotionLocomotionProbe.cpp)
target_link_libraries(agi_motion_locomotion_tests PRIVATE agi_animated_character agi_engine agi_project_warnings)
target_compile_definitions(agi_motion_locomotion_tests PRIVATE AGI_SOURCE_ROOT="${PROJECT_SOURCE_DIR}")
agi_apply_optimization_policy(agi_motion_locomotion_tests)
add_test(NAME agi_motion_locomotion_tests COMMAND agi_motion_locomotion_tests)

# AGI Motion: cost of each stage (sampling, blend, hierarchy, palette, CPU and GPU
# skinning, upload, submission, memory). Timings: not a test.
add_executable(agi_motion_skinning_bench MotionSkinningBench.cpp)
target_link_libraries(agi_motion_skinning_bench PRIVATE agi_animated_character agi_engine agi_project_warnings)
target_compile_definitions(agi_motion_skinning_bench PRIVATE AGI_SOURCE_ROOT="${PROJECT_SOURCE_DIR}")
agi_apply_optimization_policy(agi_motion_skinning_bench)

add_executable(agi_motion_compression_tests MotionCompressionTests.cpp)
target_link_libraries(agi_motion_compression_tests PRIVATE agi_project_warnings)
target_include_directories(agi_motion_compression_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_compression_tests)
add_test(NAME agi_motion_compression_tests COMMAND agi_motion_compression_tests)

add_executable(agi_motion_quantized_tests MotionQuantizedTests.cpp)
target_link_libraries(agi_motion_quantized_tests PRIVATE agi_project_warnings)
target_include_directories(agi_motion_quantized_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_quantized_tests)
add_test(NAME agi_motion_quantized_tests COMMAND agi_motion_quantized_tests)

add_executable(agi_tests_dist_strip DistStripTests.cpp)

target_link_libraries(agi_tests_dist_strip
    PRIVATE
        agi_project_warnings
)
# This is a header-only compile contract, not a test of an instrumented library.
# Linking agi_engine here would mix incompatible ProfileScope definitions.
target_include_directories(agi_tests_dist_strip PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)

agi_apply_optimization_policy(agi_tests_dist_strip)

add_test(NAME agi_dist_strip_tests COMMAND agi_tests_dist_strip)

add_executable(agi_audit_tests AuditTests.cpp)
target_link_libraries(agi_audit_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_audit_tests)
add_test(NAME agi_audit_tests COMMAND agi_audit_tests)

add_executable(agi_gpu_failure_tests GpuFailureTests.cpp)
target_link_libraries(agi_gpu_failure_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_gpu_failure_tests)
add_test(NAME agi_gpu_failure_tests COMMAND agi_gpu_failure_tests)

add_test(NAME agi_gpu_diagnostics COMMAND agi_gpu_failure_tests --require-diagnostics)
set_tests_properties(agi_gpu_diagnostics PROPERTIES SKIP_RETURN_CODE 77)

add_executable(agi_profiler_publication_tests ProfilerPublicationTests.cpp)
target_link_libraries(agi_profiler_publication_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_profiler_publication_tests)
add_test(NAME agi_profiler_publication_tests COMMAND agi_profiler_publication_tests)

add_executable(agi_golden_physics_tests GoldenPhysicsTests.cpp)
target_link_libraries(agi_golden_physics_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_golden_physics_tests)
add_test(NAME agi_golden_physics_tests COMMAND agi_golden_physics_tests)

add_executable(agi_data_foundation_tests DataFoundationTests.cpp)
target_link_libraries(agi_data_foundation_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_data_foundation_tests)
add_test(NAME agi_data_foundation_tests COMMAND agi_data_foundation_tests)

# D3D12 Debug Layer + GPU-based validation over the renderer (diagnostic gate;
# exit 77 = layers unavailable, reported as skipped).
add_executable(agi_gpu_validation_tests GpuValidationTests.cpp)
target_link_libraries(agi_gpu_validation_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_gpu_validation_tests)
add_test(NAME agi_gpu_validation COMMAND agi_gpu_validation_tests)
set_tests_properties(agi_gpu_validation PROPERTIES SKIP_RETURN_CODE 77)

# v0.4: dynamic AABB tree, tree broadphase vs the quadratic oracle, spatial
# queries vs brute-force references.
add_executable(agi_spatial_physics_tests SpatialPhysicsTests.cpp)
target_link_libraries(agi_spatial_physics_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_spatial_physics_tests)
add_test(NAME agi_spatial_physics_tests COMMAND agi_spatial_physics_tests)

# v0.5: kinematic/dynamic/static contact consistency (crush regression, backlog P3).
add_executable(agi_kinematic_contact_tests KinematicContactTests.cpp)
target_link_libraries(agi_kinematic_contact_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_kinematic_contact_tests)
add_test(NAME agi_kinematic_contact_tests COMMAND agi_kinematic_contact_tests)

# v0.5.1: sleeping and wake-up (dormant pairs, support changes, gravity,
# islands) and solver fixes (restitution before warm start, slow kinematic
# press, rolling resistance). `--bench` prints a short resting-scene timing.
add_executable(agi_sleep_solver_tests SleepAndSolverTests.cpp)
target_link_libraries(agi_sleep_solver_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_sleep_solver_tests)
add_test(NAME agi_sleep_solver_tests COMMAND agi_sleep_solver_tests)

# v0.5: character controller (walls, slopes, steps, jumps, crouch, moving
# ground, dynamic bodies, external influences, teleport, lifetime).
add_executable(agi_character_tests CharacterControllerTests.cpp)
target_link_libraries(agi_character_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_character_tests)
add_test(NAME agi_character_tests COMMAND agi_character_tests)

# v0.5: action mapping, dead zones, look math and the first/third-person camera.
add_executable(agi_input_camera_tests InputAndCameraTests.cpp)
target_link_libraries(agi_input_camera_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_input_camera_tests)
add_test(NAME agi_input_camera_tests COMMAND agi_input_camera_tests)

# v0.6.7D: the dodge of the character controller (distance at any tick rate,
# walls, steps, edges, refusals, interruptions) and what the camera shows of it.
add_executable(agi_dodge_tests DodgeTests.cpp)
target_link_libraries(agi_dodge_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_dodge_tests)
add_test(NAME agi_dodge_tests COMMAND agi_dodge_tests)

# v0.5: the character walked through the real Playground level, headless
# (the level source is shared with the agi_playground executable).
add_executable(agi_playground_level_tests PlaygroundLevelTests.cpp)
target_link_libraries(agi_playground_level_tests PRIVATE agi_playground_level agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_playground_level_tests)
add_test(NAME agi_playground_level_tests COMMAND agi_playground_level_tests)

# v0.5.1+ Asset Foundation & Scene Loader tests (glTF/GLB importer, texture
# decoding, GPU AssetCache sharing, frustum culling, data-driven SceneManifest).
add_executable(agi_asset_scene_tests AssetAndSceneTests.cpp)
target_link_libraries(agi_asset_scene_tests PRIVATE agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_asset_scene_tests)
add_test(NAME agi_asset_scene_tests COMMAND agi_asset_scene_tests)

# v0.5.1+ Nordic Living Village headless walk, ramp, interior, and dynamic prop
# collision tests over the real nordic_village.scene manifest.
add_executable(agi_village_level_tests VillageLevelTests.cpp)
target_link_libraries(agi_village_level_tests PRIVATE agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_village_level_tests)
add_test(NAME agi_village_level_tests COMMAND agi_village_level_tests)

# v0.5.3: the physical village against the village that is drawn (archetype
# colliders vs model bounds, terrain colliders vs terrain mesh, props against
# the surface under them, reload). `--report` prints every measurement.
add_executable(agi_village_collision_tests VillageCollisionAuditTests.cpp)
target_link_libraries(agi_village_collision_tests PRIVATE agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_village_collision_tests)
add_test(NAME agi_village_collision_tests COMMAND agi_village_collision_tests)

# v0.6.7C-R1: what is solid against what is drawn, surface by surface (rays from
# the six sides of every static archetype against its model and its bodies).
add_executable(agi_village_surface_tests VillageSurfaceAuditTests.cpp)
target_link_libraries(agi_village_surface_tests PRIVATE agi_visual_world agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_village_surface_tests)
add_test(NAME agi_village_surface_tests COMMAND agi_village_surface_tests)

# Input that begins and ends between two frames (a tap, a release and press):
# every press is one command at any frame rate, through the frame loop of the
# playable executables. `--report` prints the taps sent and lost per frame rate.
add_executable(agi_input_tap_tests InputTapTests.cpp)
target_link_libraries(agi_input_tap_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_input_tap_tests)
add_test(NAME agi_input_tap_tests COMMAND agi_input_tap_tests)

# v0.6 Arcana: manifestations (telekinesis, gravity fields, energy slash,
# enhancement) and the three antimagic artifacts over the real PhysicsWorld
# and CharacterController. `--report` prints the measurements.
add_executable(agi_arcana_tests ArcanaTests.cpp)
target_link_libraries(agi_arcana_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_arcana_tests)
add_test(NAME agi_arcana_tests COMMAND agi_arcana_tests)

# v0.6 sword combat: attack timing, the active window, swept hit detection,
# remembered commands and guard. `--report` prints the measurements.
add_executable(agi_sword_combat_tests SwordCombatTests.cpp)
target_link_libraries(agi_sword_combat_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_sword_combat_tests)
add_test(NAME agi_sword_combat_tests COMMAND agi_sword_combat_tests)

# v0.6.1: PhysicsWorld::impacts(), the record of hard contacts that gameplay
# reads to turn collisions into consequences. Listening must not change the
# simulation. `--report` prints the measurements.
add_executable(agi_contact_impact_tests ContactImpactTests.cpp)
target_link_libraries(agi_contact_impact_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_contact_impact_tests)
add_test(NAME agi_contact_impact_tests COMMAND agi_contact_impact_tests)

# v0.6.1 RPG Core: combatants, attributes, resources, temporary effects and
# the shared damage pipeline (agi::rpg::RpgWorld). `--report` prints the
# measurements.
add_executable(agi_rpg_core_tests RpgCoreTests.cpp)
target_link_libraries(agi_rpg_core_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_rpg_core_tests)
add_test(NAME agi_rpg_core_tests COMMAND agi_rpg_core_tests)

# v0.6: Arcana and sword combat played in the real village without a window,
# through the game logic the executable runs (sandbox/src/arcana/ArcanaGame.cpp),
# plus a Playground rebuild. `--report` prints the measurements.
add_executable(agi_arcana_village_tests ArcanaVillageTests.cpp)
target_link_libraries(agi_arcana_village_tests PRIVATE agi_arcana_game agi_playground_level agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_arcana_village_tests)
add_test(NAME agi_arcana_village_tests COMMAND agi_arcana_village_tests)

# v0.6.1: the RPG core played in the real village through the same game logic:
# costs, damage, resistances, guard, attribution, impacts, defeat and reset,
# and Arcana's event list saturated in every tick. `--report` prints the
# measurements. Shares VillageYardHarness.hpp with the test above.
add_executable(agi_rpg_village_tests RpgVillageTests.cpp)
target_link_libraries(agi_rpg_village_tests PRIVATE agi_arcana_game agi_playground_level agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_rpg_village_tests)
add_test(NAME agi_rpg_village_tests COMMAND agi_rpg_village_tests)

# v0.6.2 Elements: matter as heat, water, ice, charge and wind (agi::elements)
# over the real PhysicsWorld and CharacterController: substances under the same
# heat, combustion and its end, freezing and grip, melting, conduction, wind.
# `--report` prints the measurements, `--bench` times a busy update.
add_executable(agi_elements_tests ElementsTests.cpp)
target_link_libraries(agi_elements_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_elements_tests)
add_test(NAME agi_elements_tests COMMAND agi_elements_tests)

# v0.6.2: Elements played in the real village through the same game logic: the
# five experiments of the delivery as ordinary casts, the three swords on
# elemental manifestations, the RPG core's answer to heat, cold and charge,
# removal, reset and reload. `--report` prints the measurements, `--bench`
# times the game's tick. Shares VillageYardHarness.hpp with the two above.
add_executable(agi_elements_village_tests ElementsVillageTests.cpp)
target_link_libraries(agi_elements_village_tests PRIVATE agi_arcana_game agi_playground_level agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_elements_village_tests)
add_test(NAME agi_elements_village_tests COMMAND agi_elements_village_tests)

# v0.6.3 Organic Progression: agi::progression::ProgressionWorld over a real
# rpg::RpgWorld: practice by result, repetition, the limit of one action,
# freshness, permanent growth against temporary effects, sources, knowledge,
# identity across combatants, save and restore, damaged saves. `--report`
# prints the measurements, `--bench` times a report.
add_executable(agi_progression_tests ProgressionTests.cpp)
target_link_libraries(agi_progression_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_progression_tests)
add_test(NAME agi_progression_tests COMMAND agi_progression_tests)

# v0.6.3: Organic Progression played in the real village through the same game
# logic: the seven experiments of the delivery (practice, artificial
# repetition, knowledge and capacity, permanent development, a unique unlock,
# proficiency and cost, persistence), practice from the results of every
# system, a novice, reset, reload and defeat. `--report` prints the
# measurements, `--only NAME` runs one group, `--bench` times the game's
# tick. Shares VillageYardHarness.hpp with the three above.
add_executable(agi_progression_village_tests ProgressionVillageTests.cpp)
target_link_libraries(agi_progression_village_tests PRIVATE agi_arcana_game agi_playground_level agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_progression_village_tests)
add_test(NAME agi_progression_village_tests COMMAND agi_progression_village_tests)

# v0.6.4 Inventory & Equipment: definitions, instances, carrying, weight,
# equipment through the RPG core, consumables, loose items, what a holder
# knows of an object and is shown of it (Legacies), save and restore, damaged
# saves. `--report` prints the measurements, `--bench` times a tick.
add_executable(agi_inventory_tests InventoryTests.cpp)
target_link_libraries(agi_inventory_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_inventory_tests)
add_test(NAME agi_inventory_tests COMMAND agi_inventory_tests)

# v0.6.4: Inventory & Equipment played in the real village through the same
# game logic: the items the .scene places, picking up and dropping (bodies
# that weigh what the items weigh), every weapon and the fist on the yard's
# targets, armour as worn effects through defeat, reset and a reload,
# consumables, the burden of carrying too much, an object with a history,
# save and restore. `--report` prints the measurements, `--only NAME` runs one
# group, `--bench` times the game's tick. Shares VillageYardHarness.hpp.
add_executable(agi_inventory_village_tests InventoryVillageTests.cpp)
target_link_libraries(agi_inventory_village_tests PRIVATE agi_arcana_game agi_playground_level agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_inventory_village_tests)
add_test(NAME agi_inventory_village_tests COMMAND agi_inventory_village_tests WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# v0.6.5 Identity & Karma: agi::identity::Registry and agi::social::SocialWorld
# over a real PhysicsWorld: events, witnesses (range, view, occlusion,
# identification), knowledge without omniscience, opinions that diverge, law
# apart from morality, rumours (decay, circles, echoes, contradiction), limits,
# save and restore, damaged saves, the steady state. `--report` prints the
# measurements, `--bench` times a record and a rumour.
add_executable(agi_social_tests SocialTests.cpp)
target_link_libraries(agi_social_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_social_tests)
add_test(NAME agi_social_tests COMMAND agi_social_tests)

# v0.6.5: Identity & Karma played in the real village through the same game
# logic: the social yard of the .scene, a blow seen and unseen, a witness
# behind a house, rumours, a lie, reputations that diverge, theft of owned
# goods and their return, help, protection, self-defence, death, save and
# reload, idle ticks. `--report` prints the measurements, `--only NAME` runs
# one group, `--bench` times the game's tick. Shares VillageYardHarness.hpp.
add_executable(agi_social_village_tests SocialVillageTests.cpp)
target_link_libraries(agi_social_village_tests PRIVATE agi_arcana_game agi_playground_level agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_social_village_tests)
add_test(NAME agi_social_village_tests COMMAND agi_social_village_tests WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# v0.6.6A Gravity & Stability: levitation at the edge of a gravity field (the
# bounce across an inverted field's edge, reproduced and settled), ending a
# field, sleep that needs support, isGrounded/isSupported and the seam guard
# under a gravity that is not -Y. `--report` prints the measurements.
add_executable(agi_gravity_stability_tests GravityStabilityTests.cpp)
target_link_libraries(agi_gravity_stability_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_gravity_stability_tests)
add_test(NAME agi_gravity_stability_tests COMMAND agi_gravity_stability_tests)

# v0.6.6B Constraint System: distance, fixed, hinge and slider joints over the
# real step: a pendulum, a tether, a weld through an impact, doors (limits, a
# locked door hit by a crate, a stop), motors, a gate, heavy ends, sleeping and
# wake-up across joints, lifetime, cost. `--report` prints the measurements.
add_executable(agi_joint_tests JointTests.cpp)
target_link_libraries(agi_joint_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_joint_tests)
add_test(NAME agi_joint_tests COMMAND agi_joint_tests)

# v0.6.6C Sensors & Contact Events: enter and exit once, staying as a state,
# sleeping bodies, teleports, removal, filters, a disabled sensor, the
# character's proxies, a fast body through a thin sensor, contact begin and
# end, no effect on the simulation, no allocation. `--report` prints the
# measurements.
add_executable(agi_sensor_tests SensorAndContactEventTests.cpp)
target_link_libraries(agi_sensor_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_sensor_tests)
add_test(NAME agi_sensor_tests COMMAND agi_sensor_tests)

# v0.6.6D Advanced Colliders: capsules, convex hulls and compounds: shapes
# from points and the registry, mass properties, box-shaped hulls against the
# box narrowphase, every type resting on every type, queries against oracles,
# the character over them. `--report` prints the measurements, `--bench` times
# the narrowphase per pair of types.
add_executable(agi_collider_tests ColliderTests.cpp)
target_link_libraries(agi_collider_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_collider_tests)
add_test(NAME agi_collider_tests COMMAND agi_collider_tests)

# v0.6.6E Advanced CCD & Collision Integrity: what must not be passed through.
# Swept bodies against thin walls and each other, a spinning bar, the cost of
# a sweep, a locked door, telekinesis and the character against walls, the
# blade behind obstacles. `--report` prints the measurements.
add_executable(agi_collision_integrity_tests CollisionIntegrityTests.cpp)
target_link_libraries(agi_collision_integrity_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_collision_integrity_tests)
add_test(NAME agi_collision_integrity_tests COMMAND agi_collision_integrity_tests)

# v0.6.6 closing: what a body thrown by telekinesis does to what it hits, with
# the sweep (ArcanaConfig::sweepHeldBodies) and without: barriers, the impact
# that is reported, momentum and energy, the stack. `--report` prints them.
add_executable(agi_telekinesis_throw_tests TelekinesisThrowTests.cpp)
target_link_libraries(agi_telekinesis_throw_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_telekinesis_throw_tests)
add_test(NAME agi_telekinesis_throw_tests COMMAND agi_telekinesis_throw_tests)

# Gate of v0.6.7A: the blade and what is solid (docs/V0_6_7_BLADE_COLLISION.md).
# Registered at the closing of v0.6.6 as a measurement that failed under
# `--gate`; since v0.6.7A the engine keeps a solid sword and the gate is what
# this test runs, here, on every preset: nothing drawn more than 1.5 cm in or
# past something solid at the ticks and between them, the steel its length,
# nothing struck behind an obstacle, blows in the open unchanged. `--report`
# prints every measurement, `--bench` times the solid sword.
add_executable(agi_blade_clearance_tests BladeClearanceTests.cpp)
target_link_libraries(agi_blade_clearance_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_blade_clearance_tests)
add_test(NAME agi_blade_clearance_tests COMMAND agi_blade_clearance_tests --gate)

# v0.6.7C-R1: the sword where there is no room for it (a pose known to be
# inside something is never kept as a pose: the sword is held beside the body,
# drawn back against it, or reported as having nowhere to be, and then it
# strikes nothing). `--report` prints the measurements.
add_executable(agi_blade_recovery_tests BladeRecoveryTests.cpp)
target_link_libraries(agi_blade_recovery_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_blade_recovery_tests)
add_test(NAME agi_blade_recovery_tests COMMAND agi_blade_recovery_tests)

# v0.6.7A: the physical queries a blade needs (a rod in general motion by
# conservative advancement, distance with a sign, the filters), against the
# motion sampled and against the definition of a distance. `--report` prints
# the measurements.
add_executable(agi_rod_motion_tests RodMotionTests.cpp)
target_link_libraries(agi_rod_motion_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_rod_motion_tests)
add_test(NAME agi_rod_motion_tests COMMAND agi_rod_motion_tests)

# v0.6.6F Collision Integrity Lab: the bench the village hosts
# (sandbox/src/lab/CollisionLab.cpp), every station exercised without a
# window: rest and idle cost, doors, the mechanism, the zone, connected
# bodies, the range, the character in the corridor, the blade, lifetime.
# `--report` prints the measurements, `--bench` times the idle bench.
add_executable(agi_collision_lab_tests CollisionLabTests.cpp)
target_link_libraries(agi_collision_lab_tests PRIVATE agi_collision_lab agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_collision_lab_tests)
add_test(NAME agi_collision_lab_tests COMMAND agi_collision_lab_tests)

# v0.6.7A: the blade bench the village hosts (sandbox/src/lab/BladeLab.cpp),
# every station played without a window by a sword held and ticked as the
# game's. `--report` prints the measurements.
add_executable(agi_blade_lab_tests BladeLabTests.cpp)
target_link_libraries(agi_blade_lab_tests PRIVATE agi_blade_lab agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_blade_lab_tests)
add_test(NAME agi_blade_lab_tests COMMAND agi_blade_lab_tests)

# v0.6.7B Directional gravity: the character's frame follows the gravity it
# feels (floors, walls, ceilings, turns in the air and on the ground, changes
# during jumps and falls, no weight, a turn with no room for it, tick rates)
# and the camera's frame is carried with it. `--report` prints the measurements.
add_executable(agi_gravity_frame_tests GravityFrameTests.cpp)
target_link_libraries(agi_gravity_frame_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_gravity_frame_tests)
add_test(NAME agi_gravity_frame_tests COMMAND agi_gravity_frame_tests)

# v0.6.7B: what a tick of the character and a frame of its camera cost, for
# comparing two versions (it builds against any tree since v0.5). A measuring
# tool, not a test: it is not registered with CTest.
# v0.6.7C-R1: what the village's colliders cost (bodies, broadphase, raycasts,
# the character and the sword round a house, the step). Not a test; it builds
# against the tree of v0.6.7C too, so one source measures before and after.
add_executable(agi_village_geometry_bench VillageGeometryBench.cpp)
target_link_libraries(agi_village_geometry_bench PRIVATE agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_village_geometry_bench)

add_executable(agi_character_bench CharacterBench.cpp)
target_link_libraries(agi_character_bench PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_character_bench)

# v0.6.7B: the gravity bench the village hosts (sandbox/src/lab/GravityLab.cpp),
# every station played without a window: the hall's six surfaces, the ring
# walked all the way round, the five zones, changes of gravity while running
# and striking, combat on a wall and on the ceiling with the gate of v0.6.7A
# measured in every frame. `--report` prints the measurements, `--bench` times it.
add_executable(agi_gravity_lab_tests GravityLabTests.cpp)
target_link_libraries(agi_gravity_lab_tests PRIVATE agi_gravity_lab agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_gravity_lab_tests)
add_test(NAME agi_gravity_lab_tests COMMAND agi_gravity_lab_tests)

# v0.6.7C Gravity shift: the caster's own gravity as a manifestation of
# ArcanaWorld (casting and refusals, one per caster, every way it ends and
# what the character keeps, the antimagic guard, regional fields, ownership,
# tick rates), and the reorientation as the game plays it in the village
# (price, sustain, refusals, antimagic, fields, combat during the turn).
# `--report` prints the measurements of both.
add_executable(agi_gravity_shift_tests GravityShiftTests.cpp)
target_link_libraries(agi_gravity_shift_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_gravity_shift_tests)
add_test(NAME agi_gravity_shift_tests COMMAND agi_gravity_shift_tests)
add_executable(agi_reorientation_village_tests ReorientationVillageTests.cpp)
target_link_libraries(agi_reorientation_village_tests PRIVATE agi_arcana_game agi_playground_level agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_reorientation_village_tests)
add_test(NAME agi_reorientation_village_tests COMMAND agi_reorientation_village_tests WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# v0.6.7D: the dodge as the game plays it in the village: stamina, refusal,
# the sword broken off and the attack held for the last stride, the press
# that waits, the walls of a lane.
add_executable(agi_dodge_village_tests DodgeVillageTests.cpp)
target_link_libraries(agi_dodge_village_tests PRIVATE agi_arcana_game agi_playground_level agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_dodge_village_tests)
add_test(NAME agi_dodge_village_tests COMMAND agi_dodge_village_tests WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# AGI Motion M7: the body and the solid sword together in the village and at the
# blade bench (the hand goes to the sword; arm never stretched; same gameplay
# with and without the body; actions on the same frame). --report prints it.
add_executable(agi_motion_combat_tests MotionCombatVillageTests.cpp)
target_link_libraries(agi_motion_combat_tests PRIVATE agi_combat_presentation agi_blade_lab agi_arcana_game agi_playground_level agi_village_assets agi_engine agi_project_warnings)
target_compile_definitions(agi_motion_combat_tests PRIVATE AGI_SOURCE_ROOT="${PROJECT_SOURCE_DIR}")
agi_apply_optimization_policy(agi_motion_combat_tests)
add_test(NAME agi_motion_combat_tests COMMAND agi_motion_combat_tests WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# v0.6.7C-R1: gravity, the sword, the view and the village together, as the
# executable ticks them (the frame the sword is asked for in, the eyes, the
# edges of gravity fields, the roofs and walls of the real houses).
# v0.6.7C-R2: gravity that changes under the player (a field ending, its edge,
# a ceiling, quarter and half turns, overlapping fields, falls, little room, the
# view turned meanwhile, both views, every frame rate): how the body comes back
# into line and lands, and how fast and how smoothly the view's frame turns.
add_executable(agi_gravity_continuity_tests GravityContinuityTests.cpp)
target_link_libraries(agi_gravity_continuity_tests PRIVATE agi_arcana_game agi_playground_level agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_gravity_continuity_tests)
add_test(NAME agi_gravity_continuity_tests COMMAND agi_gravity_continuity_tests WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

add_executable(agi_world_integration_tests WorldIntegrationTests.cpp)
target_link_libraries(agi_world_integration_tests PRIVATE agi_arcana_game agi_visual_world agi_playground_level agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_world_integration_tests)
add_test(NAME agi_world_integration_tests COMMAND agi_world_integration_tests WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

add_executable(agi_ui_tests UiTests.cpp)
target_link_libraries(agi_ui_tests PRIVATE agi_player_ui agi_arcana_game agi_playground_level agi_village_assets agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_ui_tests)
add_test(NAME agi_ui_tests COMMAND agi_ui_tests)
set_tests_properties(agi_ui_tests PROPERTIES SKIP_RETURN_CODE 77)

# v0.6.3.1: the pause and the input gate of the menus, checked in the loop of
# the executable itself (a window opens for a few seconds; no person needed).
add_test(NAME agi_village_ui_check COMMAND agi_village --ui-check WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# Parallel CTest (tools/agi.ps1, test presets): tests that open a window or a
# D3D12 device share the "desktop" lock and never run at the same time as each
# other; the rest run side by side. Labels select a group with ctest -L.
set(AGI_DESKTOP_TESTS
    agi_engine_tests agi_gpu_failure_tests agi_gpu_diagnostics agi_gpu_validation
    agi_data_foundation_tests agi_asset_scene_tests agi_input_tap_tests
    agi_ui_tests agi_village_ui_check agi_motion_gpu_skinning_tests)
set_property(TEST ${AGI_DESKTOP_TESTS} PROPERTY RESOURCE_LOCK desktop)
set_property(TEST ${AGI_DESKTOP_TESTS} APPEND PROPERTY LABELS gpu)
set_property(TEST
    agi_golden_physics_tests agi_spatial_physics_tests agi_kinematic_contact_tests
    agi_sleep_solver_tests agi_contact_impact_tests agi_data_foundation_tests
    agi_gravity_stability_tests agi_joint_tests agi_sensor_tests agi_collider_tests
    agi_collision_integrity_tests agi_collision_lab_tests agi_telekinesis_throw_tests agi_blade_clearance_tests
    agi_rod_motion_tests agi_blade_lab_tests agi_blade_recovery_tests
    APPEND PROPERTY LABELS physics)
set_property(TEST
    agi_playground_level_tests agi_asset_scene_tests agi_village_level_tests
    agi_village_collision_tests agi_arcana_village_tests agi_rpg_village_tests
    agi_elements_village_tests agi_progression_village_tests
    agi_inventory_village_tests agi_social_village_tests agi_ui_tests agi_village_ui_check
    agi_gravity_lab_tests agi_dodge_village_tests agi_motion_combat_tests
    APPEND PROPERTY LABELS village)
set_property(TEST agi_ui_tests agi_village_ui_check agi_input_tap_tests APPEND PROPERTY LABELS ui)
# Under one second in Release: the quick loop while editing rules.
set_property(TEST
    agi_dist_strip_tests agi_audit_tests agi_profiler_publication_tests
    agi_golden_physics_tests agi_kinematic_contact_tests agi_character_tests
    agi_input_camera_tests agi_arcana_tests agi_sword_combat_tests
    agi_contact_impact_tests agi_rpg_core_tests agi_elements_tests
    agi_progression_tests agi_inventory_tests agi_social_tests agi_gravity_frame_tests agi_dodge_tests
    APPEND PROPERTY LABELS fast)
