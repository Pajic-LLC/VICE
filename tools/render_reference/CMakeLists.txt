add_executable(vice_trace_reference path_trace.cpp)
target_link_libraries(vice_trace_reference PRIVATE VICE::Runtime)
target_compile_features(vice_trace_reference PRIVATE cxx_std_23)
vice_enable_warnings(vice_trace_reference)

if(NOT APPLE)
  return()
endif()

add_executable(vice_render_reference capture.cpp)
target_link_libraries(vice_render_reference PRIVATE VICE::Runtime)
target_compile_features(vice_render_reference PRIVATE cxx_std_23)
vice_enable_warnings(vice_render_reference)

if(VICE_ENABLE_JOLT_RIGID_BODY)
  target_link_libraries(vice_render_reference PRIVATE VICE::RigidBodyWorld VICE::Jobs VICE::Presentation)
  target_compile_definitions(vice_render_reference PRIVATE VICE_REFERENCE_GAMEPLAY=1)
endif()

set(VICE_RENDER_REFERENCE_PYTHON "" CACHE FILEPATH
  "Python with tools/render_reference/requirements.txt installed for native render tests")
if(VICE_BUILD_TESTS AND VICE_BUILD_PLAYER AND VICE_RENDER_REFERENCE_PYTHON
   AND TARGET vice_runtime_ray_diffuse_gi_shader)
  add_test(
    NAME vice_native_render_math_tests
    COMMAND "${VICE_RENDER_REFERENCE_PYTHON}"
      "${CMAKE_CURRENT_SOURCE_DIR}/native_regressions.py"
      --vice "$<TARGET_FILE:vice_cli>"
      --capture "$<TARGET_FILE:vice_render_reference>"
  )
  set_tests_properties(vice_native_render_math_tests PROPERTIES
    ENVIRONMENT "VICE_DXC=${_vice_runtime_ray_shadow_dxc};VICE_METAL_SHADER_CONVERTER=${_vice_runtime_ray_shadow_metal_converter}"
    LABELS "render_reference;metal"
    RUN_SERIAL TRUE
    TIMEOUT 240
  )
  add_test(
    NAME vice_progressive_reference_tests
    COMMAND "${VICE_RENDER_REFERENCE_PYTHON}"
      "${CMAKE_CURRENT_SOURCE_DIR}/progressive_regressions.py"
      --vice "$<TARGET_FILE:vice_cli>"
      --capture "$<TARGET_FILE:vice_render_reference>"
      --trace "$<TARGET_FILE:vice_trace_reference>"
  )
  set_tests_properties(vice_progressive_reference_tests PROPERTIES
    ENVIRONMENT "VICE_DXC=${_vice_runtime_ray_shadow_dxc};VICE_METAL_SHADER_CONVERTER=${_vice_runtime_ray_shadow_metal_converter}"
    LABELS render_reference
    RUN_SERIAL TRUE
    TIMEOUT 240
  )
endif()
