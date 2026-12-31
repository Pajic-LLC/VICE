add_executable(vice_runtime_gamepad_input_tests runtime_gamepad_input_tests.cpp)
target_link_libraries(vice_runtime_gamepad_input_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_gamepad_input_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gamepad_input_tests)
add_test(NAME vice_runtime_gamepad_input_tests COMMAND vice_runtime_gamepad_input_tests)

add_executable(vice_core_tests core_tests.cpp)
target_link_libraries(vice_core_tests PRIVATE VICE::Core)
target_compile_features(vice_core_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_core_tests)
add_test(NAME vice_core_tests COMMAND vice_core_tests)

add_executable(vice_math_tests math_tests.cpp)
target_link_libraries(vice_math_tests PRIVATE VICE::Math)
target_compile_features(vice_math_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_math_tests)
add_test(NAME vice_math_tests COMMAND vice_math_tests)

add_executable(vice_jobs_tests jobs_tests.cpp)
target_link_libraries(vice_jobs_tests PRIVATE VICE::Jobs)
target_compile_features(vice_jobs_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_jobs_tests)
add_test(NAME vice_jobs_tests COMMAND vice_jobs_tests)

add_executable(vice_platform_tests platform_tests.cpp)
target_link_libraries(vice_platform_tests PRIVATE VICE::Platform)
target_compile_features(vice_platform_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_platform_tests)
add_test(NAME vice_platform_tests COMMAND vice_platform_tests)

add_executable(vice_render_tests render_tests.cpp)
target_link_libraries(vice_render_tests PRIVATE VICE::Render)
target_compile_features(vice_render_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_render_tests)
add_test(NAME vice_render_tests COMMAND vice_render_tests)

add_executable(vice_skin_influence_bounds_tests skin_influence_bounds_tests.cpp)
target_link_libraries(vice_skin_influence_bounds_tests PRIVATE VICE::Presentation)
target_compile_features(vice_skin_influence_bounds_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_skin_influence_bounds_tests)
add_test(NAME vice_skin_influence_bounds_tests COMMAND vice_skin_influence_bounds_tests)

add_executable(vice_compute_rhi_smoke_tests compute_rhi_smoke_tests.cpp)
target_link_libraries(vice_compute_rhi_smoke_tests PRIVATE VICE::Render)
target_compile_features(vice_compute_rhi_smoke_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_compute_rhi_smoke_tests)
add_test(NAME vice_compute_rhi_smoke_tests COMMAND vice_compute_rhi_smoke_tests)

add_executable(
  vice_gpu_material_selection_smoke_tests
  gpu_material_selection_smoke_tests.cpp
)
target_link_libraries(vice_gpu_material_selection_smoke_tests PRIVATE VICE::Render)
target_compile_features(vice_gpu_material_selection_smoke_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_gpu_material_selection_smoke_tests)
add_test(
  NAME vice_gpu_material_selection_smoke_tests
  COMMAND vice_gpu_material_selection_smoke_tests
)

add_executable(vice_indexed_indirect_draw_tests indexed_indirect_draw_tests.cpp)
target_link_libraries(vice_indexed_indirect_draw_tests PRIVATE VICE::Render)
target_compile_features(vice_indexed_indirect_draw_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_indexed_indirect_draw_tests)
add_test(NAME vice_indexed_indirect_draw_tests COMMAND vice_indexed_indirect_draw_tests)

add_executable(vice_depth_state_tests depth_state_tests.cpp)
target_link_libraries(vice_depth_state_tests PRIVATE VICE::Render)
target_compile_features(vice_depth_state_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_depth_state_tests)
add_test(NAME vice_depth_state_tests COMMAND vice_depth_state_tests)

add_executable(vice_depth_only_render_pass_tests depth_only_render_pass_tests.cpp)
target_link_libraries(vice_depth_only_render_pass_tests PRIVATE VICE::Render)
target_compile_features(vice_depth_only_render_pass_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_depth_only_render_pass_tests)
add_test(NAME vice_depth_only_render_pass_tests COMMAND vice_depth_only_render_pass_tests)

add_executable(vice_offscreen_color_render_pass_tests offscreen_color_render_pass_tests.cpp)
target_link_libraries(vice_offscreen_color_render_pass_tests PRIVATE VICE::Render)
target_compile_features(vice_offscreen_color_render_pass_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_offscreen_color_render_pass_tests)
add_test(NAME vice_offscreen_color_render_pass_tests COMMAND vice_offscreen_color_render_pass_tests)

add_executable(vice_texture_mip_upload_tests texture_mip_upload_tests.cpp)
target_link_libraries(vice_texture_mip_upload_tests PRIVATE VICE::Render)
target_compile_features(vice_texture_mip_upload_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_texture_mip_upload_tests)
add_test(NAME vice_texture_mip_upload_tests COMMAND vice_texture_mip_upload_tests)

add_executable(vice_hdr_tone_map_tests hdr_tone_map_tests.cpp)
target_link_libraries(vice_hdr_tone_map_tests PRIVATE VICE::Render)
target_compile_features(vice_hdr_tone_map_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_hdr_tone_map_tests)
add_test(NAME vice_hdr_tone_map_tests COMMAND vice_hdr_tone_map_tests)

add_executable(vice_runtime_post_process_tests runtime_post_process_tests.cpp)
target_link_libraries(vice_runtime_post_process_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_post_process_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_post_process_tests)
add_test(NAME vice_runtime_post_process_tests COMMAND vice_runtime_post_process_tests)

