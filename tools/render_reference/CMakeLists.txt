add_executable(vice_render_reference capture.cpp)
target_link_libraries(vice_render_reference PRIVATE VICE::Runtime)
target_compile_features(vice_render_reference PRIVATE cxx_std_23)
vice_enable_warnings(vice_render_reference)

if(VICE_ENABLE_JOLT_RIGID_BODY)
  target_link_libraries(vice_render_reference PRIVATE VICE::RigidBodyWorld VICE::Jobs VICE::Presentation)
  target_compile_definitions(vice_render_reference PRIVATE VICE_REFERENCE_GAMEPLAY=1)
endif()
