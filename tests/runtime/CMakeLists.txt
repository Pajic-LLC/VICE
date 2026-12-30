function(vice_add_runtime_module_fixture target source)
  add_library(${target} MODULE ${source})
  target_include_directories(
    ${target}
    PRIVATE
      "${PROJECT_SOURCE_DIR}/engine/runtime/include"
  )
  target_compile_features(${target} PRIVATE cxx_std_23)
  set_target_properties(
    ${target}
    PROPERTIES
      PREFIX ""
      CXX_VISIBILITY_PRESET hidden
      VISIBILITY_INLINES_HIDDEN YES
  )
  if(APPLE)
    set_target_properties(${target} PROPERTIES SUFFIX ".dylib")
  endif()
  vice_enable_warnings(${target})
endfunction()

vice_add_runtime_module_fixture(vice_runtime_test_module test_game_module.cpp)
vice_add_runtime_module_fixture(vice_runtime_legacy_module test_legacy_game_module.cpp)
vice_add_runtime_module_fixture(vice_runtime_bad_module test_bad_game_module.cpp)
vice_add_runtime_module_fixture(vice_runtime_incompatible_module test_incompatible_game_module.cpp)
# Exercise actual host load/callback extent negotiation for every opt-in combination.
foreach(mode RANGE 0 3)
  vice_add_runtime_module_fixture(vice_runtime_pad_module_${mode} test_gamepad_module.cpp)
  target_compile_definitions(vice_runtime_pad_module_${mode} PRIVATE VICE_GAMEPAD_FIXTURE_MODE=${mode})
endforeach()

add_executable(
  vice_runtime_tests
  ../runtime_tests.cpp
)

target_link_libraries(
  vice_runtime_tests
  PRIVATE
    VICE::Runtime
)

add_dependencies(
  vice_runtime_tests
  vice_runtime_test_module
  vice_runtime_legacy_module
  vice_runtime_bad_module
  vice_runtime_incompatible_module
)

target_compile_definitions(
  vice_runtime_tests
  PRIVATE
    VICE_RUNTIME_LEGACY_MODULE="$<TARGET_FILE:vice_runtime_legacy_module>"
    VICE_RUNTIME_TEST_MODULE="$<TARGET_FILE:vice_runtime_test_module>"
    VICE_RUNTIME_BAD_MODULE="$<TARGET_FILE:vice_runtime_bad_module>"
    VICE_RUNTIME_INCOMPATIBLE_MODULE="$<TARGET_FILE:vice_runtime_incompatible_module>"
)

target_compile_features(vice_runtime_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_tests)
add_test(NAME vice_runtime_tests COMMAND vice_runtime_tests)

add_executable(vice_runtime_render_resolution_tests ../runtime_render_resolution_tests.cpp)
target_link_libraries(vice_runtime_render_resolution_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_render_resolution_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_render_resolution_tests)
add_test(NAME vice_runtime_render_resolution_tests COMMAND vice_runtime_render_resolution_tests)

add_executable(vice_runtime_gamepad_module_tests ../runtime_gamepad_module_tests.cpp)
target_link_libraries(vice_runtime_gamepad_module_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_gamepad_module_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gamepad_module_tests)
foreach(mode RANGE 0 3)
  add_dependencies(vice_runtime_gamepad_module_tests vice_runtime_pad_module_${mode})
  target_compile_definitions(vice_runtime_gamepad_module_tests PRIVATE
    VICE_RUNTIME_PAD_MODULE_${mode}="$<TARGET_FILE:vice_runtime_pad_module_${mode}>")
endforeach()
add_test(NAME vice_runtime_gamepad_module_tests COMMAND vice_runtime_gamepad_module_tests)
# Independently exercise all three append-only host-table opt-ins, plus
# actual update-only visual writes and physical/base readback isolation.
add_executable(vice_runtime_visual_joint_module_tests ../runtime_visual_joint_module_tests.cpp)
target_link_libraries(vice_runtime_visual_joint_module_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_visual_joint_module_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_visual_joint_module_tests)
foreach(mode RANGE 0 7)
  vice_add_runtime_module_fixture(vice_runtime_visual_joint_module_${mode} test_visual_joint_module.cpp)
  target_compile_definitions(vice_runtime_visual_joint_module_${mode} PRIVATE VICE_VISUAL_JOINT_FIXTURE_MODE=${mode})
  add_dependencies(vice_runtime_visual_joint_module_tests vice_runtime_visual_joint_module_${mode})
  target_compile_definitions(vice_runtime_visual_joint_module_tests PRIVATE
    VICE_RUNTIME_VISUAL_JOINT_MODULE_${mode}="$<TARGET_FILE:vice_runtime_visual_joint_module_${mode}>")
endforeach()
add_test(NAME vice_runtime_visual_joint_module_tests COMMAND vice_runtime_visual_joint_module_tests)
add_executable(vice_runtime_visual_pose_tests ../runtime_visual_pose_tests.cpp)
target_link_libraries(vice_runtime_visual_pose_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_visual_pose_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_visual_pose_tests)
add_test(NAME vice_runtime_visual_pose_tests COMMAND vice_runtime_visual_pose_tests)



add_executable(
  vice_runtime_render_material_tests
  ../runtime_render_material_tests.cpp
)
target_link_libraries(
  vice_runtime_render_material_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_render_material_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_render_material_tests)
add_test(NAME vice_runtime_render_material_tests COMMAND vice_runtime_render_material_tests)

add_executable(vice_runtime_vehicle_lamp_driver_tests ../runtime_vehicle_lamp_driver_tests.cpp)
target_link_libraries(vice_runtime_vehicle_lamp_driver_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_vehicle_lamp_driver_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_vehicle_lamp_driver_tests)
add_test(NAME vice_runtime_vehicle_lamp_driver_tests COMMAND vice_runtime_vehicle_lamp_driver_tests)

if(TARGET vice_world_cooker_lib)
  add_executable(vice_runtime_vehicle_lamp_tests ../runtime_vehicle_lamp_tests.cpp)
  target_link_libraries(vice_runtime_vehicle_lamp_tests PRIVATE VICE::Runtime VICE::WorldCooker)
  target_compile_features(vice_runtime_vehicle_lamp_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_vehicle_lamp_tests)
  add_test(NAME vice_runtime_vehicle_lamp_tests COMMAND vice_runtime_vehicle_lamp_tests)
endif()

add_executable(vice_runtime_light_tests ../runtime_light_tests.cpp)
target_link_libraries(vice_runtime_light_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_light_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_light_tests)
add_test(NAME vice_runtime_light_tests COMMAND vice_runtime_light_tests)

add_executable(
  vice_runtime_texture_tests
  ../runtime_texture_tests.cpp
)
target_link_libraries(
  vice_runtime_texture_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_texture_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_texture_tests)
add_test(NAME vice_runtime_texture_tests COMMAND vice_runtime_texture_tests)

add_executable(vice_runtime_texture_index_tests ../runtime_texture_index_tests.cpp)
target_link_libraries(vice_runtime_texture_index_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_texture_index_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_texture_index_tests)
add_test(NAME vice_runtime_texture_index_tests COMMAND vice_runtime_texture_index_tests)


add_executable(
  vice_runtime_gpu_virtual_texture_feedback_tests
  ../runtime_gpu_virtual_texture_feedback_tests.cpp
)
target_link_libraries(
  vice_runtime_gpu_virtual_texture_feedback_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_virtual_texture_feedback_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_virtual_texture_feedback_tests)