add_executable(vice_runtime_low_tier_cloud_tests runtime_low_tier_cloud_tests.cpp)
target_link_libraries(vice_runtime_low_tier_cloud_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_low_tier_cloud_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_low_tier_cloud_tests)
add_test(NAME vice_runtime_low_tier_cloud_tests COMMAND vice_runtime_low_tier_cloud_tests)

add_executable(vice_runtime_screen_space_diffuse_gi_dispatch_tests runtime_screen_space_diffuse_gi_dispatch_tests.cpp)
target_link_libraries(vice_runtime_screen_space_diffuse_gi_dispatch_tests PRIVATE VICE::Runtime VICE::Render)
target_compile_features(vice_runtime_screen_space_diffuse_gi_dispatch_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_screen_space_diffuse_gi_dispatch_tests)
add_test(NAME vice_runtime_screen_space_diffuse_gi_dispatch_tests COMMAND vice_runtime_screen_space_diffuse_gi_dispatch_tests)

add_executable(
  vice_runtime_scene_ray_tracing_telemetry_tests
  runtime_scene_ray_tracing_telemetry_tests.cpp
)
target_link_libraries(
  vice_runtime_scene_ray_tracing_telemetry_tests
  PRIVATE VICE::Runtime
)
target_compile_features(vice_runtime_scene_ray_tracing_telemetry_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_scene_ray_tracing_telemetry_tests)
add_test(
  NAME vice_runtime_scene_ray_tracing_telemetry_tests
  COMMAND vice_runtime_scene_ray_tracing_telemetry_tests
)

add_executable(vice_mesh_input_tests mesh_input_tests.cpp)
target_link_libraries(vice_mesh_input_tests PRIVATE VICE::Render)
target_compile_features(vice_mesh_input_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_mesh_input_tests)
add_test(NAME vice_mesh_input_tests COMMAND vice_mesh_input_tests)

add_executable(vice_shader_asset_tests shader_asset_tests.cpp)
target_link_libraries(vice_shader_asset_tests PRIVATE VICE::Render)
target_compile_features(vice_shader_asset_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_shader_asset_tests)
add_test(NAME vice_shader_asset_tests COMMAND vice_shader_asset_tests)

add_executable(vice_pipeline_layout_tests pipeline_layout_tests.cpp)
target_link_libraries(vice_pipeline_layout_tests PRIVATE VICE::Render)
target_compile_features(vice_pipeline_layout_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_pipeline_layout_tests)
add_test(NAME vice_pipeline_layout_tests COMMAND vice_pipeline_layout_tests)

if(WIN32)
  add_executable(vice_d3d12_root_signature_tests d3d12_root_signature_tests.cpp)
  target_link_libraries(vice_d3d12_root_signature_tests PRIVATE VICE::Render d3d12)
  target_compile_features(vice_d3d12_root_signature_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_d3d12_root_signature_tests)
  add_test(NAME vice_d3d12_root_signature_tests COMMAND vice_d3d12_root_signature_tests)

  add_executable(vice_d3d12_compute_pipeline_tests d3d12_compute_pipeline_tests.cpp)
  target_include_directories(
    vice_d3d12_compute_pipeline_tests
    PRIVATE
      ${CMAKE_SOURCE_DIR}/engine/render/src/d3d12
  )
  target_link_libraries(
    vice_d3d12_compute_pipeline_tests
    PRIVATE
      VICE::Render
      d3d12
      d3dcompiler
      dxgi
  )
  target_compile_features(vice_d3d12_compute_pipeline_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_d3d12_compute_pipeline_tests)
  add_test(NAME vice_d3d12_compute_pipeline_tests COMMAND vice_d3d12_compute_pipeline_tests)
endif()

if(APPLE)
  enable_language(OBJCXX)
  find_library(METAL_FRAMEWORK_TEST Metal REQUIRED)
  add_executable(vice_metal_compute_pipeline_tests metal_compute_pipeline_tests.mm)
  target_include_directories(
    vice_metal_compute_pipeline_tests
    PRIVATE
      ${CMAKE_SOURCE_DIR}/engine/render/src/metal
  )
  target_link_libraries(
    vice_metal_compute_pipeline_tests
    PRIVATE
      VICE::Render
      ${METAL_FRAMEWORK_TEST}
  )
  target_compile_features(vice_metal_compute_pipeline_tests PRIVATE cxx_std_23)
  set_target_properties(
    vice_metal_compute_pipeline_tests
    PROPERTIES
      OBJCXX_STANDARD 23
      OBJCXX_STANDARD_REQUIRED YES
      OBJCXX_EXTENSIONS NO
  )
  set_source_files_properties(
    metal_compute_pipeline_tests.mm
    PROPERTIES COMPILE_OPTIONS "-fobjc-arc"
  )
  vice_enable_warnings(vice_metal_compute_pipeline_tests)
  add_test(NAME vice_metal_compute_pipeline_tests COMMAND vice_metal_compute_pipeline_tests)
endif()

if(APPLE)
  add_executable(vice_planetary_terrain_metal_pipeline_tests planetary_terrain_metal_pipeline_tests.cpp)
  target_link_libraries(vice_planetary_terrain_metal_pipeline_tests PRIVATE VICE::Runtime)
  target_compile_features(vice_planetary_terrain_metal_pipeline_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_planetary_terrain_metal_pipeline_tests)
  add_test(
    NAME vice_planetary_terrain_metal_pipeline_tests
    COMMAND vice_planetary_terrain_metal_pipeline_tests
  )
endif()

add_executable(vice_world_tests world_tests.cpp)
target_link_libraries(vice_world_tests PRIVATE VICE::World)
target_compile_features(vice_world_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_world_tests)
add_test(NAME vice_world_tests COMMAND vice_world_tests)

