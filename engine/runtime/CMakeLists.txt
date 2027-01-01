add_library(
  vice_runtime
  STATIC
    src/astronomy.cpp
    src/reality_matrix.cpp
    src/star_catalog.cpp
    src/planets.cpp
    src/night_sky.cpp
    src/environment_debug.cpp
    src/planetary_atmosphere.cpp
    src/planetary_terrain_streaming.cpp
    src/planetary_terrain_gpu.cpp
    src/planetary_terrain_renderer.cpp
    src/planetary_terrain_world.cpp
    src/planetary_terrain_benchmark.cpp
    src/dade.cpp
    src/directional_ray_shadow.cpp
    src/environment_pipeline.cpp
    src/procedural_sky_ibl.cpp
    src/gpu_cluster_instance_remap.cpp
    src/gpu_cluster_visibility.cpp
    src/gpu_draw_batches.cpp
    src/gpu_instance_materials.cpp
    src/gpu_instance_table.cpp
    src/gpu_material_resources.cpp
    src/gpu_material_scene.cpp
    src/gpu_material_table.cpp
    src/gpu_meshlet_table.cpp
    src/gpu_pbr_batches.cpp
    src/gpu_shadow_batches.cpp
    src/gpu_virtual_geometry.cpp
    src/gpu_virtual_geometry_feedback.cpp
    src/gpu_virtual_geometry_feedback_ring.cpp
    src/gpu_virtual_texture_feedback.cpp
    src/gpu_visibility_set.cpp
    src/hiz.cpp
    src/hiz_occlusion.cpp
    src/material_pipeline.cpp
    src/module_loader.cpp
    src/module_paths.cpp
    src/package_metadata.cpp
    src/color_grade.cpp
    src/post_process.cpp
    src/screen_space_ambient_occlusion.cpp
    src/screen_space_reflections.cpp
    src/screen_space_diffuse_gi.cpp
    src/visual_quality.cpp
    src/weather.cpp
    src/weather_sim.cpp
    src/weather_events.cpp
    src/water_surface.cpp
    src/water_surface_renderer.cpp
    src/water_buoyancy.cpp
    src/vegetation_response.cpp
    src/foliage_renderer.cpp
    src/celestial_lod.cpp
    src/atmospheric_polarization.cpp
    src/lunar_terrain.cpp
    src/volumetric_clouds.cpp
    src/ray_diffuse_gi.cpp
    src/ray_diffuse_gi_bridge.cpp
    src/ray_diffuse_gi_denoise.cpp
    src/ray_diffuse_gi_pipeline.cpp
    src/ray_diffuse_gi_settings.cpp
    src/ray_diffuse_gi_temporal.cpp
    src/ray_ambient_occlusion.cpp
    src/ray_ambient_occlusion_denoise.cpp
    src/ray_ambient_occlusion_temporal.cpp
    src/ray_hit_radiance_history.cpp
    src/ray_reflection_history_bridge.cpp
    src/ray_reflections.cpp
    src/ray_tracing_scene.cpp
    src/ray_tracing_scene_executor.cpp
    src/ray_tracing_scene_index_table.cpp
    src/reflection_surface_guide.cpp
    src/render_residency.cpp
    src/render_streaming.cpp
    src/presentation_proxies.cpp
    src/presentation_proxy_session.cpp
    src/vehicle_lamp_projection.cpp
    src/resource_residency.cpp
    src/profile.cpp
    src/render_quality.cpp
    src/runtime.cpp
    src/scene.cpp
    src/skinning.cpp
    src/texture_pipeline.cpp
    src/virtual_geometry.cpp
    src/virtual_geometry_gpu_arena.cpp
    src/virtual_geometry_streaming.cpp
    src/virtual_geometry_submission.cpp
    src/virtual_texture_material_sampling.cpp
    src/virtual_texture_sampling.cpp
    src/virtual_texture_streaming.cpp
    src/visibility.cpp
)

add_library(VICE::Runtime ALIAS vice_runtime)