add_test(
  NAME vice_runtime_gpu_virtual_texture_feedback_tests
  COMMAND vice_runtime_gpu_virtual_texture_feedback_tests
)

add_executable(
  vice_runtime_visibility_tests
  ../runtime_visibility_tests.cpp
)
target_link_libraries(
  vice_runtime_visibility_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_visibility_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_visibility_tests)
add_test(NAME vice_runtime_visibility_tests COMMAND vice_runtime_visibility_tests)

add_executable(
  vice_runtime_render_residency_tests
  ../runtime_render_residency_tests.cpp
)
target_link_libraries(
  vice_runtime_render_residency_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_render_residency_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_render_residency_tests)
add_test(
  NAME vice_runtime_render_residency_tests
  COMMAND vice_runtime_render_residency_tests
)

add_executable(
  vice_runtime_gpu_draw_batch_tests
  ../runtime_gpu_draw_batch_tests.cpp
)
target_link_libraries(
  vice_runtime_gpu_draw_batch_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_draw_batch_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_draw_batch_tests)
add_test(NAME vice_runtime_gpu_draw_batch_tests COMMAND vice_runtime_gpu_draw_batch_tests)

add_executable(
  vice_runtime_gpu_identity_visibility_tests
  ../runtime_gpu_identity_visibility_tests.cpp
)
target_link_libraries(
  vice_runtime_gpu_identity_visibility_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_identity_visibility_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_identity_visibility_tests)
add_test(
  NAME vice_runtime_gpu_identity_visibility_tests
  COMMAND vice_runtime_gpu_identity_visibility_tests
)

add_executable(
  vice_runtime_gpu_default_batch_tests
  ../runtime_gpu_default_batch_tests.cpp
)
target_link_libraries(
  vice_runtime_gpu_default_batch_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_default_batch_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_default_batch_tests)
add_test(NAME vice_runtime_gpu_default_batch_tests COMMAND vice_runtime_gpu_default_batch_tests)

add_executable(
  vice_runtime_gpu_material_table_tests
  ../runtime_gpu_material_table_tests.cpp
)
target_link_libraries(
  vice_runtime_gpu_material_table_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_material_table_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_material_table_tests)
add_test(NAME vice_runtime_gpu_material_table_tests COMMAND vice_runtime_gpu_material_table_tests)

add_executable(
  vice_runtime_gpu_meshlet_table_tests
  ../runtime_gpu_meshlet_table_tests.cpp
)
target_link_libraries(
  vice_runtime_gpu_meshlet_table_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_meshlet_table_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_meshlet_table_tests)
add_test(NAME vice_runtime_gpu_meshlet_table_tests COMMAND vice_runtime_gpu_meshlet_table_tests)

add_executable(
  vice_runtime_gpu_cluster_visibility_tests
  ../runtime_gpu_cluster_visibility_tests.cpp
)
target_link_libraries(
  vice_runtime_gpu_cluster_visibility_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_cluster_visibility_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_cluster_visibility_tests)
add_test(
  NAME vice_runtime_gpu_cluster_visibility_tests
  COMMAND vice_runtime_gpu_cluster_visibility_tests
)

add_executable(
  vice_runtime_gpu_virtual_geometry_tests
  ../runtime_gpu_virtual_geometry_tests.cpp
)
target_link_libraries(
  vice_runtime_gpu_virtual_geometry_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_virtual_geometry_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_virtual_geometry_tests)
add_test(
  NAME vice_runtime_gpu_virtual_geometry_tests
  COMMAND vice_runtime_gpu_virtual_geometry_tests
)

add_executable(
  vice_runtime_gpu_cluster_instance_remap_tests
  ../runtime_gpu_cluster_instance_remap_tests.cpp
)
target_link_libraries(
  vice_runtime_gpu_cluster_instance_remap_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_cluster_instance_remap_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_cluster_instance_remap_tests)
add_test(
  NAME vice_runtime_gpu_cluster_instance_remap_tests
  COMMAND vice_runtime_gpu_cluster_instance_remap_tests
)

if(TARGET vice_texture_cooker_lib)
  add_executable(
    vice_runtime_virtual_texture_bootstrap_tests
    ../runtime_virtual_texture_bootstrap_tests.cpp
  )
  target_include_directories(
    vice_runtime_virtual_texture_bootstrap_tests
    PRIVATE
      "${PROJECT_SOURCE_DIR}/engine/runtime/src"
  )
  target_link_libraries(
    vice_runtime_virtual_texture_bootstrap_tests
    PRIVATE
      VICE::Runtime
      VICE::TextureCooker
  )
  target_compile_features(vice_runtime_virtual_texture_bootstrap_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_virtual_texture_bootstrap_tests)
  add_test(
    NAME vice_runtime_virtual_texture_bootstrap_tests
    COMMAND vice_runtime_virtual_texture_bootstrap_tests
  )
endif()

if(TARGET vice_texture_cooker_lib)
  add_executable(
    vice_runtime_texture_mip_residency_tests
    ../runtime_texture_mip_residency_tests.cpp
  )
  target_include_directories(
    vice_runtime_texture_mip_residency_tests
    PRIVATE
      "${PROJECT_SOURCE_DIR}/engine/runtime/src"
  )
  target_link_libraries(
    vice_runtime_texture_mip_residency_tests
    PRIVATE
      VICE::Runtime
      VICE::TextureCooker
  )
  target_compile_features(vice_runtime_texture_mip_residency_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_texture_mip_residency_tests)
  add_test(
    NAME vice_runtime_texture_mip_residency_tests
    COMMAND vice_runtime_texture_mip_residency_tests
  )
endif()

add_executable(
  vice_runtime_gpu_material_resources_tests
  ../runtime_gpu_material_resources_tests.cpp
)
target_include_directories(
  vice_runtime_gpu_material_resources_tests
  PRIVATE
    "${PROJECT_SOURCE_DIR}/engine/runtime/src"
)
target_link_libraries(
  vice_runtime_gpu_material_resources_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_material_resources_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_material_resources_tests)
add_test(
  NAME vice_runtime_gpu_material_resources_tests
  COMMAND vice_runtime_gpu_material_resources_tests
)

add_executable(
  vice_runtime_gpu_instance_material_tests
  ../runtime_gpu_instance_material_tests.cpp
)
target_link_libraries(
  vice_runtime_gpu_instance_material_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_instance_material_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_instance_material_tests)
add_test(
  NAME vice_runtime_gpu_instance_material_tests
  COMMAND vice_runtime_gpu_instance_material_tests
)

add_executable(
  vice_runtime_gpu_pbr_batch_tests
  ../runtime_gpu_pbr_batch_tests.cpp
)
target_include_directories(
  vice_runtime_gpu_pbr_batch_tests
  PRIVATE
    "${PROJECT_SOURCE_DIR}/engine/runtime/src"
)
target_link_libraries(
  vice_runtime_gpu_pbr_batch_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_pbr_batch_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_pbr_batch_tests)
add_test(
  NAME vice_runtime_gpu_pbr_batch_tests
  COMMAND vice_runtime_gpu_pbr_batch_tests
)