add_executable(vice_planetary_body_tests planetary_body_tests.cpp)
target_link_libraries(vice_planetary_body_tests PRIVATE VICE::World)
target_compile_features(vice_planetary_body_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_planetary_body_tests)
add_test(NAME vice_planetary_body_tests COMMAND vice_planetary_body_tests)

add_executable(vice_planetary_orbit_tests planetary_orbit_tests.cpp)
target_link_libraries(vice_planetary_orbit_tests PRIVATE VICE::World)
target_compile_features(vice_planetary_orbit_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_planetary_orbit_tests)
add_test(NAME vice_planetary_orbit_tests COMMAND vice_planetary_orbit_tests)

add_executable(vice_planetary_system_tests planetary_system_tests.cpp)
target_link_libraries(vice_planetary_system_tests PRIVATE VICE::World)
target_compile_features(vice_planetary_system_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_planetary_system_tests)
add_test(NAME vice_planetary_system_tests COMMAND vice_planetary_system_tests)

add_executable(vice_planetary_terrain_tests planetary_terrain_tests.cpp)
target_link_libraries(vice_planetary_terrain_tests PRIVATE VICE::World)
target_compile_features(vice_planetary_terrain_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_planetary_terrain_tests)
add_test(NAME vice_planetary_terrain_tests COMMAND vice_planetary_terrain_tests)

add_executable(vice_planetary_collision_tests planetary_collision_tests.cpp)
target_link_libraries(vice_planetary_collision_tests PRIVATE VICE::World)
target_compile_features(vice_planetary_collision_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_planetary_collision_tests)
add_test(NAME vice_planetary_collision_tests COMMAND vice_planetary_collision_tests)


add_executable(vice_planetary_terrain_world_tests planetary_terrain_world_tests.cpp)
target_link_libraries(vice_planetary_terrain_world_tests PRIVATE VICE::Runtime)
target_compile_features(vice_planetary_terrain_world_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_planetary_terrain_world_tests)
add_test(NAME vice_planetary_terrain_world_tests COMMAND vice_planetary_terrain_world_tests)

add_executable(vice_planetary_terrain_renderer_tests planetary_terrain_renderer_tests.cpp)
target_link_libraries(vice_planetary_terrain_renderer_tests PRIVATE VICE::Runtime)
target_compile_features(vice_planetary_terrain_renderer_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_planetary_terrain_renderer_tests)
add_test(NAME vice_planetary_terrain_renderer_tests COMMAND vice_planetary_terrain_renderer_tests)

add_executable(vice_planetary_terrain_gpu_tests planetary_terrain_gpu_tests.cpp)
target_link_libraries(vice_planetary_terrain_gpu_tests PRIVATE VICE::Runtime)
target_compile_features(vice_planetary_terrain_gpu_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_planetary_terrain_gpu_tests)
add_test(NAME vice_planetary_terrain_gpu_tests COMMAND vice_planetary_terrain_gpu_tests)

add_executable(vice_planetary_terrain_streaming_tests planetary_terrain_streaming_tests.cpp)
target_link_libraries(vice_planetary_terrain_streaming_tests PRIVATE VICE::Runtime VICE::Jobs)
target_compile_features(vice_planetary_terrain_streaming_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_planetary_terrain_streaming_tests)
add_test(NAME vice_planetary_terrain_streaming_tests COMMAND vice_planetary_terrain_streaming_tests)

if(TARGET vice_rigid_body_world)
  add_executable(vice_planetary_terrain_physics_tests planetary_terrain_physics_tests.cpp)
  target_link_libraries(vice_planetary_terrain_physics_tests PRIVATE VICE::RigidBodyWorld)
  target_compile_features(vice_planetary_terrain_physics_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_planetary_terrain_physics_tests)
  add_test(NAME vice_planetary_terrain_physics_tests COMMAND vice_planetary_terrain_physics_tests)
endif()

add_executable(vice_reflection_probe_tests reflection_probe_tests.cpp)
target_link_libraries(vice_reflection_probe_tests PRIVATE VICE::Runtime VICE::World)
target_compile_features(vice_reflection_probe_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_reflection_probe_tests)
add_test(NAME vice_reflection_probe_tests COMMAND vice_reflection_probe_tests)

add_executable(vice_runtime_weather_tests runtime_weather_tests.cpp)
target_link_libraries(vice_runtime_weather_tests PRIVATE VICE::Runtime VICE::World)
target_compile_features(vice_runtime_weather_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_weather_tests)
add_test(NAME vice_runtime_weather_tests COMMAND vice_runtime_weather_tests)

add_executable(vice_runtime_atmosphere_tests runtime_atmosphere_tests.cpp)
target_link_libraries(vice_runtime_atmosphere_tests PRIVATE VICE::Runtime VICE::World)
target_compile_features(vice_runtime_atmosphere_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_atmosphere_tests)
add_test(NAME vice_runtime_atmosphere_tests COMMAND vice_runtime_atmosphere_tests)

add_executable(vice_screen_space_reflections_tests screen_space_reflections_tests.cpp)
target_link_libraries(vice_screen_space_reflections_tests PRIVATE VICE::Runtime)
target_compile_features(vice_screen_space_reflections_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_screen_space_reflections_tests)
add_test(NAME vice_screen_space_reflections_tests COMMAND vice_screen_space_reflections_tests)

add_executable(vice_runtime_point_shadow_tests runtime_point_shadow_tests.cpp)
target_link_libraries(vice_runtime_point_shadow_tests PRIVATE VICE::Runtime VICE::World)
target_compile_features(vice_runtime_point_shadow_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_point_shadow_tests)
add_test(NAME vice_runtime_point_shadow_tests COMMAND vice_runtime_point_shadow_tests)

