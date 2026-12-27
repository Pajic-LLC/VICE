if(NOT _vice_runtime_ray_shadow_target)
  return()
endif()

# Cook the actual production address/filter code against procedural pages. The
# test replaces only page storage and physical texel reads, not filter math.
foreach(_kind IN ITEMS forward guide)
  if(_kind STREQUAL "forward")
    set(_source vice_gpu_pbr_surface)
    set(REF_REQUESTS 1)
  else()
    set(_source vice_reflection_surface_guide)
    set(REF_REQUESTS 0)
  endif()
  set(_input "${PROJECT_SOURCE_DIR}/assets/shaders/${_source}.hlsl")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_input}")
  file(READ "${_input}" _hlsl)
  string(FIND "${_hlsl}" "// VICE_VIRTUAL_SAMPLER_BEGIN" _start)
  string(FIND "${_hlsl}" "// VICE_VIRTUAL_SAMPLER_END" _end)
  if(_start LESS 0 OR _end LESS_EQUAL _start)
    message(FATAL_ERROR "Missing production virtual sampler boundaries: ${_input}")
  endif()
  math(EXPR _length "${_end} - ${_start}")
  string(SUBSTRING "${_hlsl}" ${_start} ${_length} PRODUCTION_SAMPLER)
  set(_generated "${CMAKE_CURRENT_BINARY_DIR}/${_kind}.hlsl")
  configure_file(virtual_filter_probe.hlsl.in "${_generated}" @ONLY)
  set(_out "${CMAKE_CURRENT_BINARY_DIR}/cooked-${_kind}")
  vice_add_cooked_shader(NAME vice_vt_${_kind}_probe INPUT "${_generated}"
    OUTPUT "${_out}" ENTRY vt_probe STAGE compute TARGET "${_vice_runtime_ray_shadow_target}"
    SHADER_MODEL 6.0 DXC "${_vice_runtime_ray_shadow_dxc}"
    METAL_SHADER_CONVERTER "${_vice_runtime_ray_shadow_metal_converter}")
  set(_manifest_${_kind} "${_out}/shader.vice.json")
endforeach()

add_executable(vice_virtual_filter_gpu_tests virtual_filter_gpu_tests.cpp)
target_link_libraries(vice_virtual_filter_gpu_tests PRIVATE VICE::Render)
target_compile_features(vice_virtual_filter_gpu_tests PRIVATE cxx_std_23)
vice_enable_warnings(vice_virtual_filter_gpu_tests)
add_dependencies(vice_virtual_filter_gpu_tests vice_vt_forward_probe vice_vt_guide_probe)
add_test(NAME vice_virtual_filter_gpu_tests
  COMMAND vice_virtual_filter_gpu_tests "${_manifest_forward}" "${_manifest_guide}")