add_executable(
  vice_runtime_gpu_shadow_batch_tests
  ../runtime_gpu_shadow_batch_tests.cpp
)
target_include_directories(
  vice_runtime_gpu_shadow_batch_tests
  PRIVATE
    "${PROJECT_SOURCE_DIR}/engine/runtime/src"
)
target_link_libraries(
  vice_runtime_gpu_shadow_batch_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_shadow_batch_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_shadow_batch_tests)
add_test(
  NAME vice_runtime_gpu_shadow_batch_tests
  COMMAND vice_runtime_gpu_shadow_batch_tests
)

add_executable(
  vice_runtime_gpu_motion_history_tests
  ../runtime_gpu_motion_history_tests.cpp
)
target_include_directories(
  vice_runtime_gpu_motion_history_tests
  PRIVATE
    "${PROJECT_SOURCE_DIR}/engine/runtime/src"
)
target_link_libraries(
  vice_runtime_gpu_motion_history_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_gpu_motion_history_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_gpu_motion_history_tests)
add_test(
  NAME vice_runtime_gpu_motion_history_tests
  COMMAND vice_runtime_gpu_motion_history_tests
)

add_executable(
  vice_runtime_supporting_pass_execution_tests
  ../runtime_supporting_pass_execution_tests.cpp
)
target_link_libraries(
  vice_runtime_supporting_pass_execution_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_supporting_pass_execution_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_supporting_pass_execution_tests)
add_test(
  NAME vice_runtime_supporting_pass_execution_tests
  COMMAND vice_runtime_supporting_pass_execution_tests
)

add_executable(
  vice_runtime_hiz_tests
  ../runtime_hiz_tests.cpp
)
target_link_libraries(
  vice_runtime_hiz_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_hiz_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_hiz_tests)
add_test(
  NAME vice_runtime_hiz_tests
  COMMAND vice_runtime_hiz_tests
)

add_executable(
  vice_runtime_hiz_occlusion_tests
  ../runtime_hiz_occlusion_tests.cpp
)
target_link_libraries(
  vice_runtime_hiz_occlusion_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_hiz_occlusion_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_hiz_occlusion_tests)
add_test(
  NAME vice_runtime_hiz_occlusion_tests
  COMMAND vice_runtime_hiz_occlusion_tests
)

add_executable(
  vice_runtime_hiz_history_tests
  ../runtime_hiz_history_tests.cpp
)
target_include_directories(
  vice_runtime_hiz_history_tests
  PRIVATE
    "${PROJECT_SOURCE_DIR}/engine/runtime/src"
)
target_link_libraries(
  vice_runtime_hiz_history_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_hiz_history_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_hiz_history_tests)
add_test(
  NAME vice_runtime_hiz_history_tests
  COMMAND vice_runtime_hiz_history_tests
)

if(APPLE OR WIN32)
  add_executable(vice_directional_shadow_tile_gpu_tests ../directional_shadow_tile_gpu_tests.cpp)
  target_include_directories(vice_directional_shadow_tile_gpu_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/runtime/src")
  target_link_libraries(vice_directional_shadow_tile_gpu_tests PRIVATE VICE::Runtime)
  target_compile_features(vice_directional_shadow_tile_gpu_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_directional_shadow_tile_gpu_tests)
  add_test(NAME vice_directional_shadow_tile_gpu_tests COMMAND vice_directional_shadow_tile_gpu_tests)
endif()

add_executable(vice_directional_shadow_cascade_cache_tests ../directional_shadow_cascade_cache_tests.cpp)
target_include_directories(vice_directional_shadow_cascade_cache_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/runtime/src")
target_link_libraries(vice_directional_shadow_cascade_cache_tests PRIVATE VICE::Runtime)
target_compile_features(vice_directional_shadow_cascade_cache_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_directional_shadow_cascade_cache_tests)
add_test(NAME vice_directional_shadow_cascade_cache_tests COMMAND vice_directional_shadow_cascade_cache_tests)

if(TARGET vice_mesh_cooker_lib)
  add_executable(
    vice_runtime_scene_tests
    ../runtime_scene_tests.cpp
  )
  target_include_directories(vice_runtime_scene_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/runtime/src")
  target_link_libraries(
    vice_runtime_scene_tests
    PRIVATE
      VICE::MeshCooker
      VICE::Runtime
  )
  target_compile_features(vice_runtime_scene_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_scene_tests)
  add_test(NAME vice_runtime_scene_tests COMMAND vice_runtime_scene_tests)
endif()

add_executable(
  vice_runtime_resource_residency_tests
  ../runtime_resource_residency_tests.cpp
)
target_link_libraries(
  vice_runtime_resource_residency_tests
  PRIVATE
    VICE::Runtime
)
target_compile_features(vice_runtime_resource_residency_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_resource_residency_tests)
add_test(
  NAME vice_runtime_resource_residency_tests
  COMMAND vice_runtime_resource_residency_tests
)

add_executable(
  vice_runtime_pre_pbr_motion_tests
  ../runtime_pre_pbr_motion_tests.cpp
)
target_compile_features(vice_runtime_pre_pbr_motion_tests PRIVATE cxx_std_23)
target_compile_definitions(
  vice_runtime_pre_pbr_motion_tests
  PRIVATE
    VICE_RUNTIME_SCENE_LEGACY_SOURCE="${CMAKE_SOURCE_DIR}/engine/runtime/src/scene_legacy.inc"
)
vice_enable_warnings(vice_runtime_pre_pbr_motion_tests)
add_test(
  NAME vice_runtime_pre_pbr_motion_tests
  COMMAND vice_runtime_pre_pbr_motion_tests
)


if(TARGET vice_rigid_body_world AND TARGET vice_world_cooker_lib)
  vice_add_runtime_module_fixture(vice_runtime_gameplay_module test_gameplay_module.cpp)
  add_executable(vice_runtime_gameplay_tests ../runtime_gameplay_tests.cpp)
  target_link_libraries(vice_runtime_gameplay_tests PRIVATE VICE::Runtime VICE::RigidBodyWorld VICE::WorldCooker VICE::Jobs)
  target_compile_definitions(vice_runtime_gameplay_tests PRIVATE VICE_RUNTIME_GAMEPLAY_MODULE="$<TARGET_FILE:vice_runtime_gameplay_module>")
  add_dependencies(vice_runtime_gameplay_tests vice_runtime_gameplay_module)
  target_compile_features(vice_runtime_gameplay_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_gameplay_tests)
  add_test(NAME vice_runtime_gameplay_tests COMMAND vice_runtime_gameplay_tests)
endif()

if(TARGET vice_rigid_body_world AND TARGET vice_world_cooker_lib)
  vice_add_runtime_module_fixture(vice_runtime_support_module test_support_game_module.cpp)
  add_executable(vice_authored_support_tests ../authored_support_tests.cpp)
  target_link_libraries(vice_authored_support_tests PRIVATE VICE::Runtime VICE::RigidBodyWorld VICE::WorldCooker VICE::Jobs)
  target_compile_definitions(vice_authored_support_tests PRIVATE VICE_SUPPORT_TEST_MODULE="$<TARGET_FILE:vice_runtime_support_module>")
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_authored_support_tests PRIVATE VICE::EditorPreview)
    target_compile_definitions(vice_authored_support_tests PRIVATE VICE_SUPPORT_EDITOR_PREVIEW=1)
  endif()
  add_dependencies(vice_authored_support_tests vice_runtime_support_module)
  target_compile_features(vice_authored_support_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_authored_support_tests)
  add_test(NAME vice_authored_support_tests COMMAND vice_authored_support_tests)
endif()

if(TARGET vice_rigid_body_world AND TARGET vice_world_cooker_lib)
  vice_add_runtime_module_fixture(vice_distance_link_test_module test_distance_link_module.cpp)
  add_executable(vice_authored_distance_link_tests ../authored_distance_link_tests.cpp)
  target_link_libraries(vice_authored_distance_link_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::RigidBodyWorld VICE::WorldCooker VICE::Jobs)
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_authored_distance_link_tests PRIVATE VICE::EditorPreview)
    target_compile_definitions(vice_authored_distance_link_tests PRIVATE VICE_LINK_EDITOR=1)
  endif()
  target_compile_definitions(vice_authored_distance_link_tests PRIVATE VICE_LINK_TEST_MODULE="$<TARGET_FILE:vice_distance_link_test_module>")
  add_dependencies(vice_authored_distance_link_tests vice_distance_link_test_module)
  target_compile_features(vice_authored_distance_link_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_authored_distance_link_tests)
  add_test(NAME vice_authored_distance_link_tests COMMAND vice_authored_distance_link_tests)
endif()

if(TARGET vice_world_cooker_lib)
  vice_add_runtime_module_fixture(vice_dependency_test_module test_dependency_module.cpp)
  add_executable(vice_dependency_tests ../dependency_tests.cpp)
  target_link_libraries(vice_dependency_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::WorldCooker)
  if(TARGET vice_rigid_body_world)
    target_link_libraries(vice_dependency_tests PRIVATE VICE::RigidBodyWorld VICE::Jobs)
    target_compile_definitions(vice_dependency_tests PRIVATE VICE_DEPENDENCY_PHYSICS=1)
  endif()
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_dependency_tests PRIVATE VICE::EditorPreview)
    target_compile_definitions(vice_dependency_tests PRIVATE VICE_DEPENDENCY_EDITOR=1)
  endif()
  target_compile_definitions(vice_dependency_tests PRIVATE VICE_DEPENDENCY_TEST_MODULE="$<TARGET_FILE:vice_dependency_test_module>")
  add_dependencies(vice_dependency_tests vice_dependency_test_module)
  target_compile_features(vice_dependency_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_dependency_tests)
  add_test(NAME vice_dependency_tests COMMAND vice_dependency_tests)