add_executable(vice_world_light_tests world_light_tests.cpp)
target_link_libraries(vice_world_light_tests PRIVATE VICE::World)
target_compile_features(vice_world_light_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_world_light_tests)
add_test(NAME vice_world_light_tests COMMAND vice_world_light_tests)

add_executable(vice_world_primitives_tests world_primitives_tests.cpp)
target_link_libraries(vice_world_primitives_tests PRIVATE VICE::World)
target_compile_features(vice_world_primitives_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_world_primitives_tests)
add_test(NAME vice_world_primitives_tests COMMAND vice_world_primitives_tests)

add_executable(vice_world_region_bounds_tests world_region_bounds_tests.cpp)
target_link_libraries(vice_world_region_bounds_tests PRIVATE VICE::World)
target_compile_features(vice_world_region_bounds_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_world_region_bounds_tests)
add_test(NAME vice_world_region_bounds_tests COMMAND vice_world_region_bounds_tests)

add_executable(vice_simulation_tests simulation_tests.cpp)
target_link_libraries(vice_simulation_tests PRIVATE VICE::Simulation)
target_compile_features(vice_simulation_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_simulation_tests)
add_test(NAME vice_simulation_tests COMMAND vice_simulation_tests)

add_executable(vice_weapon_tests weapon_tests.cpp)
target_link_libraries(vice_weapon_tests PRIVATE VICE::Runtime)
target_compile_features(vice_weapon_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_weapon_tests)
add_test(NAME vice_weapon_tests COMMAND vice_weapon_tests)

if(TARGET vice_rigid_body_world AND TARGET vice_world_cooker_lib)
  add_executable(vice_authored_simulation_tests authored_simulation_tests.cpp)
  target_link_libraries(vice_authored_simulation_tests PRIVATE VICE::RigidBodyWorld VICE::WorldCooker VICE::Jobs)
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_authored_simulation_tests PRIVATE VICE::EditorPreview VICE::EditorState)
    target_compile_definitions(vice_authored_simulation_tests PRIVATE VICE_TEST_EDITOR_PREVIEW=1)
  endif()
  target_compile_features(vice_authored_simulation_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_authored_simulation_tests)
  add_test(NAME vice_authored_simulation_tests COMMAND vice_authored_simulation_tests)
  if(TARGET vice_mesh_cooker_lib)
    add_executable(vice_runtime_collision_mesh_index_tests runtime_collision_mesh_index_tests.cpp)
    target_link_libraries(vice_runtime_collision_mesh_index_tests PRIVATE VICE::Runtime VICE::Render VICE::World VICE::RigidBodyWorld VICE::WorldCooker VICE::MeshCooker VICE::Jobs)
    target_compile_definitions(vice_runtime_collision_mesh_index_tests PRIVATE VICE_TEST_ACTUAL_COLLISION_RESET=1)
    target_compile_features(vice_runtime_collision_mesh_index_tests PRIVATE cxx_std_23)
    vice_enable_warnings(vice_runtime_collision_mesh_index_tests)
    add_test(NAME vice_runtime_collision_mesh_index_tests COMMAND vice_runtime_collision_mesh_index_tests)
  endif()
endif()

if(TARGET vice_mesh_cooker_lib)
  add_executable(vice_runtime_static_mesh_reclaim_tests runtime_static_mesh_reclaim_tests.cpp)
  target_link_libraries(vice_runtime_static_mesh_reclaim_tests PRIVATE VICE::Runtime VICE::Render VICE::World VICE::MeshCooker)
  target_compile_features(vice_runtime_static_mesh_reclaim_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_static_mesh_reclaim_tests)
  add_test(NAME vice_runtime_static_mesh_reclaim_tests COMMAND vice_runtime_static_mesh_reclaim_tests)
  add_executable(vice_runtime_authored_tangent_reclaim_tests runtime_authored_tangent_reclaim_tests.cpp)
  target_link_libraries(vice_runtime_authored_tangent_reclaim_tests PRIVATE VICE::Runtime VICE::Render VICE::World VICE::MeshCooker)
  target_compile_features(vice_runtime_authored_tangent_reclaim_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_authored_tangent_reclaim_tests)
  add_test(NAME vice_runtime_authored_tangent_reclaim_tests COMMAND vice_runtime_authored_tangent_reclaim_tests)
endif()

add_executable(vice_entity_binding_tests entity_binding_tests.cpp)
target_link_libraries(vice_entity_binding_tests PRIVATE VICE::SimulationWorld)
target_compile_features(vice_entity_binding_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_entity_binding_tests)
add_test(NAME vice_entity_binding_tests COMMAND vice_entity_binding_tests)

