# The tools area builds only the programs it can run. Keep assert() active
# and use the optimization level of each standalone test in every build type.
function(vulkan_test name)
  add_executable(vulkan-${name} EXCLUDE_FROM_ALL ${ARGN})
  set_target_properties(vulkan-${name} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools"
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  target_include_directories(vulkan-${name} PRIVATE tools/linux/vulkan)
  target_compile_options(vulkan-${name} PRIVATE -UNDEBUG -O0 -g0)
  if(name MATCHES "^(boot|empty)$")
    # These two also link the player's C backend without the C++ test flags.
    target_compile_options(vulkan-${name} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Werror>")
  else()
    target_compile_options(vulkan-${name} PRIVATE -Wall -Wextra -Werror)
  endif()
endfunction()

vulkan_test(readback tests/tools/vulkan-readback.cpp runtime/pica/transfer.cpp runtime/pica/texture.cpp)
set_target_properties(vulkan-readback PROPERTIES CXX_STANDARD 17)
target_include_directories(vulkan-readback PRIVATE runtime/pica)
vulkan_test(blocks tests/pica/t_blocks.cpp runtime/pica/pica.cpp runtime/pica/draw.cpp runtime/pica/vsh.cpp)
target_compile_definitions(vulkan-blocks PRIVATE BOSS_GAME)
target_compile_options(vulkan-blocks PRIVATE -O2)
target_include_directories(vulkan-blocks PRIVATE runtime/pica tests/pica)

vulkan_test(draw-state tests/tools/vulkan-draw-state.cpp)
target_include_directories(vulkan-draw-state PRIVATE tests/pica)
target_link_libraries(vulkan-draw-state PRIVATE pica)
vulkan_test(live-uniforms tests/tools/vulkan-live-uniforms.cpp)
target_compile_definitions(vulkan-live-uniforms PRIVATE BOSS_GAME BOSS_REPLAY PLUS_VULKAN)
target_include_directories(vulkan-live-uniforms PRIVATE app/jni app/linux tests/pica)
target_compile_options(vulkan-live-uniforms PRIVATE -O2 -ffunction-sections -fdata-sections)
target_link_options(vulkan-live-uniforms PRIVATE -Wl,--gc-sections)
target_link_libraries(vulkan-live-uniforms PRIVATE pica_vk)

vulkan_test(steps tests/tools/vulkan-steps.cpp)
target_compile_definitions(vulkan-steps PRIVATE BOSS_GAME)
target_include_directories(vulkan-steps PRIVATE runtime/shared)
vulkan_test(varyings tests/tools/vulkan-varyings.cpp)
vulkan_test(vertices tests/tools/vulkan-vertices.cpp)
target_compile_definitions(vulkan-vertices PRIVATE PLUS_VULKAN)
target_include_directories(vulkan-vertices PRIVATE runtime/pica runtime/pica/replay)

vulkan_test(hud-art tools/linux/vulkan/hud-art.cpp)
target_link_libraries(vulkan-hud-art PRIVATE -l:libcairo.so.2)
add_custom_command(OUTPUT tools/hud-art.inc
  COMMAND sh -c "\"$1\" >\"$2\"" sh "$<TARGET_FILE:vulkan-hud-art>" "${CMAKE_BINARY_DIR}/tools/hud-art.inc"
  DEPENDS vulkan-hud-art VERBATIM)
vulkan_test(hud tests/tools/vulkan-hud.cpp tools/hud-art.inc)
target_include_directories(vulkan-hud PRIVATE "${CMAKE_BINARY_DIR}/tools" runtime/pica runtime/pica/replay)

vulkan_test(texture-memory tests/tools/vulkan-texture-memory.c)
foreach(name groups upload samplers)
  vulkan_test(${name} tests/tools/vulkan-${name}.c)
  target_compile_definitions(vulkan-${name} PRIVATE PLUS_VULKAN)
endforeach()
target_compile_definitions(vulkan-samplers PRIVATE LIVE_CATALOG)
vulkan_test(cache tests/tools/vulkan-cache.cpp)
target_compile_definitions(vulkan-cache PRIVATE LIVE_CATALOG PLUS_VULKAN)
target_compile_options(vulkan-cache PRIVATE -pthread)
target_link_options(vulkan-cache PRIVATE -pthread)
target_include_directories(vulkan-cache PRIVATE app/jni)

# LIVE_CATALOG changes shaderlist::Row. Keep this decoder separate from pica_list.
vulkan_test(catalog tests/tools/vulkan-catalog.cpp runtime/pica/replay/shaderlist.cpp)
target_compile_definitions(vulkan-catalog PRIVATE LIVE_CATALOG PLUS_VULKAN)
target_include_directories(vulkan-catalog PRIVATE runtime/pica/replay)
target_link_libraries(vulkan-catalog PRIVATE pica)
add_custom_target(tools-vulkan DEPENDS
  vulkan-readback vulkan-blocks vulkan-draw-state vulkan-live-uniforms vulkan-steps
  vulkan-varyings vulkan-vertices vulkan-hud vulkan-groups vulkan-texture-memory
  vulkan-upload vulkan-samplers vulkan-cache vulkan-catalog)

# Use the compositor sources generated for app_g_blit. The startup tests
# additionally need their own small pair of synthetic shaders.
file(CONFIGURE OUTPUT tools/boot.vert CONTENT "#version 450
void main() { gl_Position = vec4(0,0,0,1); }
")
file(CONFIGURE OUTPUT tools/boot.frag CONTENT "#version 450
layout(location=0) out vec4 colour;
void main() { colour = vec4(1); }
")
foreach(stage vert frag)
  add_custom_command(OUTPUT tools/boot.${stage}.inc
    COMMAND "${GLSLANG_VALIDATOR}" --quiet -V "tools/boot.${stage}"
            --vn "boot_${stage}" -o "tools/boot.${stage}.inc"
    DEPENDS "${CMAKE_BINARY_DIR}/tools/boot.${stage}" "${GLSLANG_VALIDATOR}" VERBATIM)
endforeach()
vulkan_test(display tests/tools/vulkan-display.c compose.vert.inc compose.frag.inc)
target_compile_definitions(vulkan-display PRIVATE PLUS_HUD)
target_compile_options(vulkan-display PRIVATE -Wno-unused-function -O2)
target_link_libraries(vulkan-display PRIVATE m)
vulkan_test(empty tests/tools/vulkan-empty.cpp tools/linux/vulkan/replay-native.cpp
  runtime/pica/replay/pipeline.cpp runtime/pica/replay/replay.cpp runtime/pica/pica.cpp
  tools/linux/vulkan/boss-vk.c compose.vert.inc compose.frag.inc)
target_compile_options(vulkan-empty PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions;-fno-rtti>")
target_link_libraries(vulkan-empty PRIVATE pica_vk)
vulkan_test(boot tests/tools/vulkan-boot.cpp tools/linux/vulkan/boss-vk.c
  compose.vert.inc compose.frag.inc tools/boot.vert.inc tools/boot.frag.inc)
target_include_directories(vulkan-boot PRIVATE app/jni "${CMAKE_BINARY_DIR}/tools")
target_compile_definitions(vulkan-boot PRIVATE PLAY_PREPARE)
target_compile_options(vulkan-boot PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-pthread>")
target_link_options(vulkan-boot PRIVATE -pthread)
foreach(test vulkan-display vulkan-empty vulkan-boot)
  set_target_properties(${test} PROPERTIES C_EXTENSIONS ON)
  target_include_directories(${test} PRIVATE "${CMAKE_BINARY_DIR}" tests/tools)
  target_compile_definitions(${test} PRIVATE BOSS_GAME BOSS_REPLAY PLUS_VULKAN LIVE_CATALOG)
  target_compile_options(${test} PRIVATE -idirafter "${CMAKE_SOURCE_DIR}/build/linux-vulkan/usr/include"
                         -ffunction-sections -fdata-sections)
  target_link_options(${test} PRIVATE -Wl,--gc-sections)
  target_link_libraries(${test} PRIVATE "${VULKAN_LOADER}")
endforeach()
foreach(test vulkan-empty vulkan-boot)
  target_include_directories(${test} PRIVATE tests/pica runtime/pica runtime/pica/replay)
  target_compile_definitions(${test} PRIVATE "$<$<COMPILE_LANGUAGE:C>:OKARINA_DISPLAY_BACKEND=\"vulkan-offscreen.h\">")
endforeach()