endif()

if(TARGET vice_rigid_body_world AND TARGET vice_world_cooker_lib)
  vice_add_runtime_module_fixture(vice_character_test_module test_character_module.cpp)
  add_executable(vice_authored_character_tests ../authored_character_tests.cpp)
  target_link_libraries(vice_authored_character_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::RigidBodyWorld VICE::WorldCooker VICE::Jobs)
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_authored_character_tests PRIVATE VICE::EditorPreview)
    target_compile_definitions(vice_authored_character_tests PRIVATE VICE_CHARACTER_EDITOR=1)
  endif()
  target_compile_definitions(vice_authored_character_tests PRIVATE VICE_CHARACTER_TEST_MODULE="$<TARGET_FILE:vice_character_test_module>")
  add_dependencies(vice_authored_character_tests vice_character_test_module)
  target_compile_features(vice_authored_character_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_authored_character_tests)
  add_test(NAME vice_authored_character_tests COMMAND vice_authored_character_tests)
endif()

if(TARGET vice_world_cooker_lib)
  vice_add_runtime_module_fixture(vice_causal_test_module test_causal_module.cpp)
  add_executable(vice_causal_history_tests ../causal_history_tests.cpp)
  target_link_libraries(vice_causal_history_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::WorldCooker)
  if(TARGET vice_rigid_body_world)
    target_link_libraries(vice_causal_history_tests PRIVATE VICE::RigidBodyWorld VICE::Jobs)
    target_compile_definitions(vice_causal_history_tests PRIVATE VICE_CAUSAL_PHYSICS=1)
  endif()
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_causal_history_tests PRIVATE VICE::EditorPreview)
    target_compile_definitions(vice_causal_history_tests PRIVATE VICE_CAUSAL_EDITOR=1)
  endif()
  target_compile_definitions(vice_causal_history_tests PRIVATE VICE_CAUSAL_TEST_MODULE="$<TARGET_FILE:vice_causal_test_module>")
  add_dependencies(vice_causal_history_tests vice_causal_test_module)
  target_compile_features(vice_causal_history_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_causal_history_tests)
  add_test(NAME vice_causal_history_tests COMMAND vice_causal_history_tests)
endif()

if(TARGET vice_world_cooker_lib)
  vice_add_runtime_module_fixture(vice_material_test_module test_material_module.cpp)
  add_executable(vice_shared_material_tests ../shared_material_tests.cpp)
  target_link_libraries(vice_shared_material_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::WorldCooker)
  if(TARGET vice_rigid_body_world)
    target_link_libraries(vice_shared_material_tests PRIVATE VICE::RigidBodyWorld VICE::Jobs)
    target_compile_definitions(vice_shared_material_tests PRIVATE VICE_MATERIAL_PHYSICS=1)
  endif()
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_shared_material_tests PRIVATE VICE::EditorPreview VICE::EditorState)
    target_compile_definitions(vice_shared_material_tests PRIVATE VICE_MATERIAL_EDITOR=1)
  endif()
  target_compile_definitions(vice_shared_material_tests PRIVATE VICE_MATERIAL_TEST_MODULE="$<TARGET_FILE:vice_material_test_module>")
  target_compile_definitions(vice_shared_material_tests PRIVATE VICE_MATERIAL_SOURCE="${CMAKE_SOURCE_DIR}/examples/material-playground/assets/worlds/materials.vworld")
  add_dependencies(vice_shared_material_tests vice_material_test_module)
  target_compile_features(vice_shared_material_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_shared_material_tests)
  add_test(NAME vice_shared_material_tests COMMAND vice_shared_material_tests)
endif()

if(TARGET vice_world_cooker_lib)
  vice_add_runtime_module_fixture(vice_vehicle_test_module test_vehicle_module.cpp)
  add_executable(vice_authored_vehicle_tests ../authored_vehicle_tests.cpp)
  target_link_libraries(vice_authored_vehicle_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::WorldCooker)
  if(TARGET vice_rigid_body_world)
    target_link_libraries(vice_authored_vehicle_tests PRIVATE VICE::RigidBodyWorld VICE::Jobs)
    target_compile_definitions(vice_authored_vehicle_tests PRIVATE VICE_VEHICLE_PHYSICS=1)
  endif()
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_authored_vehicle_tests PRIVATE VICE::EditorPreview VICE::EditorState)
    target_compile_definitions(vice_authored_vehicle_tests PRIVATE VICE_VEHICLE_EDITOR=1)
  endif()
  target_compile_definitions(vice_authored_vehicle_tests PRIVATE VICE_VEHICLE_TEST_MODULE="$<TARGET_FILE:vice_vehicle_test_module>")
  add_dependencies(vice_authored_vehicle_tests vice_vehicle_test_module)
  target_compile_features(vice_authored_vehicle_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_authored_vehicle_tests)
  add_test(NAME vice_authored_vehicle_tests COMMAND vice_authored_vehicle_tests)
endif()

