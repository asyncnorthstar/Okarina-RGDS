cmake_minimum_required(VERSION 3.20)
project(romtool LANGUAGES CXX)

if(NOT DEFINED CMAKE_CXX_COMPILER_LAUNCHER)
  set(CMAKE_CXX_COMPILER_LAUNCHER sh "${CMAKE_SOURCE_DIR}/tools/compile.sh")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# `cmake --build build` without a number: Ninja would start more compilers than the host has
# threads. tools/jobs.sh has the number; it is read when CMake configures. (Ninja only: make
# starts one at a time by itself.)
execute_process(COMMAND sh "${CMAKE_SOURCE_DIR}/tools/jobs.sh" OUTPUT_VARIABLE OKARINA_JOBS
                OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
set_property(GLOBAL PROPERTY JOB_POOLS compile=${OKARINA_JOBS})
set(CMAKE_JOB_POOL_COMPILE compile)
set(CMAKE_JOB_POOL_LINK compile)

add_executable(romtool romtool/src/romtool.cpp)
target_compile_options(romtool PRIVATE -Wall -Wextra -Werror)
set_target_properties(romtool PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# romtool's core as the app's import compiles it (romtool/src/romcore.h): the
# same source without its main, with the app's -fno-exceptions -fno-rtti, as build/romcore/t_romcore.
add_executable(romtool_t_romcore tests/romtool/t_romcore.cpp romtool/src/romtool.cpp)
target_include_directories(romtool_t_romcore PRIVATE romtool/src)
target_compile_definitions(romtool_t_romcore PRIVATE ROMTOOL_NO_MAIN)
target_compile_options(romtool_t_romcore PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(romtool_t_romcore PROPERTIES OUTPUT_NAME t_romcore
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/romcore")

# runtime/pica: the PICA200 command processor. Host code, 64-bit here and
# later Android arm64: no exceptions or RTTI.
add_library(pica STATIC runtime/pica/pica.cpp runtime/pica/draw.cpp runtime/pica/transfer.cpp
            runtime/pica/vsh.cpp runtime/pica/combiner.cpp)
target_sources(pica PRIVATE runtime/pica/texture.cpp)  # card 073, texture decoders
target_sources(pica PRIVATE runtime/pica/texunit.cpp)  # card 074-a, texture units
target_sources(pica PRIVATE runtime/pica/fog.cpp)  # card 076, fog
target_sources(pica PRIVATE runtime/pica/lighting.cpp)  # item 136, fragment lighting
target_include_directories(pica PUBLIC runtime/pica)
target_compile_options(pica PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)

# Its tests: one host program per tests/pica/t_<name>.cpp, built as build/pica/t_<name> and run
# by tests/run.sh. Adding the file is all it takes.
file(GLOB PICA_TESTS CONFIGURE_DEPENDS tests/pica/t_*.cpp)
foreach(src ${PICA_TESTS})
  get_filename_component(name ${src} NAME_WE)
  add_executable(pica_${name} ${src})
  target_link_libraries(pica_${name} PRIVATE pica)
  target_compile_options(pica_${name} PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
  set_target_properties(pica_${name} PROPERTIES OUTPUT_NAME ${name}
                        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/pica")
endforeach()

# Program list shared by the host and players.
add_library(pica_list STATIC runtime/pica/replay/shaderlist.cpp)
target_include_directories(pica_list PUBLIC runtime/pica/replay)
target_link_libraries(pica_list PUBLIC pica)
target_compile_options(pica_list PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(pica_t_shaderlist PRIVATE pica_list)
target_link_libraries(pica_t_dialog_font PRIVATE pica_list)
# shader-list: the list on the host (`shader-list <rom>:<offset>:<size>`), its words for the ROM
# check against tools/material-sweep.py, and its check against a --capture recording.
add_executable(shader-list tools/shader-list.cpp)
target_link_libraries(shader-list PRIVATE pica_list)
target_compile_options(shader-list PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(shader-list PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# Compare the player's pipeline catalogue with the host export on a real ROM.
# Only the executable is reusable. The ROM check generates both lists afresh.
# LIVE_CATALOG extends shaderlist::Row. Compile the decoder with the same
# layout as its caller, independently of the host's pica_list library.
add_executable(rom-vulkan-catalog tests/rom/vulkan-catalog.cpp tools/linux/vulkan/live-catalog.cpp
               runtime/pica/replay/shaderlist.cpp)
target_include_directories(rom-vulkan-catalog PRIVATE tools/linux/vulkan runtime/pica/replay)
target_compile_definitions(rom-vulkan-catalog PRIVATE LIVE_CATALOG PLUS_VULKAN)
target_compile_options(rom-vulkan-catalog PRIVATE -Wall -Wextra -Werror)
target_link_libraries(rom-vulkan-catalog PRIVATE pica)

# Headless replay uses the host loader and system or unpacked Vulkan headers.
find_path(VULKAN_INCLUDE_DIR vulkan/vulkan.hpp HINTS "${CMAKE_SOURCE_DIR}/build/linux-vulkan/usr/include" REQUIRED)
find_library(VULKAN_LOADER NAMES vulkan libvulkan.so.1 REQUIRED)
find_program(GLSLANG_VALIDATOR glslangValidator REQUIRED)
add_library(pica_vk STATIC runtime/pica/replay/png.cpp runtime/pica/replay/replay.cpp
            runtime/pica/replay/reference.cpp runtime/pica/replay/pipeline.cpp
            runtime/pica/replay/profile.cpp runtime/pica/replay/hud.cpp runtime/pica/replay/kept.cpp)
target_include_directories(pica_vk PUBLIC runtime/pica/replay ${VULKAN_INCLUDE_DIR} PRIVATE tools/linux/vulkan)
# Vulkan-Hpp reports driver failures via exceptions, caught in this host file.
set_source_files_properties(runtime/pica/replay/reference.cpp PROPERTIES COMPILE_OPTIONS -fexceptions)
target_compile_definitions(pica_vk PRIVATE GLSLANG_VALIDATOR="${GLSLANG_VALIDATOR}")
target_link_libraries(pica_vk PUBLIC pica ${VULKAN_LOADER})
target_compile_options(pica_vk PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
add_executable(pica-replay runtime/pica/replay/main.cpp)
target_link_libraries(pica-replay PRIVATE pica_vk)
target_compile_options(pica-replay PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(pica-replay PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
# material-judge (sweep c): the renderer's combiner and fragment checks on the
# register words tools/material-sweep.py decodes from the RomFS's materials.
add_executable(material-judge tools/material-judge.cpp)
target_link_libraries(material-judge PRIVATE pica)
target_compile_options(material-judge PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(material-judge PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
# ctxb-decode: one RomFS .ctxb texture to raw RGBA through runtime/pica's decoder, for
# tools/extract-ui-assets.py (HUD and menu textures for upscaling).
add_executable(ctxb-decode tools/ctxb-decode.cpp)
target_link_libraries(ctxb-decode PRIVATE pica)
target_compile_options(ctxb-decode PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(ctxb-decode PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
# pica-live: the boundary's reader on the host, the app's loop without a window.
add_executable(pica-live runtime/pica/replay/live.cpp)
target_link_libraries(pica-live PRIVATE pica_vk)
target_compile_options(pica-live PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(pica-live PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
# Instrument the translated vertex shader for comparisons against the interpreter.
add_library(pica_shader_probe STATIC tests/pica/shader_probe.cpp)
target_include_directories(pica_shader_probe PRIVATE tools/linux/vulkan)
target_link_libraries(pica_shader_probe PUBLIC pica_vk)
target_compile_options(pica_shader_probe PRIVATE -Wall -Wextra -Werror -fexceptions)
file(GLOB PICA_VK_TESTS CONFIGURE_DEPENDS tests/pica/v_*.cpp)
foreach(src ${PICA_VK_TESTS})
  get_filename_component(name ${src} NAME_WE)
  add_executable(pica_${name} ${src})
  if(name MATCHES "^v_(branch|glsl|infzero)$")
    target_link_libraries(pica_${name} PRIVATE pica_shader_probe)
  else()
    target_link_libraries(pica_${name} PRIVATE pica_vk)
  endif()
  target_compile_options(pica_${name} PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
  set_target_properties(pica_${name} PROPERTIES OUTPUT_NAME ${name}
                        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/pica")
endforeach()
# Exercise partial allocation failures only in the Vulkan player mesh cache test.
target_link_options(pica_v_kept PRIVATE -Wl,--wrap=calloc -Wl,--wrap=free)

# The boundary between the guest and the app (runtime/shared/boundary.h):
# one host program per tests/boundary/t_<name>.cpp, built as build/boundary/t_<name> and run by
# tests/run.sh with a scratch directory.
file(GLOB BOUNDARY_TESTS CONFIGURE_DEPENDS tests/boundary/t_*.cpp)
foreach(src ${BOUNDARY_TESTS})
  get_filename_component(name ${src} NAME_WE)
  add_executable(boundary_${name} ${src})
  target_include_directories(boundary_${name} PRIVATE runtime/shared)
  target_compile_options(boundary_${name} PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
  set_target_properties(boundary_${name} PROPERTIES OUTPUT_NAME ${name}
                        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/boundary")
endforeach()

# The app's audio resampler (app/jni/resample.h): the header the app's AAudio callback
# uses, built for the host as build/app/t_resample and run by tests/run.sh.
add_executable(app_t_resample tests/app/t_resample.cpp)
target_include_directories(app_t_resample PRIVATE app/jni)
target_compile_options(app_t_resample PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_resample PRIVATE m)
set_target_properties(app_t_resample PROPERTIES OUTPUT_NAME t_resample
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

# The app's audio sink (app/jni/audio.cpp): the file the app runs, compiled against the
# AAudio and liblog stand-ins in tests/app/fake/ (tests/app/fake.h), as build/app/t_audio_sink.
add_executable(app_t_audio_sink tests/app/t_audio_sink.cpp tests/app/fake_audio.cpp app/jni/audio.cpp)
target_include_directories(app_t_audio_sink PRIVATE tests/app/fake tests/app app/jni)
target_compile_options(app_t_audio_sink PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_audio_sink PRIVATE pthread)
set_target_properties(app_t_audio_sink PROPERTIES OUTPUT_NAME t_audio_sink
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

# The app's private-directory check (app/jni/private_dir.h).
add_executable(app_t_private_dir tests/app/t_private_dir.cpp)
target_include_directories(app_t_private_dir PRIVATE app/jni)
target_compile_options(app_t_private_dir PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(app_t_private_dir PROPERTIES OUTPUT_NAME t_private_dir
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

# The recording of an owner's play (app/jni/record.h), as build/app/t_record.
add_executable(app_t_record tests/app/t_record.cpp)
target_include_directories(app_t_record PRIVATE app/jni)
target_compile_options(app_t_record PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(app_t_record PROPERTIES OUTPUT_NAME t_record
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

# The frame counter (app/jni/counter.h), as build/app/t_counter.
add_executable(app_t_counter tests/app/t_counter.cpp)
target_include_directories(app_t_counter PRIVATE app/jni)
target_compile_options(app_t_counter PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(app_t_counter PROPERTIES OUTPUT_NAME t_counter
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

# The in-game menu without the run (app/jni/menu.h) and its screenshot's PNG (app/jni/png_store.h),
# as build/app/t_menu; with the guest's title table, which the menu's languages are compared to.
add_executable(app_t_menu tests/app/t_menu.cpp app/linux/text.cpp runtime/guest/title.cpp)
target_include_directories(app_t_menu PRIVATE app/jni runtime/guest)
target_compile_options(app_t_menu PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_options(app_t_menu PRIVATE -Wl,--wrap=malloc,--wrap=calloc)
set_target_properties(app_t_menu PROPERTIES OUTPUT_NAME t_menu
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

# The on-time count (app/jni/ontime.h), as build/app/t_ontime.
add_executable(app_t_ontime tests/app/t_ontime.cpp)
target_include_directories(app_t_ontime PRIVATE app/jni)
target_compile_options(app_t_ontime PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(app_t_ontime PROPERTIES OUTPUT_NAME t_ontime
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

# Aiming by motion's pure half (app/jni/motion_core.cpp), as build/app/t_motion.
add_executable(app_t_motion tests/app/t_motion.cpp app/jni/motion_core.cpp)
target_include_directories(app_t_motion PRIVATE app/jni)
target_compile_options(app_t_motion PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_motion PRIVATE m)
set_target_properties(app_t_motion PROPERTIES OUTPUT_NAME t_motion
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

# Compile the production Vulkan compositor against the offscreen test target.
enable_language(C)
foreach(stage vert frag)
  add_custom_command(OUTPUT "compose.${stage}.inc"
    COMMAND "${GLSLANG_VALIDATOR}" --quiet -V "${CMAKE_SOURCE_DIR}/tools/linux/vulkan/compose.${stage}"
            --vn "compose_${stage}" -o "compose.${stage}.inc"
    DEPENDS "tools/linux/vulkan/compose.${stage}" VERBATIM)
endforeach()
add_executable(app_g_blit tests/app/g_blit.cpp tests/app/vulkan_blit.c runtime/pica/replay/png.cpp
               compose.vert.inc compose.frag.inc)
target_include_directories(app_g_blit PRIVATE app/jni runtime/pica/replay tools/linux/vulkan tests/tools
                           "${CMAKE_CURRENT_BINARY_DIR}" "${VULKAN_INCLUDE_DIR}")
target_compile_definitions(app_g_blit PRIVATE BOSS_GAME BOSS_REPLAY PLUS_VULKAN LIVE_CATALOG)
target_link_libraries(app_g_blit PRIVATE ${VULKAN_LOADER})
target_compile_options(app_g_blit PRIVATE -Wall -Wextra -Werror -ffunction-sections -fdata-sections
                       $<$<COMPILE_LANGUAGE:C>:-Wno-unused-function>)
target_link_options(app_g_blit PRIVATE -Wl,--gc-sections)
set_target_properties(app_g_blit PROPERTIES OUTPUT_NAME g_blit
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

include(tests/tools/vulkan.cmake)

# The touch mapping (app/jni/input.h touch_pixel), as build/app/t_touch.
add_executable(app_t_touch tests/app/t_touch.cpp)
target_include_directories(app_t_touch PRIVATE app/jni)
target_compile_options(app_t_touch PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_touch PRIVATE m)
set_target_properties(app_t_touch PROPERTIES OUTPUT_NAME t_touch
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

# okarina-linux's glue on the host: the panels' choice and presents over
# a fake device (app/linux/kms.cpp), and the command line (app/linux/cli.cpp), as build/app/
# t_linux_kms and t_linux_cli. The program itself is cross-built for aarch64 (tools/linux/build.sh).
add_executable(app_t_linux_kms tests/app/t_linux_kms.cpp app/linux/kms.cpp)
target_include_directories(app_t_linux_kms PRIVATE app/linux app/jni)
target_compile_options(app_t_linux_kms PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(app_t_linux_kms PROPERTIES OUTPUT_NAME t_linux_kms
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
add_executable(app_t_linux_clock tests/app/t_linux_clock.cpp app/linux/platform_linux.cpp
               app/linux/kms.cpp)
target_include_directories(app_t_linux_clock PRIVATE app/linux app/jni)
target_compile_options(app_t_linux_clock PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(app_t_linux_clock PROPERTIES OUTPUT_NAME t_linux_clock
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
# okarina-linux's log, its ring and its thread (tests/app/t_linux_log.cpp), as build/app/t_linux_log.
add_executable(app_t_linux_log tests/app/t_linux_log.cpp app/linux/log_ring.cpp app/linux/kms.cpp)
target_compile_definitions(app_t_linux_log PRIVATE PLUS_VULKAN)
target_include_directories(app_t_linux_log PRIVATE app/linux app/jni)
target_compile_options(app_t_linux_log PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_linux_log PRIVATE pthread)
set_target_properties(app_t_linux_log PROPERTIES OUTPUT_NAME t_linux_log
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
# The guest's log and recording on a disk that hangs (app/jni/guest_file.h), as build/app/t_guest_file.
add_executable(app_t_guest_file tests/app/t_guest_file.cpp)
target_include_directories(app_t_guest_file PRIVATE app/jni)
target_compile_options(app_t_guest_file PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_guest_file PRIVATE pthread)
set_target_properties(app_t_guest_file PROPERTIES OUTPUT_NAME t_guest_file
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
# The core on okarina-linux's platform over a fake DRM device (tests/app/t_linux_core.cpp): app.cpp
# with platform_linux.cpp, kms.cpp and the Linux sensor thread, using a stand-in Vulkan compositor.
add_executable(app_t_linux_core tests/app/t_linux_core.cpp tests/app/fake_platform.cpp
               tests/app/fake_audio.cpp app/jni/app.cpp app/jni/motion_core.cpp
               app/linux/platform_linux.cpp app/linux/kms.cpp app/linux/motion_iio.cpp
               app/linux/audio_alsa.cpp app/jni/input_core.cpp app/linux/text.cpp)
target_include_directories(app_t_linux_core PRIVATE tests/app/fake tests/app app/jni app/linux
                           runtime/pica runtime/pica/replay)
target_compile_options(app_t_linux_core PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_linux_core PRIVATE pthread)
set_target_properties(app_t_linux_core PROPERTIES OUTPUT_NAME t_linux_core
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
target_include_directories(app_t_linux_core PRIVATE tools/linux/vulkan)
target_compile_definitions(app_t_linux_core PRIVATE BOSS_GAME BOSS_REPLAY PLUS_VULKAN)
# okarina-linux's audio sink over a fake ALSA PCM (tests/app/t_linux_audio.cpp, item 147 slice 4).
add_executable(app_t_linux_audio tests/app/t_linux_audio.cpp app/linux/audio_alsa.cpp)
target_include_directories(app_t_linux_audio PRIVATE app/linux app/jni)
# Exercise the Plus player's startup reserve, read notifications and final drain.
target_compile_definitions(app_t_linux_audio PRIVATE BOSS_GAME)
target_compile_options(app_t_linux_audio PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_linux_audio PRIVATE pthread)
set_target_properties(app_t_linux_audio PROPERTIES OUTPUT_NAME t_linux_audio
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
# okarina-linux's input over fake evdev devices (tests/app/t_linux_evdev.cpp, item 147 slice 3):
# the reader and its mapping into the portable input half and the boundary's input sample.
add_executable(app_t_linux_evdev tests/app/t_linux_evdev.cpp app/linux/evdev.cpp
               app/jni/input_core.cpp)
target_include_directories(app_t_linux_evdev PRIVATE app/linux app/jni)
target_compile_options(app_t_linux_evdev PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_linux_evdev PRIVATE pthread m)
set_target_properties(app_t_linux_evdev PROPERTIES OUTPUT_NAME t_linux_evdev
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
# The edges t_linux_evdev leaves open (tests/app/t_linux_evdev_edges.cpp).
add_executable(app_t_linux_evdev_edges tests/app/t_linux_evdev_edges.cpp app/linux/evdev.cpp
               app/jni/input_core.cpp)
target_include_directories(app_t_linux_evdev_edges PRIVATE app/linux app/jni)
target_compile_options(app_t_linux_evdev_edges PRIVATE -Wall -Wextra -Werror -fno-exceptions
                       -fno-rtti)
target_link_libraries(app_t_linux_evdev_edges PRIVATE pthread m)
set_target_properties(app_t_linux_evdev_edges PROPERTIES OUTPUT_NAME t_linux_evdev_edges
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
# Use the same wordmark and text masks as the two device builds.
add_custom_command(
  OUTPUT "${CMAKE_BINARY_DIR}/launcher-fonts.inc"
  COMMAND sh tools/launcher-fonts.sh "${CMAKE_BINARY_DIR}"
  DEPENDS tools/launcher-fonts.sh tools/launcher-fonts.cpp tools/linux/vulkan/hud-cairo.h
          site/fonts/cinzel-700-latin.woff2 site/fonts/geist-latin.woff2
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  VERBATIM)
add_custom_target(launcher_fonts DEPENDS "${CMAKE_BINARY_DIR}/launcher-fonts.inc")
add_library(app_launcher STATIC app/linux/launcher.cpp)
add_dependencies(app_launcher launcher_fonts)
target_include_directories(app_launcher PRIVATE "${CMAKE_BINARY_DIR}")
target_compile_options(app_launcher PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_menu PRIVATE app_launcher)
target_link_libraries(app_t_linux_core PRIVATE app_launcher)
target_link_libraries(app_t_linux_evdev PRIVATE app_launcher)

# okarina-linux's text on a panel (tests/app/t_linux_text.cpp): the font, wrap, drawing.
add_executable(app_t_linux_text tests/app/t_linux_text.cpp app/linux/text.cpp)
target_link_libraries(app_t_linux_text PRIVATE app_launcher)
target_include_directories(app_t_linux_text PRIVATE app/linux)
target_compile_options(app_t_linux_text PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(app_t_linux_text PROPERTIES OUTPUT_NAME t_linux_text
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
# Android cache identity, preparation and VK_GOOGLE_display_timing adapter.
add_executable(app_t_vulkan_android tests/app/t_vulkan_android.cpp app/jni/vulkan_android.cpp)
target_include_directories(app_t_vulkan_android PRIVATE tests/app/fake app/jni runtime/pica
                           runtime/pica/replay tools/linux/vulkan)
target_compile_definitions(app_t_vulkan_android PRIVATE __ANDROID__ PLUS_VULKAN BOSS_REPLAY)
target_compile_options(app_t_vulkan_android PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(app_t_vulkan_android PROPERTIES OUTPUT_NAME t_vulkan_android
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
add_executable(app_t_linux_cli tests/app/t_linux_cli.cpp app/linux/cli.cpp app/linux/message.cpp)
target_include_directories(app_t_linux_cli PRIVATE app/linux app/jni)
target_compile_options(app_t_linux_cli PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(app_t_linux_cli PROPERTIES OUTPUT_NAME t_linux_cli
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
# okarina-import, the BananaOS launcher's helper (app/linux/import_cache.h), built for the host
# as build/app/okarina-import for tests/app/check-banana.sh; the device's is cross-built with
# okarina-linux (tools/linux/build.sh).
add_executable(app_okarina_import app/linux/import_main.cpp app/linux/import_cache.cpp
               romtool/src/romtool.cpp)
target_include_directories(app_okarina_import PRIVATE app/linux romtool/src)
target_compile_definitions(app_okarina_import PRIVATE ROMTOOL_NO_MAIN)
target_compile_options(app_okarina_import PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(app_okarina_import PROPERTIES OUTPUT_NAME okarina-import
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

# The app's run (app/jni/app.cpp with audio.cpp and input.cpp): compiled against the
# fake platform services and Vulkan compositor. Each run starts a fake guest.
add_executable(app_fake_guest tests/app/fake_guest.cpp)
target_compile_options(app_fake_guest PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
set_target_properties(app_fake_guest PROPERTIES OUTPUT_NAME fake_guest
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
add_executable(app_t_app tests/app/t_app.cpp tests/app/fake_audio.cpp tests/app/fake_platform.cpp
               tests/app/fake_sensor.cpp app/jni/app.cpp app/jni/app_android.cpp app/jni/audio.cpp
               app/jni/input.cpp app/jni/input_core.cpp
               app/jni/motion.cpp app/jni/motion_core.cpp app/jni/import.cpp
               romtool/src/romtool.cpp app/linux/text.cpp)
target_include_directories(app_t_app PRIVATE tests/app/fake tests/app app/jni runtime/pica
                           runtime/pica/replay tools/linux/vulkan romtool/src)
target_compile_definitions(app_t_app PRIVATE __ANDROID__ BOSS_GAME BOSS_REPLAY PLUS_VULKAN ROMTOOL_NO_MAIN)  # romtool's core, as the APK has it
target_compile_options(app_t_app PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_app PRIVATE pthread app_launcher)
target_link_options(app_t_app PRIVATE -Wl,--wrap=malloc,--wrap=realloc,--wrap=free)
set_target_properties(app_t_app PROPERTIES OUTPUT_NAME t_app
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
# The same, built as the release build is (app/build.sh --template sets
# OOT3D_PLAYER_MODE): the player's mode, as build/app/t_app_player.
add_executable(app_t_app_player tests/app/t_app.cpp tests/app/fake_audio.cpp
               tests/app/fake_platform.cpp tests/app/fake_sensor.cpp app/jni/app.cpp
               app/jni/app_android.cpp
               app/jni/audio.cpp app/jni/input.cpp app/jni/input_core.cpp app/jni/motion.cpp app/jni/motion_core.cpp
               app/jni/import.cpp romtool/src/romtool.cpp app/linux/text.cpp)
target_include_directories(app_t_app_player PRIVATE tests/app/fake tests/app app/jni runtime/pica
                           runtime/pica/replay tools/linux/vulkan romtool/src)
target_compile_definitions(app_t_app_player PRIVATE __ANDROID__ BOSS_GAME BOSS_REPLAY PLUS_VULKAN ROMTOOL_NO_MAIN OOT3D_PLAYER_MODE=1)
target_compile_options(app_t_app_player PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
target_link_libraries(app_t_app_player PRIVATE pthread app_launcher)
target_link_options(app_t_app_player PRIVATE -Wl,--wrap=malloc,--wrap=realloc,--wrap=free)
set_target_properties(app_t_app_player PROPERTIES OUTPUT_NAME t_app_player
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")

# The guest process (runtime/guest + runtime/hle, 32-bit, built with the NDK by
# tools/build-guest.sh) is part of the build: a source of it newer than
# build/guest/guest rebuilds it, so a stale guest cannot survive `cmake --build`. Its
# dependencies are every file under the guest's source directories (globbed, so a new file is
# one at once) and the build script. Without the NDK there is no target; tools/preflight.sh
# names that as a skip.
set(GUEST_NDK "$ENV{ANDROID_NDK}")
if(NOT GUEST_NDK)
  set(GUEST_NDK "$ENV{HOME}/Tools/android-sdk/ndk/27.2.12479018")
endif()
set(GUEST_CXX "${GUEST_NDK}/toolchains/llvm/prebuilt/linux-x86_64/bin/armv7a-linux-androideabi34-clang++")
if(EXISTS "${GUEST_CXX}")
  file(GLOB_RECURSE GUEST_SOURCES CONFIGURE_DEPENDS
       runtime/guest/* runtime/hle/* runtime/shared/*)
  add_custom_command(
    OUTPUT "${CMAKE_BINARY_DIR}/guest/guest"
    COMMAND ${CMAKE_COMMAND} -E env "ANDROID_NDK=${GUEST_NDK}"
            sh "${CMAKE_SOURCE_DIR}/tools/build-guest.sh" "${CMAKE_BINARY_DIR}/guest"
    DEPENDS ${GUEST_SOURCES} "${CMAKE_SOURCE_DIR}/tools/build-guest.sh"
            "${CMAKE_SOURCE_DIR}/tools/ndk-link.sh"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "guest process (tools/build-guest.sh)"
    VERBATIM)
  add_custom_target(guest ALL DEPENDS "${CMAKE_BINARY_DIR}/guest/guest")
else()
  message(STATUS "guest process: no NDK compiler at ${GUEST_CXX}; build/guest/guest is not built")
endif()