if(VICE_ENABLE_JOLT_RIGID_BODY)
  add_executable(vice_ragdoll_session_portable_tests ragdoll_session_portable_tests.cpp)
  target_link_libraries(vice_ragdoll_session_portable_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_ragdoll_session_portable_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_ragdoll_session_portable_tests)
  add_test(NAME vice_ragdoll_session_portable_tests COMMAND vice_ragdoll_session_portable_tests)

  add_executable(vice_contact_support_patch_jolt_tests contact_support_patch_jolt_tests.cpp)
  target_link_libraries(vice_contact_support_patch_jolt_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_contact_support_patch_jolt_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_contact_support_patch_jolt_tests)
  add_test(NAME vice_contact_support_patch_jolt_tests COMMAND vice_contact_support_patch_jolt_tests)

  add_executable(vice_active_balance_jolt_tests active_balance_jolt_tests.cpp)
  target_link_libraries(vice_active_balance_jolt_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_active_balance_jolt_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_active_balance_jolt_tests)
  add_test(NAME vice_active_balance_jolt_tests COMMAND vice_active_balance_jolt_tests)

  add_executable(vice_ragdoll_session_jolt_tests ragdoll_session_jolt_tests.cpp)
  target_link_libraries(vice_ragdoll_session_jolt_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_ragdoll_session_jolt_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_ragdoll_session_jolt_tests)
  add_test(NAME vice_ragdoll_session_jolt_tests COMMAND vice_ragdoll_session_jolt_tests)

  add_executable(vice_grounded_pose_alignment_tests grounded_pose_alignment_tests.cpp)
  target_link_libraries(vice_grounded_pose_alignment_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_grounded_pose_alignment_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_grounded_pose_alignment_tests)
  add_test(NAME vice_grounded_pose_alignment_tests COMMAND vice_grounded_pose_alignment_tests)

  add_executable(vice_absolute_angular_drive_tests absolute_angular_drive_tests.cpp)
  target_link_libraries(vice_absolute_angular_drive_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_absolute_angular_drive_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_absolute_angular_drive_tests)
  add_test(NAME vice_absolute_angular_drive_tests COMMAND vice_absolute_angular_drive_tests)

  add_executable(vice_rigid_body_tests rigid_body_tests.cpp)
  target_link_libraries(
    vice_rigid_body_tests
    PRIVATE
      VICE::RigidBody
      VICE::SimulationWorld
      VICE::World
  )
  target_compile_features(vice_rigid_body_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_tests)
  add_test(NAME vice_rigid_body_tests COMMAND vice_rigid_body_tests)

  add_executable(vice_rigid_body_debug_tests rigid_body_debug_tests.cpp)
  target_link_libraries(vice_rigid_body_debug_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_rigid_body_debug_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_debug_tests)
  add_test(NAME vice_rigid_body_debug_tests COMMAND vice_rigid_body_debug_tests)

  add_executable(vice_rigid_body_ccd_tests rigid_body_ccd_tests.cpp)
  target_link_libraries(vice_rigid_body_ccd_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_rigid_body_ccd_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_ccd_tests)
  add_test(NAME vice_rigid_body_ccd_tests COMMAND vice_rigid_body_ccd_tests)

  add_executable(vice_rigid_body_character_tests rigid_body_character_tests.cpp)
  target_link_libraries(vice_rigid_body_character_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_rigid_body_character_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_character_tests)
  add_test(NAME vice_rigid_body_character_tests COMMAND vice_rigid_body_character_tests)

  add_executable(vice_rigid_body_character_world_tests rigid_body_character_world_tests.cpp)
  target_link_libraries(vice_rigid_body_character_world_tests PRIVATE VICE::RigidBodyWorld)
  target_compile_features(vice_rigid_body_character_world_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_character_world_tests)
  add_test(NAME vice_rigid_body_character_world_tests COMMAND vice_rigid_body_character_world_tests)

  add_executable(
    vice_rigid_body_character_orchestration_tests
    rigid_body_character_orchestration_tests.cpp
  )
  target_link_libraries(
    vice_rigid_body_character_orchestration_tests
    PRIVATE VICE::RigidBodyWorld
  )
  target_compile_features(vice_rigid_body_character_orchestration_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_character_orchestration_tests)
  add_test(
    NAME vice_rigid_body_character_orchestration_tests
    COMMAND vice_rigid_body_character_orchestration_tests
  )

  add_executable(vice_rigid_body_jobs_tests rigid_body_jobs_tests.cpp)
  target_link_libraries(vice_rigid_body_jobs_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_rigid_body_jobs_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_jobs_tests)
  add_test(NAME vice_rigid_body_jobs_tests COMMAND vice_rigid_body_jobs_tests)

  add_executable(vice_rigid_body_constraint_tests rigid_body_constraint_tests.cpp)
  target_link_libraries(vice_rigid_body_constraint_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_rigid_body_constraint_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_constraint_tests)
  add_test(NAME vice_rigid_body_constraint_tests COMMAND vice_rigid_body_constraint_tests)

  add_executable(vice_rigid_body_contact_tests rigid_body_contact_tests.cpp)
  target_link_libraries(vice_rigid_body_contact_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_rigid_body_contact_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_contact_tests)
  add_test(NAME vice_rigid_body_contact_tests COMMAND vice_rigid_body_contact_tests)

  add_executable(vice_rigid_body_query_tests rigid_body_query_tests.cpp)
  target_link_libraries(vice_rigid_body_query_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_rigid_body_query_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_query_tests)
  add_test(NAME vice_rigid_body_query_tests COMMAND vice_rigid_body_query_tests)

  add_executable(vice_rigid_body_geometry_tests rigid_body_geometry_tests.cpp)
  target_link_libraries(vice_rigid_body_geometry_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_rigid_body_geometry_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_geometry_tests)
  add_test(NAME vice_rigid_body_geometry_tests COMMAND vice_rigid_body_geometry_tests)

  add_executable(vice_rigid_body_heightfield_tests rigid_body_heightfield_tests.cpp)
  target_link_libraries(vice_rigid_body_heightfield_tests PRIVATE VICE::RigidBody)
  target_compile_features(vice_rigid_body_heightfield_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_heightfield_tests)
  add_test(NAME vice_rigid_body_heightfield_tests COMMAND vice_rigid_body_heightfield_tests)

  add_executable(vice_rigid_body_world_tests rigid_body_world_tests.cpp)
  target_link_libraries(vice_rigid_body_world_tests PRIVATE VICE::RigidBodyWorld)
  target_compile_features(vice_rigid_body_world_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_rigid_body_world_tests)
  add_test(NAME vice_rigid_body_world_tests COMMAND vice_rigid_body_world_tests)