if(TARGET vice_world_cooker_lib AND TARGET vice_rigid_body_world)
  add_executable(vice_vehicle_brake_tests ../vehicle_brake_tests.cpp)
  target_link_libraries(vice_vehicle_brake_tests PRIVATE VICE::RigidBodyWorld VICE::WorldCooker VICE::Jobs)
  target_include_directories(vice_vehicle_brake_tests PRIVATE ${CMAKE_SOURCE_DIR}/engine/runtime/include)
  target_compile_features(vice_vehicle_brake_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_vehicle_brake_tests)
  add_test(NAME vice_vehicle_brake_tests COMMAND vice_vehicle_brake_tests)
endif()

if(TARGET vice_world_cooker_lib)
  vice_add_runtime_module_fixture(vice_interaction_test_module test_interaction_module.cpp)
  add_executable(vice_character_attachment_tests ../character_attachment_tests.cpp)
  target_link_libraries(vice_character_attachment_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::WorldCooker)
  if(TARGET vice_rigid_body_world)
    target_link_libraries(vice_character_attachment_tests PRIVATE VICE::RigidBodyWorld VICE::Jobs)
    target_compile_definitions(vice_character_attachment_tests PRIVATE VICE_ATTACHMENT_PHYSICS=1)
  endif()
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_character_attachment_tests PRIVATE VICE::EditorPreview VICE::EditorState)
    target_compile_definitions(vice_character_attachment_tests PRIVATE VICE_ATTACHMENT_EDITOR=1)
  endif()
  target_compile_definitions(vice_character_attachment_tests PRIVATE VICE_INTERACTION_TEST_MODULE="$<TARGET_FILE:vice_interaction_test_module>")
  add_dependencies(vice_character_attachment_tests vice_interaction_test_module)
  target_compile_features(vice_character_attachment_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_character_attachment_tests)
  add_test(NAME vice_character_attachment_tests COMMAND vice_character_attachment_tests)
endif()

if(TARGET vice_presentation_cooker)
  vice_add_runtime_module_fixture(vice_presentation_test_module test_presentation_module.cpp)
  add_executable(vice_presentation_tests ../presentation_tests.cpp)
  add_executable(vice_presentation_runtime_tests ../presentation_runtime_tests.cpp)
  foreach(target vice_presentation_tests vice_presentation_runtime_tests)
    target_link_libraries(${target} PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::PresentationCooker VICE::MeshCooker VICE::WorldCooker)
    target_compile_definitions(${target} PRIVATE VICE_PRESENTATION_EXAMPLE="${CMAKE_SOURCE_DIR}/examples/presentation-playground")
    target_compile_features(${target} PRIVATE cxx_std_23)
    vice_enable_warnings(${target})
    add_test(NAME ${target} COMMAND ${target})
  endforeach()
  target_compile_definitions(vice_presentation_runtime_tests PRIVATE VICE_PRESENTATION_TEST_MODULE="$<TARGET_FILE:vice_presentation_test_module>")
  add_dependencies(vice_presentation_runtime_tests vice_presentation_test_module)
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_presentation_runtime_tests PRIVATE VICE::EditorPreview)
    target_compile_definitions(vice_presentation_runtime_tests PRIVATE VICE_PRESENTATION_EDITOR=1)
  endif()
endif()

if(TARGET vice_world_cooker_lib)
  add_executable(vice_component_payload_tests ../component_payload_tests.cpp)
  target_link_libraries(vice_component_payload_tests PRIVATE VICE::WorldCooker)
  target_compile_features(vice_component_payload_tests PUBLIC cxx_std_23)
  vice_enable_warnings(vice_component_payload_tests)
  add_test(NAME vice_component_payload_tests COMMAND vice_component_payload_tests)
endif()
if(TARGET vice_presentation_cooker)
  vice_add_runtime_module_fixture(vice_component_test_module test_component_module.cpp)
  add_executable(vice_component_runtime_tests ../component_runtime_tests.cpp)
  target_link_libraries(vice_component_runtime_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::PresentationCooker VICE::MeshCooker VICE::WorldCooker)
  target_compile_definitions(vice_component_runtime_tests PRIVATE VICE_PRESENTATION_EXAMPLE="${CMAKE_SOURCE_DIR}/examples/presentation-playground" VICE_COMPONENT_TEST_MODULE="$<TARGET_FILE:vice_component_test_module>")
  add_dependencies(vice_component_runtime_tests vice_component_test_module)
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_component_runtime_tests PRIVATE VICE::EditorPreview VICE::EditorState)
    target_compile_definitions(vice_component_runtime_tests PRIVATE VICE_COMPONENT_EDITOR=1)
  endif()
  vice_enable_warnings(vice_component_runtime_tests)
  add_test(NAME vice_component_runtime_tests COMMAND vice_component_runtime_tests)
endif()

if(TARGET vice_world_cooker_lib)
  add_executable(vice_stateful_relation_tests ../stateful_relation_tests.cpp)
  target_link_libraries(vice_stateful_relation_tests PRIVATE VICE::WorldCooker)
  target_compile_features(vice_stateful_relation_tests PUBLIC cxx_std_23)
  vice_enable_warnings(vice_stateful_relation_tests)
  add_test(NAME vice_stateful_relation_tests COMMAND vice_stateful_relation_tests)
endif()
if(TARGET vice_presentation_cooker)
  vice_add_runtime_module_fixture(vice_relation_test_module test_relation_module.cpp)
  add_executable(vice_relation_runtime_tests ../relation_runtime_tests.cpp)
  target_link_libraries(vice_relation_runtime_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::PresentationCooker VICE::MeshCooker VICE::WorldCooker)
  target_compile_definitions(vice_relation_runtime_tests PRIVATE VICE_PRESENTATION_EXAMPLE="${CMAKE_SOURCE_DIR}/examples/presentation-playground" VICE_RELATION_TEST_MODULE="$<TARGET_FILE:vice_relation_test_module>")
  add_dependencies(vice_relation_runtime_tests vice_relation_test_module)
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_relation_runtime_tests PRIVATE VICE::EditorPreview VICE::EditorState)
    target_compile_definitions(vice_relation_runtime_tests PRIVATE VICE_RELATION_EDITOR=1)
  endif()
  vice_enable_warnings(vice_relation_runtime_tests)
  add_test(NAME vice_relation_runtime_tests COMMAND vice_relation_runtime_tests)
endif()
if(TARGET vice_presentation_cooker)
  vice_add_runtime_module_fixture(vice_clock_test_module test_clock_module.cpp)
  add_executable(vice_world_clock_tests ../world_clock_tests.cpp)
  add_executable(vice_clock_runtime_tests ../clock_runtime_tests.cpp)
  foreach(t vice_world_clock_tests vice_clock_runtime_tests)
    target_link_libraries(${t} PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::PresentationCooker VICE::MeshCooker VICE::WorldCooker)
    target_compile_definitions(${t} PRIVATE VICE_PRESENTATION_EXAMPLE="${CMAKE_SOURCE_DIR}/examples/presentation-playground")
    vice_enable_warnings(${t})
    add_test(NAME ${t} COMMAND ${t})
  endforeach()
  target_compile_definitions(vice_clock_runtime_tests PRIVATE VICE_CLOCK_TEST_MODULE="$<TARGET_FILE:vice_clock_test_module>")
  add_dependencies(vice_clock_runtime_tests vice_clock_test_module)
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_clock_runtime_tests PRIVATE VICE::EditorPreview)
    target_compile_definitions(vice_clock_runtime_tests PRIVATE VICE_CLOCK_EDITOR=1)
  endif()
