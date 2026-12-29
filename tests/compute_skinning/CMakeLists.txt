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
endif()