endif()

if(VICE_BUILD_TOOLS)
  add_executable(vice_rig_pbr_import_tests rig_pbr_import_tests.cpp)
  target_link_libraries(vice_rig_pbr_import_tests PRIVATE VICE::PresentationCooker VICE::TextureCooker VICE::MeshCooker VICE::RenderMaterialCooker VICE::WorldCooker VICE::Runtime)
  target_compile_features(vice_rig_pbr_import_tests PRIVATE cxx_std_23)
  target_compile_definitions(vice_rig_pbr_import_tests PRIVATE VICE_TEXTURED_RIG_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/rig_pbr_import_fixture.gltf")
  vice_enable_warnings(vice_rig_pbr_import_tests)
  add_test(NAME vice_rig_pbr_import_tests COMMAND vice_rig_pbr_import_tests)

  add_executable(vice_environment_asset_tests environment_asset_tests.cpp)
  target_link_libraries(vice_environment_asset_tests PRIVATE VICE::EnvironmentCooker VICE::Render)
  target_compile_features(vice_environment_asset_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_environment_asset_tests)
  add_test(NAME vice_environment_asset_tests COMMAND vice_environment_asset_tests)

  add_executable(vice_environment_hdr_source_tests environment_hdr_source_tests.cpp)
  target_link_libraries(vice_environment_hdr_source_tests PRIVATE VICE::EnvironmentCooker VICE::Render)
  target_compile_features(vice_environment_hdr_source_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_environment_hdr_source_tests)
  add_test(NAME vice_environment_hdr_source_tests COMMAND vice_environment_hdr_source_tests)

  add_executable(vice_runtime_environment_color_tests runtime_environment_color_tests.cpp)
  target_link_libraries(vice_runtime_environment_color_tests PRIVATE VICE::EnvironmentCooker VICE::Runtime)
  target_compile_features(vice_runtime_environment_color_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_environment_color_tests)
  add_test(NAME vice_runtime_environment_color_tests COMMAND vice_runtime_environment_color_tests)

  add_executable(vice_runtime_authored_environment_weather_tests runtime_authored_environment_weather_tests.cpp)
  target_link_libraries(vice_runtime_authored_environment_weather_tests PRIVATE VICE::EnvironmentCooker VICE::Runtime)
  target_compile_features(vice_runtime_authored_environment_weather_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_authored_environment_weather_tests)
  add_test(NAME vice_runtime_authored_environment_weather_tests COMMAND vice_runtime_authored_environment_weather_tests)

  add_executable(vice_runtime_zero_environment_night_sky_tests runtime_zero_environment_night_sky_tests.cpp)
  target_link_libraries(vice_runtime_zero_environment_night_sky_tests PRIVATE VICE::Runtime)
  target_compile_features(vice_runtime_zero_environment_night_sky_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_zero_environment_night_sky_tests)
  add_test(NAME vice_runtime_zero_environment_night_sky_tests COMMAND vice_runtime_zero_environment_night_sky_tests)

  add_executable(vice_runtime_celestial_shadow_tests runtime_celestial_shadow_tests.cpp)
  target_link_libraries(vice_runtime_celestial_shadow_tests PRIVATE VICE::Runtime)
  target_compile_features(vice_runtime_celestial_shadow_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_celestial_shadow_tests)
  add_test(NAME vice_runtime_celestial_shadow_tests COMMAND vice_runtime_celestial_shadow_tests)

  add_executable(vice_shader_cooker_tests shader_cooker_tests.cpp)
  target_link_libraries(vice_shader_cooker_tests PRIVATE VICE::ShaderCooker)
  target_compile_features(vice_shader_cooker_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_shader_cooker_tests)
  add_test(NAME vice_shader_cooker_tests COMMAND vice_shader_cooker_tests)

  add_executable(vice_mesh_asset_tests mesh_asset_tests.cpp)
  target_link_libraries(vice_mesh_asset_tests PRIVATE VICE::MeshCooker VICE::Render)
  target_compile_features(vice_mesh_asset_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_mesh_asset_tests)
  add_test(NAME vice_mesh_asset_tests COMMAND vice_mesh_asset_tests)

  add_executable(vice_mesh_asset_v5_tests mesh_asset_v5_tests.cpp)
  target_link_libraries(vice_mesh_asset_v5_tests PRIVATE VICE::MeshCooker VICE::Render)
  target_compile_features(vice_mesh_asset_v5_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_mesh_asset_v5_tests)
  add_test(NAME vice_mesh_asset_v5_tests COMMAND vice_mesh_asset_v5_tests)

  if(VICE_ENABLE_JOLT_RIGID_BODY)
    add_executable(vice_collision_cooker_tests collision_cooker_tests.cpp)
    target_link_libraries(vice_collision_cooker_tests PRIVATE VICE::CollisionCooker)
    target_compile_features(vice_collision_cooker_tests PRIVATE cxx_std_23)
    vice_enable_warnings(vice_collision_cooker_tests)
    add_test(NAME vice_collision_cooker_tests COMMAND vice_collision_cooker_tests)

    add_executable(
      vice_collision_cooker_heightfield_guard_tests
      collision_cooker_heightfield_guard_tests.cpp
    )
    target_link_libraries(
      vice_collision_cooker_heightfield_guard_tests
      PRIVATE VICE::CollisionCooker
    )
    target_compile_features(vice_collision_cooker_heightfield_guard_tests PRIVATE cxx_std_23)
    vice_enable_warnings(vice_collision_cooker_heightfield_guard_tests)
    add_test(
      NAME vice_collision_cooker_heightfield_guard_tests
      COMMAND vice_collision_cooker_heightfield_guard_tests
    )

    add_executable(vice_collision_import_tests collision_import_tests.cpp)
    target_link_libraries(vice_collision_import_tests PRIVATE VICE::CollisionImport)
    target_compile_features(vice_collision_import_tests PRIVATE cxx_std_23)
    vice_enable_warnings(vice_collision_import_tests)
    add_test(NAME vice_collision_import_tests COMMAND vice_collision_import_tests)
  endif()
endif()

add_executable(vice_runtime_fallback_lighting_tests runtime_fallback_lighting_tests.cpp)
target_link_libraries(vice_runtime_fallback_lighting_tests PRIVATE VICE::Render VICE::Math)
target_compile_features(vice_runtime_fallback_lighting_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_fallback_lighting_tests)
add_test(NAME vice_runtime_fallback_lighting_tests COMMAND vice_runtime_fallback_lighting_tests)

add_executable(vice_planetary_atmosphere_tests planetary_atmosphere_tests.cpp)
target_link_libraries(vice_planetary_atmosphere_tests PRIVATE VICE::Runtime)
target_compile_features(vice_planetary_atmosphere_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_planetary_atmosphere_tests)
add_test(NAME vice_planetary_atmosphere_tests COMMAND vice_planetary_atmosphere_tests)

add_executable(vice_runtime_astronomy_tests runtime_astronomy_tests.cpp)
target_link_libraries(vice_runtime_astronomy_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_astronomy_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_astronomy_tests)
add_test(NAME vice_runtime_astronomy_tests COMMAND vice_runtime_astronomy_tests)

add_executable(vice_runtime_environment_debug_tests runtime_environment_debug_tests.cpp)
target_link_libraries(vice_runtime_environment_debug_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_environment_debug_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_environment_debug_tests)
add_test(NAME vice_runtime_environment_debug_tests COMMAND vice_runtime_environment_debug_tests)

add_executable(vice_runtime_procedural_sky_ibl_tests runtime_procedural_sky_ibl_tests.cpp)
target_link_libraries(vice_runtime_procedural_sky_ibl_tests PRIVATE VICE::Runtime VICE::Render)
target_include_directories(vice_runtime_procedural_sky_ibl_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/runtime/src)
target_compile_features(vice_runtime_procedural_sky_ibl_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_procedural_sky_ibl_tests)
add_test(NAME vice_runtime_procedural_sky_ibl_tests COMMAND vice_runtime_procedural_sky_ibl_tests)

add_executable(vice_animation_mix_tests animation_mix_tests.cpp)
target_link_libraries(vice_animation_mix_tests PRIVATE VICE::Presentation VICE::PresentationCooker VICE::MeshCooker VICE::WorldCooker)
target_compile_definitions(vice_animation_mix_tests PRIVATE VICE_PRESENTATION_EXAMPLE="${PROJECT_SOURCE_DIR}/examples/presentation-playground")
target_compile_features(vice_animation_mix_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_animation_mix_tests)
add_test(NAME vice_animation_mix_tests COMMAND vice_animation_mix_tests)

if(_vice_runtime_ray_shadow_target)
  foreach(_stage IN ITEMS vertex fragment)
    if(_stage STREQUAL "vertex")
      set(_entry depth_test_vs)
    else()
      set(_entry depth_test_fs)
    endif()
    set(_out "${CMAKE_BINARY_DIR}/cooked/vice_material_depth_test_${_stage}")
    vice_add_cooked_shader(NAME vice_material_depth_test_${_stage}_shader
      INPUT "${CMAKE_CURRENT_SOURCE_DIR}/material_depth_fixture.hlsl" OUTPUT "${_out}"
      ENTRY "${_entry}" STAGE "${_stage}" TARGET "${_vice_runtime_ray_shadow_target}"
      SHADER_MODEL 6.0 DXC "${_vice_runtime_ray_shadow_dxc}"
      METAL_SHADER_CONVERTER "${_vice_runtime_ray_shadow_metal_converter}")
  endforeach()
  vice_add_cooked_shader(NAME vice_model_layout_test_vertex_shader
    INPUT "${PROJECT_SOURCE_DIR}/assets/shaders/vice_gpu_pbr_surface.hlsl"
    OUTPUT "${CMAKE_BINARY_DIR}/cooked/vice_model_layout_test_vertex"
    ENTRY vice_gpu_pbr_vs STAGE vertex TARGET "${_vice_runtime_ray_shadow_target}"
    SHADER_MODEL 6.0 DXC "${_vice_runtime_ray_shadow_dxc}"
    METAL_SHADER_CONVERTER "${_vice_runtime_ray_shadow_metal_converter}")
  add_executable(vice_runtime_material_depth_tests runtime_material_depth_tests.cpp)
  target_link_libraries(vice_runtime_material_depth_tests PRIVATE VICE::Runtime)
  target_compile_features(vice_runtime_material_depth_tests PRIVATE cxx_std_23)
  target_compile_definitions(vice_runtime_material_depth_tests PRIVATE
    VICE_MODEL_TEST_VS="${CMAKE_BINARY_DIR}/cooked/vice_model_layout_test_vertex/shader.vice.json"
    VICE_DEPTH_TEST_VS="${CMAKE_BINARY_DIR}/cooked/vice_material_depth_test_vertex/shader.vice.json"
    VICE_DEPTH_TEST_FS="${CMAKE_BINARY_DIR}/cooked/vice_material_depth_test_fragment/shader.vice.json")
  add_dependencies(vice_runtime_material_depth_tests vice_material_depth_test_vertex_shader vice_material_depth_test_fragment_shader vice_model_layout_test_vertex_shader)
  vice_enable_warnings(vice_runtime_material_depth_tests)
  add_test(NAME vice_runtime_material_depth_tests COMMAND vice_runtime_material_depth_tests)
endif()

add_executable(vice_articulated_world_skinning_tests articulated_world_skinning_tests.cpp)
target_link_libraries(vice_articulated_world_skinning_tests PRIVATE VICE::Runtime VICE::Presentation VICE::World)
target_compile_features(vice_articulated_world_skinning_tests PRIVATE cxx_std_23)
target_compile_definitions(vice_articulated_world_skinning_tests PRIVATE VICE_ARTICULATED_FULL_RUNTIME_TEST=1)
vice_enable_warnings(vice_articulated_world_skinning_tests)
add_test(NAME vice_articulated_world_skinning_tests COMMAND vice_articulated_world_skinning_tests)

if(VICE_ENABLE_JOLT_RIGID_BODY)
  add_executable(vice_articulated_authored_world_jolt_tests articulated_authored_world_jolt_tests.cpp)
  target_link_libraries(vice_articulated_authored_world_jolt_tests PRIVATE VICE::RigidBodyWorld VICE::Presentation VICE::World VICE::Jobs)
  target_compile_features(vice_articulated_authored_world_jolt_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_articulated_authored_world_jolt_tests)
  add_test(NAME vice_articulated_authored_world_jolt_tests COMMAND vice_articulated_authored_world_jolt_tests)
  add_executable(vice_grounded_pose_world_tests grounded_pose_world_tests.cpp)
  target_link_libraries(vice_grounded_pose_world_tests PRIVATE VICE::RigidBodyWorld VICE::Presentation VICE::World VICE::Jobs)
  target_compile_features(vice_grounded_pose_world_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_grounded_pose_world_tests)
  add_test(NAME vice_grounded_pose_world_tests COMMAND vice_grounded_pose_world_tests)
endif()
if(VICE_ENABLE_JOLT_RIGID_BODY)
  add_executable(vice_articulated_host_leases_tests articulated_host_leases_tests.cpp)
  target_link_libraries(vice_articulated_host_leases_tests PRIVATE VICE::RigidBodyWorld VICE::World)
  target_compile_features(vice_articulated_host_leases_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_articulated_host_leases_tests)
  add_test(NAME vice_articulated_host_leases_tests COMMAND vice_articulated_host_leases_tests)
endif()

add_executable(vice_runtime_developer_hud_tests runtime_developer_hud_tests.cpp)
target_link_libraries(vice_runtime_developer_hud_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_developer_hud_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_developer_hud_tests)
add_test(NAME vice_runtime_developer_hud_tests COMMAND vice_runtime_developer_hud_tests)

add_executable(vice_render_quality_tests render_quality_tests.cpp)
target_link_libraries(vice_render_quality_tests PRIVATE VICE::Runtime)
target_compile_features(vice_render_quality_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_render_quality_tests)
add_test(NAME vice_render_quality_tests COMMAND vice_render_quality_tests)

add_executable(vice_async_submission_tests async_submission_tests.cpp)
target_link_libraries(vice_async_submission_tests PRIVATE VICE::Render)
target_compile_features(vice_async_submission_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_async_submission_tests)
add_test(NAME vice_async_submission_tests COMMAND vice_async_submission_tests)

add_executable(vice_dynamic_resolution_tests dynamic_resolution_tests.cpp)
target_link_libraries(vice_dynamic_resolution_tests PRIVATE VICE::Runtime)
target_compile_features(vice_dynamic_resolution_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_dynamic_resolution_tests)
add_test(NAME vice_dynamic_resolution_tests COMMAND vice_dynamic_resolution_tests)

add_executable(vice_tone_map_frame_ring_tests tone_map_frame_ring_tests.cpp)
target_link_libraries(vice_tone_map_frame_ring_tests PRIVATE VICE::Render)
target_compile_features(vice_tone_map_frame_ring_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_tone_map_frame_ring_tests)
add_test(NAME vice_tone_map_frame_ring_tests COMMAND vice_tone_map_frame_ring_tests)

add_executable(vice_upscaler_decorator_tests upscaler_decorator_tests.cpp)
target_link_libraries(vice_upscaler_decorator_tests PRIVATE VICE::Render)
target_compile_features(vice_upscaler_decorator_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_upscaler_decorator_tests)
add_test(NAME vice_upscaler_decorator_tests COMMAND vice_upscaler_decorator_tests)

add_executable(vice_temporal_upscaler_tests temporal_upscaler_tests.cpp)
target_link_libraries(vice_temporal_upscaler_tests PRIVATE VICE::Render)
target_compile_features(vice_temporal_upscaler_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_temporal_upscaler_tests)
add_test(NAME vice_temporal_upscaler_tests COMMAND vice_temporal_upscaler_tests)

add_subdirectory(virtual_texture_filter)

add_subdirectory(compute_skinning)

add_executable(vice_runtime_sun_shadow_tests runtime_sun_shadow_tests.cpp)
target_link_libraries(vice_runtime_sun_shadow_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_sun_shadow_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_sun_shadow_tests)
add_test(NAME vice_runtime_sun_shadow_tests COMMAND vice_runtime_sun_shadow_tests)