endif()
if(TARGET vice_presentation_cooker)
  vice_add_runtime_module_fixture(vice_event_test_module test_event_module.cpp)
  add_executable(vice_world_event_tests ../world_event_tests.cpp)
  add_executable(vice_event_runtime_tests ../event_runtime_tests.cpp)
  foreach(t vice_world_event_tests vice_event_runtime_tests)
    target_link_libraries(${t} PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::PresentationCooker VICE::MeshCooker VICE::WorldCooker)
    target_compile_definitions(${t} PRIVATE VICE_PRESENTATION_EXAMPLE="${CMAKE_SOURCE_DIR}/examples/presentation-playground")
    vice_enable_warnings(${t})
    add_test(NAME ${t} COMMAND ${t})
  endforeach()
  target_compile_definitions(vice_event_runtime_tests PRIVATE VICE_EVENT_TEST_MODULE="$<TARGET_FILE:vice_event_test_module>")
  add_dependencies(vice_event_runtime_tests vice_event_test_module)
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_event_runtime_tests PRIVATE VICE::EditorPreview)
    target_compile_definitions(vice_event_runtime_tests PRIVATE VICE_EVENT_EDITOR=1)
  endif()
endif()
if(TARGET vice_presentation_cooker)
  vice_add_runtime_module_fixture(vice_schedule_test_module test_schedule_module.cpp)
  add_executable(vice_world_schedule_tests ../world_schedule_tests.cpp)
  add_executable(vice_schedule_runtime_tests ../schedule_runtime_tests.cpp)
  foreach(t vice_world_schedule_tests vice_schedule_runtime_tests)
    target_link_libraries(${t} PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::PresentationCooker VICE::MeshCooker VICE::WorldCooker)
    target_compile_definitions(${t} PRIVATE VICE_PRESENTATION_EXAMPLE="${CMAKE_SOURCE_DIR}/examples/presentation-playground")
    vice_enable_warnings(${t})
    add_test(NAME ${t} COMMAND ${t})
  endforeach()
  target_compile_definitions(vice_schedule_runtime_tests PRIVATE VICE_SCHEDULE_TEST_MODULE="$<TARGET_FILE:vice_schedule_test_module>")
  add_dependencies(vice_schedule_runtime_tests vice_schedule_test_module)
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_schedule_runtime_tests PRIVATE VICE::EditorPreview)
    target_compile_definitions(vice_schedule_runtime_tests PRIVATE VICE_SCHEDULE_EDITOR=1)
  endif()
endif()
if(TARGET vice_presentation_cooker)
  vice_add_runtime_module_fixture(vice_quantity_test_module test_quantity_module.cpp)
  add_executable(vice_world_quantity_tests ../world_quantity_tests.cpp)
  add_executable(vice_quantity_runtime_tests ../quantity_runtime_tests.cpp)
  foreach(t vice_world_quantity_tests vice_quantity_runtime_tests)
    target_link_libraries(${t} PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::PresentationCooker VICE::MeshCooker VICE::WorldCooker)
    target_compile_definitions(${t} PRIVATE VICE_PRESENTATION_EXAMPLE="${CMAKE_SOURCE_DIR}/examples/presentation-playground")
    vice_enable_warnings(${t})
    add_test(NAME ${t} COMMAND ${t})
  endforeach()
  target_compile_definitions(vice_quantity_runtime_tests PRIVATE VICE_QUANTITY_TEST_MODULE="$<TARGET_FILE:vice_quantity_test_module>")
  add_dependencies(vice_quantity_runtime_tests vice_quantity_test_module)
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_quantity_runtime_tests PRIVATE VICE::EditorPreview VICE::EditorState)
    target_compile_definitions(vice_quantity_runtime_tests PRIVATE VICE_QUANTITY_EDITOR=1)
  endif()
endif()

if(TARGET vice_presentation_cooker)
  add_executable(vice_world_rule_tests ../world_rule_tests.cpp)
  target_link_libraries(vice_world_rule_tests PRIVATE VICE::WorldCooker)
  vice_enable_warnings(vice_world_rule_tests)
  add_test(NAME vice_world_rule_tests COMMAND vice_world_rule_tests)
endif()

if(TARGET vice_presentation_cooker)
  vice_add_runtime_module_fixture(vice_rule_test_module test_rule_module.cpp)
  add_executable(vice_rule_runtime_tests ../rule_runtime_tests.cpp)
  target_link_libraries(vice_rule_runtime_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::PresentationCooker VICE::MeshCooker VICE::WorldCooker)
  target_compile_definitions(vice_rule_runtime_tests PRIVATE VICE_PRESENTATION_EXAMPLE="${CMAKE_SOURCE_DIR}/examples/presentation-playground" VICE_RULE_TEST_MODULE="$<TARGET_FILE:vice_rule_test_module>")
  add_dependencies(vice_rule_runtime_tests vice_rule_test_module)
  vice_enable_warnings(vice_rule_runtime_tests)
  add_test(NAME vice_rule_runtime_tests COMMAND vice_rule_runtime_tests)
  if(TARGET vice_editor_preview)
    target_link_libraries(vice_rule_runtime_tests PRIVATE VICE::EditorPreview)
    target_compile_definitions(vice_rule_runtime_tests PRIVATE VICE_RULE_EDITOR=1)
  endif()
endif()

add_executable(vice_weighted_skinning_tests ../weighted_skinning_tests.cpp)
target_link_libraries(vice_weighted_skinning_tests PRIVATE VICE::Presentation)
vice_enable_warnings(vice_weighted_skinning_tests)
add_test(NAME vice_weighted_skinning_tests COMMAND vice_weighted_skinning_tests)

add_executable(vice_skinning_runtime_tests ../skinning_runtime_tests.cpp)
target_link_libraries(vice_skinning_runtime_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics)
vice_enable_warnings(vice_skinning_runtime_tests)
add_test(NAME vice_skinning_runtime_tests COMMAND vice_skinning_runtime_tests)

if(TARGET vice_editor_preview)
  target_link_libraries(vice_skinning_runtime_tests PRIVATE VICE::EditorPreview)
  target_compile_definitions(vice_skinning_runtime_tests PRIVATE VICE_SKINNING_EDITOR=1)
endif()

if(TARGET vice_world_cooker_lib)
  add_executable(vice_powered_hinge_tests ../powered_hinge_tests.cpp)
  target_link_libraries(vice_powered_hinge_tests PRIVATE VICE::WorldCooker)
  vice_enable_warnings(vice_powered_hinge_tests)
  add_test(NAME vice_powered_hinge_tests COMMAND vice_powered_hinge_tests)
  if(TARGET vice_rigid_body_world)
    vice_add_runtime_module_fixture(vice_powered_hinge_test_module test_powered_hinge_module.cpp)
    add_executable(vice_powered_hinge_runtime_tests ../powered_hinge_runtime_tests.cpp)
    target_compile_definitions(vice_powered_hinge_runtime_tests PRIVATE VICE_POWERED_TEST_MODULE="$<TARGET_FILE:vice_powered_hinge_test_module>")
    add_dependencies(vice_powered_hinge_runtime_tests vice_powered_hinge_test_module)
    target_link_libraries(vice_powered_hinge_runtime_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::RigidBodyWorld VICE::WorldCooker VICE::Jobs)
    vice_enable_warnings(vice_powered_hinge_runtime_tests)
    add_test(NAME vice_powered_hinge_runtime_tests COMMAND vice_powered_hinge_runtime_tests)
    if(TARGET vice_editor_preview)
      target_link_libraries(vice_powered_hinge_runtime_tests PRIVATE VICE::EditorPreview)
      target_compile_definitions(vice_powered_hinge_runtime_tests PRIVATE VICE_POWERED_EDITOR=1)
    endif()
  endif()
