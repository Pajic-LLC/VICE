# Reserve an ordinary file-backed Mach-O section before the linker generates
# its code signature. Project staging fills this exact 320-byte slot on a
# private copy, then signs that copy normally. Non-Apple hosts keep their
# existing package metadata trailer.
function(vice_reserve_macos_package_slot target)
  if(APPLE)
    set(slot "${CMAKE_CURRENT_BINARY_DIR}/${target}-package-slot.bin")
    string(REPEAT "V" 320 placeholder)
    file(GENERATE OUTPUT "${slot}" CONTENT "${placeholder}")
    target_link_options(${target} PRIVATE "LINKER:SHELL:-sectcreate __DATA __vicepkg \"${slot}\"")
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${slot}")
  endif()
endfunction()