target_include_directories(
  vice_runtime
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(
  vice_runtime
  PUBLIC
    VICE::Core
    VICE::Math
    VICE::Platform
    VICE::Project
    VICE::Render
    VICE::World
    VICE::Jobs
    VICE::Presentation
)

target_compile_features(vice_runtime PUBLIC cxx_std_23)
vice_enable_warnings(vice_runtime)
if(TARGET vice_rigid_body_world)
  target_sources(vice_runtime PRIVATE src/water_buoyancy_physics.cpp)
  target_link_libraries(vice_runtime PUBLIC VICE::RigidBodyWorld)
  target_compile_definitions(vice_runtime PUBLIC VICE_RUNTIME_AUTHORED_PHYSICS=1)
endif()

add_library(
  vice_runtime_diagnostics
  STATIC
    src/debug.cpp
    src/diagnostics.cpp
    src/status.cpp
)
add_library(VICE::RuntimeDiagnostics ALIAS vice_runtime_diagnostics)

target_include_directories(
  vice_runtime_diagnostics
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(
  vice_runtime_diagnostics
  PUBLIC
    VICE::Jobs
    VICE::Platform
    VICE::Render
    VICE::Simulation
    VICE::World
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_diagnostics PUBLIC cxx_std_23)
vice_enable_warnings(vice_runtime_diagnostics)
if(TARGET vice_rigid_body_world)
  target_link_libraries(vice_runtime_diagnostics PRIVATE VICE::RigidBodyWorld)
  target_compile_definitions(vice_runtime_diagnostics PRIVATE VICE_RUNTIME_AUTHORED_PHYSICS=1)
endif()

add_library(
  vice_runtime_dev_session
  STATIC
    src/checkpoint.cpp
    src/debug_session.cpp
    src/dev_session.cpp
)
add_library(VICE::RuntimeDevSession ALIAS vice_runtime_dev_session)

target_include_directories(
  vice_runtime_dev_session
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_link_libraries(
  vice_runtime_dev_session
  PUBLIC
    VICE::World
    VICE::Presentation
)
target_link_libraries(vice_runtime_dev_session PUBLIC VICE::Platform)
target_compile_features(vice_runtime_dev_session PUBLIC cxx_std_23)
vice_enable_warnings(vice_runtime_dev_session)

if(VICE_BUILD_TESTS)
  add_executable(
    vice_runtime_screen_space_diffuse_gi_tests
    tests/screen_space_diffuse_gi_tests.cpp
  )
  target_link_libraries(
    vice_runtime_screen_space_diffuse_gi_tests
    PRIVATE
      VICE::Runtime
  )
  target_compile_features(vice_runtime_screen_space_diffuse_gi_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_screen_space_diffuse_gi_tests)
  add_test(
    NAME vice_runtime_screen_space_diffuse_gi_tests
    COMMAND vice_runtime_screen_space_diffuse_gi_tests
  )

  add_executable(
    vice_runtime_debug_tests
    tests/debug_tests.cpp
  )
  target_link_libraries(
    vice_runtime_debug_tests
    PRIVATE
      VICE::RuntimeDiagnostics
  )
  target_compile_features(vice_runtime_debug_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_debug_tests)
  add_test(
    NAME vice_runtime_debug_tests
    COMMAND vice_runtime_debug_tests
  )

  add_executable(
    vice_runtime_debug_session_tests
    tests/debug_session_tests.cpp
  )
  target_link_libraries(
    vice_runtime_debug_session_tests
    PRIVATE
      VICE::RuntimeDevSession
  )
  target_compile_features(vice_runtime_debug_session_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_debug_session_tests)
  add_test(
    NAME vice_runtime_debug_session_tests
    COMMAND vice_runtime_debug_session_tests
  )

  add_executable(
    vice_runtime_diagnostics_tests
    tests/diagnostics_tests.cpp
  )
  target_link_libraries(
    vice_runtime_diagnostics_tests
    PRIVATE
      VICE::RuntimeDiagnostics
  )
  target_compile_features(vice_runtime_diagnostics_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_diagnostics_tests)
  add_test(
    NAME vice_runtime_diagnostics_tests
    COMMAND vice_runtime_diagnostics_tests
  )

  add_executable(
    vice_runtime_profile_tests
    tests/profile_tests.cpp
  )
  target_link_libraries(
    vice_runtime_profile_tests
    PRIVATE
      VICE::RuntimeDiagnostics
  )
  target_compile_features(vice_runtime_profile_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_profile_tests)
  add_test(
    NAME vice_runtime_profile_tests
    COMMAND vice_runtime_profile_tests
  )

  add_executable(
    vice_runtime_status_tests
    tests/status_tests.cpp
  )
  target_link_libraries(
    vice_runtime_status_tests
    PRIVATE
      VICE::RuntimeDiagnostics
  )
  target_compile_features(vice_runtime_status_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_status_tests)
  add_test(
    NAME vice_runtime_status_tests
    COMMAND vice_runtime_status_tests
  )

  add_executable(
    vice_runtime_dev_session_tests
    tests/dev_session_tests.cpp
  )
  target_link_libraries(
    vice_runtime_dev_session_tests
    PRIVATE
      VICE::RuntimeDevSession
  )
  target_compile_features(vice_runtime_dev_session_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_dev_session_tests)
  add_test(
    NAME vice_runtime_dev_session_tests
    COMMAND vice_runtime_dev_session_tests
  )
endif()