endif()

if(TARGET vice_world_cooker_lib)
  add_executable(vice_swing_twist_tests ../swing_twist_tests.cpp)
  target_link_libraries(vice_swing_twist_tests PRIVATE VICE::WorldCooker)
  vice_enable_warnings(vice_swing_twist_tests)
  add_test(NAME vice_swing_twist_tests COMMAND vice_swing_twist_tests)
  if(TARGET vice_rigid_body_world)
    vice_add_runtime_module_fixture(vice_swing_twist_test_module test_swing_twist_module.cpp)
    add_executable(vice_swing_twist_runtime_tests ../swing_twist_runtime_tests.cpp)
    target_compile_definitions(vice_swing_twist_runtime_tests PRIVATE VICE_SWING_TEST_MODULE="$<TARGET_FILE:vice_swing_twist_test_module>")
    add_dependencies(vice_swing_twist_runtime_tests vice_swing_twist_test_module)
    target_link_libraries(vice_swing_twist_runtime_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::RigidBodyWorld VICE::WorldCooker VICE::Jobs)
    vice_enable_warnings(vice_swing_twist_runtime_tests)
    add_test(NAME vice_swing_twist_runtime_tests COMMAND vice_swing_twist_runtime_tests)
    if(TARGET vice_editor_preview)
      target_link_libraries(vice_swing_twist_runtime_tests PRIVATE VICE::EditorPreview)
      target_compile_definitions(vice_swing_twist_runtime_tests PRIVATE VICE_SWING_EDITOR=1)
    endif()
  endif()
endif()

if(TARGET vice_world_cooker_lib)
  vice_add_runtime_module_fixture(vice_physical_rig_test_module test_physical_rig_module.cpp)
  add_executable(vice_physical_rig_tests ../physical_rig_tests.cpp)
  target_link_libraries(vice_physical_rig_tests PRIVATE VICE::Runtime VICE::RuntimeDiagnostics VICE::WorldCooker VICE::Presentation)
  target_compile_definitions(vice_physical_rig_tests PRIVATE VICE_PHYSICAL_RIG_MODULE="$<TARGET_FILE:vice_physical_rig_test_module>")
  add_dependencies(vice_physical_rig_tests vice_physical_rig_test_module)
  vice_enable_warnings(vice_physical_rig_tests)
  add_test(NAME vice_physical_rig_tests COMMAND vice_physical_rig_tests)
  if(TARGET vice_rigid_body_world)
    target_link_libraries(vice_physical_rig_tests PRIVATE VICE::RigidBodyWorld VICE::Jobs)
    target_compile_definitions(vice_physical_rig_tests PRIVATE VICE_PHYSICAL_RIG_PHYSICS=1)
    if(TARGET vice_editor_preview)
      target_link_libraries(vice_physical_rig_tests PRIVATE VICE::EditorPreview)
      target_compile_definitions(vice_physical_rig_tests PRIVATE VICE_PHYSICAL_RIG_EDITOR=1)
    endif()
  endif()
endif()

# Observed shared L3+R3 chord/gesture: header-only, no native polling or renderer.
add_executable(vice_stick_emote_tests ../runtime_stick_emote_tests.cpp)
target_include_directories(vice_stick_emote_tests PRIVATE "${CMAKE_SOURCE_DIR}/engine/runtime/include")
target_compile_features(vice_stick_emote_tests PRIVATE cxx_std_20)
vice_enable_warnings(vice_stick_emote_tests)
if(MSVC)
  target_compile_options(vice_stick_emote_tests PRIVATE /UNDEBUG)
else()
  target_compile_options(vice_stick_emote_tests PRIVATE -UNDEBUG)
endif()
add_test(NAME vice_stick_emote_tests COMMAND vice_stick_emote_tests)

# Shared standard movement, orbit/chase and vehicle intent policy.
add_executable(vice_standard_gameplay_controls_tests ../standard_gameplay_controls_tests.cpp)
target_include_directories(vice_standard_gameplay_controls_tests PRIVATE "${CMAKE_SOURCE_DIR}/engine/runtime/include")
target_compile_features(vice_standard_gameplay_controls_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_standard_gameplay_controls_tests)
add_test(NAME vice_standard_gameplay_controls_tests COMMAND vice_standard_gameplay_controls_tests)

# Optional semantic repeat-to-sprint policy; no consumer native input or assets.
add_executable(vice_explicit_foot_pace_tests ../explicit_foot_pace_tests.cpp)
target_include_directories(vice_explicit_foot_pace_tests PRIVATE "${CMAKE_SOURCE_DIR}/engine/runtime/include")
target_compile_features(vice_explicit_foot_pace_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_explicit_foot_pace_tests)
add_test(NAME vice_explicit_foot_pace_tests COMMAND vice_explicit_foot_pace_tests)

# Shared module radio presentation and semantic keyboard wheel; tests are
# synthetic and never open a device or private media.
add_executable(vice_radio_wheel_module_tests ../runtime_radio_wheel_module_tests.cpp)
target_include_directories(vice_radio_wheel_module_tests PRIVATE "${CMAKE_SOURCE_DIR}/engine/runtime/include")
target_compile_features(vice_radio_wheel_module_tests PRIVATE cxx_std_20)
vice_enable_warnings(vice_radio_wheel_module_tests)
add_test(NAME vice_radio_wheel_module_tests COMMAND vice_radio_wheel_module_tests)

add_executable(vice_radio_selection_tests ../runtime_radio_selection_tests.cpp)
target_include_directories(vice_radio_selection_tests PRIVATE "${CMAKE_SOURCE_DIR}/engine/runtime/include")
target_compile_features(vice_radio_selection_tests PRIVATE cxx_std_20)
vice_enable_warnings(vice_radio_selection_tests)
add_test(NAME vice_radio_selection_tests COMMAND vice_radio_selection_tests)

add_executable(vice_runtime_presentation_proxy_tests ../runtime_presentation_proxy_tests.cpp)
target_link_libraries(vice_runtime_presentation_proxy_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_presentation_proxy_tests PRIVATE cxx_std_23)
target_compile_definitions(vice_runtime_presentation_proxy_tests PRIVATE VICE_PROXY_TEST_ACTUAL_COLLECTOR=1)
vice_enable_warnings(vice_runtime_presentation_proxy_tests)
add_test(NAME vice_runtime_presentation_proxy_tests COMMAND vice_runtime_presentation_proxy_tests)

add_executable(vice_runtime_presentation_proxy_session_tests ../runtime_presentation_proxy_session_tests.cpp)
target_link_libraries(vice_runtime_presentation_proxy_session_tests PRIVATE VICE::Runtime)
target_compile_features(vice_runtime_presentation_proxy_session_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_runtime_presentation_proxy_session_tests)
add_test(NAME vice_runtime_presentation_proxy_session_tests COMMAND vice_runtime_presentation_proxy_session_tests)


