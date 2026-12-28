if(_vice_runtime_ray_shadow_target)
  set(_output "${CMAKE_CURRENT_BINARY_DIR}/shader")
  vice_add_cooked_shader(NAME vice_skin_deform_validation_shader
    INPUT "${PROJECT_SOURCE_DIR}/assets/shaders/vice_skin_deform.hlsl" OUTPUT "${_output}"
    ENTRY vice_skin_deform_cs STAGE compute TARGET "${_vice_runtime_ray_shadow_target}" SHADER_MODEL 6.6
    DXC "${_vice_runtime_ray_shadow_dxc}" METAL_SHADER_CONVERTER "${_vice_runtime_ray_shadow_metal_converter}")
  add_executable(vice_compute_skinning_tests compute_skinning_tests.cpp)
  target_link_libraries(vice_compute_skinning_tests PRIVATE VICE::Runtime)
  target_compile_features(vice_compute_skinning_tests PRIVATE cxx_std_23)
  target_compile_definitions(vice_compute_skinning_tests PRIVATE VICE_SKIN_MANIFEST="${_output}/shader.vice.json")
  add_dependencies(vice_compute_skinning_tests vice_skin_deform_validation_shader)
  vice_enable_warnings(vice_compute_skinning_tests)
  add_test(NAME vice_compute_skinning_tests COMMAND vice_compute_skinning_tests)
  set(_skin_vs "${CMAKE_CURRENT_BINARY_DIR}/probe_vs")
  vice_add_cooked_shader(NAME vice_skin_stream_vertex_probe
    INPUT "${CMAKE_CURRENT_SOURCE_DIR}/position_vs.hlsl" OUTPUT "${_skin_vs}"
    ENTRY skin_vs STAGE vertex TARGET "${_vice_runtime_ray_shadow_target}" SHADER_MODEL 6.6
    DXC "${_vice_runtime_ray_shadow_dxc}" METAL_SHADER_CONVERTER "${_vice_runtime_ray_shadow_metal_converter}")
  set(_skin_fs "${CMAKE_CURRENT_BINARY_DIR}/probe_fs")
  vice_add_cooked_shader(NAME vice_skin_stream_fragment_probe
    INPUT "${CMAKE_CURRENT_SOURCE_DIR}/coverage_fs.hlsl" OUTPUT "${_skin_fs}"
    ENTRY skin_fs STAGE fragment TARGET "${_vice_runtime_ray_shadow_target}" SHADER_MODEL 6.6
    DXC "${_vice_runtime_ray_shadow_dxc}" METAL_SHADER_CONVERTER "${_vice_runtime_ray_shadow_metal_converter}")
  add_executable(vice_skin_stream_consumer_tests stream_consumer_tests.cpp)
  target_compile_features(vice_skin_stream_consumer_tests PRIVATE cxx_std_23)
  target_link_libraries(vice_skin_stream_consumer_tests PRIVATE VICE::Runtime)
  target_compile_definitions(vice_skin_stream_consumer_tests PRIVATE
    VICE_SKIN_MANIFEST="${_output}/shader.vice.json"
    VICE_SKIN_FS_MANIFEST="${_skin_fs}/shader.vice.json"
    VICE_SKIN_VS_MANIFEST="${_skin_vs}/shader.vice.json"
    VICE_SKIN_RAY_MANIFEST="${CMAKE_BINARY_DIR}/cooked/vice_inline_ray_query_smoke/shader.vice.json")
  # The standard inline ray identity probe is added by the sibling RHI suite.
  add_dependencies(vice_skin_stream_consumer_tests vice_skin_deform_validation_shader
    vice_skin_stream_vertex_probe vice_skin_stream_fragment_probe vice_inline_ray_query_smoke_shader)
  vice_enable_warnings(vice_skin_stream_consumer_tests)
  add_test(NAME vice_skin_stream_consumer_tests COMMAND vice_skin_stream_consumer_tests)

endif()

add_executable(vice_skin_stream_history_tests stream_history_tests.cpp)
target_link_libraries(vice_skin_stream_history_tests PRIVATE VICE::Runtime)
target_compile_features(vice_skin_stream_history_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_skin_stream_history_tests)
add_test(NAME vice_skin_stream_history_tests COMMAND vice_skin_stream_history_tests)