# Shared opt-in typed ambient actor scheduling; neutral synthetic callbacks.
add_executable(vice_ambient_population_tests ../runtime_ambient_population_tests.cpp)
target_include_directories(vice_ambient_population_tests PRIVATE "${CMAKE_SOURCE_DIR}/engine/runtime/include")
target_compile_features(vice_ambient_population_tests PRIVATE cxx_std_20)
vice_enable_warnings(vice_ambient_population_tests)
add_test(NAME vice_ambient_population_tests COMMAND vice_ambient_population_tests)

# Explicit instance registry is a header-only shared gameplay SDK feature.
add_executable(vice_vehicle_registry_tests ../runtime_vehicle_registry_tests.cpp)
target_include_directories(vice_vehicle_registry_tests PRIVATE "${CMAKE_SOURCE_DIR}/engine/runtime/include")
target_compile_features(vice_vehicle_registry_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_vehicle_registry_tests)
add_test(NAME vice_vehicle_registry_tests COMMAND vice_vehicle_registry_tests)

# Canonical typed authored vehicle visual roles; neutral paginated SDK fixture.
add_executable(vice_vehicle_visuals_tests ../runtime_vehicle_visuals_tests.cpp)
target_include_directories(vice_vehicle_visuals_tests PRIVATE "${CMAKE_SOURCE_DIR}/engine/runtime/include")
target_compile_features(vice_vehicle_visuals_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_vehicle_visuals_tests)
add_test(NAME vice_vehicle_visuals_tests COMMAND vice_vehicle_visuals_tests)

# Explicit optional vehicle ignition and force-driven motor/traction linkage.
add_executable(vice_vehicle_ignition_tests ../runtime_vehicle_ignition_tests.cpp)
target_include_directories(vice_vehicle_ignition_tests PRIVATE "${CMAKE_SOURCE_DIR}/engine/runtime/include")
target_compile_features(vice_vehicle_ignition_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_vehicle_ignition_tests)
add_test(NAME vice_vehicle_ignition_tests COMMAND vice_vehicle_ignition_tests)
add_executable(vice_motor_drivetrain_tests ../runtime_motor_drivetrain_tests.cpp)
target_include_directories(vice_motor_drivetrain_tests PRIVATE "${CMAKE_SOURCE_DIR}/engine/runtime/include")
target_compile_features(vice_motor_drivetrain_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_motor_drivetrain_tests)
add_test(NAME vice_motor_drivetrain_tests COMMAND vice_motor_drivetrain_tests)

# Authored gear/torque linkage; existing force-driven controls retain opt-out.
add_executable(vice_wheel_torque_tests ../runtime_wheel_torque_tests.cpp)
target_include_directories(vice_wheel_torque_tests PRIVATE "${CMAKE_SOURCE_DIR}/engine/runtime/include")
target_compile_features(vice_wheel_torque_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_wheel_torque_tests)
add_test(NAME vice_wheel_torque_tests COMMAND vice_wheel_torque_tests)

if(TARGET vice_rigid_body_world)
  vice_add_runtime_module_fixture(vice_developer_vehicle_hud_module test_developer_vehicle_hud_module.cpp)
  add_executable(vice_runtime_developer_vehicle_hud_host_tests ../runtime_developer_vehicle_hud_host_tests.cpp)
  target_link_libraries(vice_runtime_developer_vehicle_hud_host_tests PRIVATE VICE::Runtime VICE::RigidBodyWorld VICE::Jobs)
  target_compile_definitions(vice_runtime_developer_vehicle_hud_host_tests PRIVATE VICE_DEVELOPER_HUD_FIXTURE="$<TARGET_FILE:vice_developer_vehicle_hud_module>")
  add_dependencies(vice_runtime_developer_vehicle_hud_host_tests vice_developer_vehicle_hud_module)
  target_compile_features(vice_runtime_developer_vehicle_hud_host_tests PRIVATE cxx_std_23)
  vice_enable_warnings(vice_runtime_developer_vehicle_hud_host_tests)
  add_test(NAME vice_runtime_developer_vehicle_hud_host_tests COMMAND vice_runtime_developer_vehicle_hud_host_tests)
endif()

if(TARGET VICE::RigidBodyWorld AND VICE_ENABLE_JOLT_RIGID_BODY)
  vice_add_runtime_module_fixture(vice_active_puppet_module test_active_puppet_module.cpp)
  vice_add_runtime_module_fixture(vice_alignment_puppet_module test_grounded_entry_module.cpp)
  vice_add_runtime_module_fixture(vice_clipped_puppet_module test_grounded_entry_module.cpp)
  target_compile_definitions(vice_clipped_puppet_module PRIVATE VICE_CHECK_CLIPPED_SUPPORT=1)
  vice_add_runtime_module_fixture(vice_contact_puppet_module test_grounded_entry_module.cpp)
  target_compile_definitions(vice_contact_puppet_module PRIVATE VICE_CHECK_CLIPPED_SUPPORT=1 VICE_CHECK_CLIP_CONTACT=1)
  vice_add_runtime_module_fixture(vice_prior_cabin_module test_prior_cabin_module.cpp)
  vice_add_runtime_module_fixture(vice_physical_puppet_module test_active_puppet_module.cpp)
  target_compile_definitions(vice_physical_puppet_module PRIVATE VICE_CHECK_PHYSICAL_SPRING_PROFILE=1)
  add_executable(vice_active_puppet_module_tests active_puppet_module_tests.cpp)
  target_compile_features(vice_active_puppet_module_tests PRIVATE cxx_std_23)
  target_link_libraries(vice_active_puppet_module_tests PRIVATE VICE::Runtime VICE::RigidBodyWorld VICE::Jobs VICE::Presentation)
  target_compile_definitions(vice_active_puppet_module_tests PRIVATE VICE_ACTIVE_PUPPET_TEST_DYLIB="$<TARGET_FILE:vice_active_puppet_module>")
  target_compile_definitions(vice_active_puppet_module_tests PRIVATE VICE_PRIOR_CABIN_DYLIB="$<TARGET_FILE:vice_prior_cabin_module>")
  target_compile_definitions(vice_active_puppet_module_tests PRIVATE VICE_ALIGNMENT_PUPPET_TEST_DYLIB="$<TARGET_FILE:vice_alignment_puppet_module>")
  target_compile_definitions(vice_active_puppet_module_tests PRIVATE VICE_PHYSICAL_PUPPET_TEST_DYLIB="$<TARGET_FILE:vice_physical_puppet_module>")
  target_compile_definitions(vice_active_puppet_module_tests PRIVATE VICE_CLIPPED_PUPPET_TEST_DYLIB="$<TARGET_FILE:vice_clipped_puppet_module>")
  target_compile_definitions(vice_active_puppet_module_tests PRIVATE VICE_CONTACT_PUPPET_TEST_DYLIB="$<TARGET_FILE:vice_contact_puppet_module>")
  add_dependencies(vice_active_puppet_module_tests vice_contact_puppet_module vice_clipped_puppet_module vice_alignment_puppet_module vice_active_puppet_module vice_physical_puppet_module vice_prior_cabin_module)
  vice_enable_warnings(vice_active_puppet_module_tests)
  add_test(NAME vice_active_puppet_module_tests COMMAND vice_active_puppet_module_tests)
endif()
