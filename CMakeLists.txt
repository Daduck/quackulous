cmake_minimum_required(VERSION 3.24)

project(Quackulous VERSION 1.2.0 LANGUAGES C RC ASM_MASM)

if(NOT WIN32)
  message(FATAL_ERROR "The supported first-class CMake path currently targets Windows only.")
endif()

if(NOT MSVC)
  message(FATAL_ERROR "The supported first-class Windows build currently targets MSVC.")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "The current MSVC bring-up targets x64 only. Use -A x64 with Visual Studio 2022.")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(QUACK_BUILD_CLIENT "Build the playable client." ON)
option(QUACK_BUILD_SERVER "Build the dedicated server." ON)
option(QUACK_BUILD_GAME_DLLS "Build native cgame/game/ui DLLs." ON)
option(QUACK_BUILD_RENDERER_OPENGL2 "Build the OpenGL 2 renderer DLL." ON)
option(QUACK_USE_RENDERER_DLOPEN "Load renderers as DLLs." ON)
option(QUACK_USE_OPENAL "Enable OpenAL sound support." ON)
option(QUACK_USE_OPENAL_DLOPEN "Load OpenAL dynamically at runtime." ON)
option(QUACK_USE_CURL "Enable libcurl download support." ON)
option(QUACK_USE_CURL_DLOPEN "Load libcurl dynamically at runtime." OFF)
option(QUACK_USE_CODEC_OPUS "Enable Opus codec support." ON)
option(QUACK_USE_CODEC_VORBIS "Enable Vorbis codec support." OFF)
option(QUACK_USE_VOIP "Enable VoIP support." ON)
option(QUACK_USE_MUMBLE "Enable Mumble link support." ON)

if(NOT QUACK_USE_RENDERER_DLOPEN)
  message(FATAL_ERROR "The initial MSVC bring-up currently requires QUACK_USE_RENDERER_DLOPEN=ON.")
endif()

set(QUACK_ARCH_STRING "x86_64")
set(QUACK_RUNTIME_ROOT "${CMAKE_BINARY_DIR}/stage")
set(QUACK_BASEGAME "base")

find_package(SDL2 CONFIG REQUIRED)
find_package(ZLIB REQUIRED)
find_package(JPEG REQUIRED)
find_package(Freetype REQUIRED)
if(QUACK_USE_OPENAL)
  find_package(OpenAL CONFIG REQUIRED)
endif()
if(QUACK_USE_VOIP OR QUACK_USE_CODEC_OPUS)
  find_package(Opus CONFIG REQUIRED)
endif()
if(QUACK_USE_CODEC_OPUS)
  find_package(OpusFile CONFIG REQUIRED)
endif()
if(QUACK_USE_CODEC_VORBIS)
  find_package(Vorbis CONFIG REQUIRED)
endif()
if(QUACK_USE_CURL)
  find_package(CURL REQUIRED)
endif()

include(CTest)
include(cmake/QuackulousSources.cmake)

quackulous_collect_sources()

function(quackulous_generate_glsl_fallback out_var)
  set(outputs)
  foreach(shader IN LISTS ARGN)
    get_filename_component(shader_name "${shader}" NAME_WE)
    set(out_file "${CMAKE_CURRENT_BINARY_DIR}/generated/renderergl2/glsl/${shader_name}.c")
    if(IS_ABSOLUTE "${shader}")
      set(shader_path "${shader}")
    else()
      set(shader_path "${CMAKE_CURRENT_SOURCE_DIR}/${shader}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${shader_path}")
    file(READ "${shader_path}" shader_source)
    string(REPLACE "\\" "\\\\" shader_source "${shader_source}")
    string(REPLACE "\"" "\\\"" shader_source "${shader_source}")
    string(REPLACE "\r\n" "\n" shader_source "${shader_source}")
    string(REPLACE "\r" "\n" shader_source "${shader_source}")
    string(REPLACE "\n" "\\n\"\n\"" shader_source "${shader_source}")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated/renderergl2/glsl")
    file(WRITE "${out_file}" "const char *fallbackShader_${shader_name} =\n\"${shader_source}\";\n")
    list(APPEND outputs "${out_file}")
  endforeach()

  set(${out_var} "${outputs}" PARENT_SCOPE)
endfunction()

quackulous_generate_glsl_fallback(QUACK_RENDERER_GL2_SHADER_SOURCES ${QUACK_RENDERER_GL2_SHADER_INPUTS})

set(QUACK_COMMON_INCLUDE_DIRS
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/client"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/server"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/qcommon"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/sdl"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/sys"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/renderercommon"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/renderergl1"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/renderergl2"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/game"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/cgame"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/ui"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/null"
)

list(REMOVE_DUPLICATES QUACK_COMMON_INCLUDE_DIRS)

set(QUACK_COMMON_DEFINES
  ARCH_STRING="${QUACK_ARCH_STRING}"
  PRODUCT_VERSION="${PROJECT_VERSION}"
  USE_ICON
  WINVER=0x0601
  _CRT_NONSTDC_NO_DEPRECATE
  _CRT_SECURE_NO_WARNINGS
)

if(QUACK_USE_RENDERER_DLOPEN)
  list(APPEND QUACK_COMMON_DEFINES USE_RENDERER_DLOPEN)
endif()

if(QUACK_BUILD_GAME_DLLS)
  set_property(SOURCE src/qcommon/vm.c APPEND PROPERTY COMPILE_DEFINITIONS QUACK_NATIVE_MODULES)
endif()

function(quackulous_target_defaults target)
  target_include_directories("${target}" PRIVATE ${QUACK_COMMON_INCLUDE_DIRS})
  target_compile_definitions("${target}" PRIVATE ${QUACK_COMMON_DEFINES})
  target_compile_options("${target}" PRIVATE
    $<$<COMPILE_LANGUAGE:C>:/W3>
    $<$<COMPILE_LANGUAGE:C>:/wd4996>
  )
  target_link_options("${target}" PRIVATE /DEBUG:FULL)
endfunction()

# Client and dedicated builds share the same destination. A single prerequisite
# avoids concurrent writers under MSBuild and picks up asset-only edits.
if(QUACK_BUILD_CLIENT OR QUACK_BUILD_SERVER)
  set(_stage "${QUACK_RUNTIME_ROOT}/$<CONFIG>")
  set(_copy_assets copy_directory)
  if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.26)
    set(_copy_assets copy_directory_if_different)
  endif()
  add_custom_target(quackulous-runtime-assets
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_stage}/${QUACK_BASEGAME}"
    COMMAND "${CMAKE_COMMAND}" -E ${_copy_assets}
      "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${_stage}/${QUACK_BASEGAME}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/misc/server.cfg" "${_stage}/server.cfg"
    COMMENT "Staging shared game assets"
    VERBATIM
  )
  # Copy game data pk3 files if the gamedata/base directory exists.
  # These are not committed to the repo; populate gamedata/base/ from your
  # Tremulous installation once and they will be deployed to every build config.
  file(GLOB _gamedata_pk3s CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gamedata/base/*.pk3")
  if(_gamedata_pk3s)
    add_custom_command(TARGET quackulous-runtime-assets POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        ${_gamedata_pk3s} "${_stage}/${QUACK_BASEGAME}"
      VERBATIM
    )
  endif()
  # Build a loose flipbook from the local stock frames when available.
  set(_flame_source "${CMAKE_CURRENT_SOURCE_DIR}/gamedata/base/data-1.1.0.pk3")
  if(QUACK_BUILD_CLIENT AND EXISTS "${_flame_source}")
    find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
      add_custom_command(TARGET quackulous-runtime-assets POST_BUILD
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate-flame-atlas.py"
          --staged --source "${_flame_source}" --output "${_stage}/${QUACK_BASEGAME}/gfx/flame/atlas.tga"
        VERBATIM
      )
    endif()
  endif()
endif()

function(quackulous_copy_runtime_dlls target)
  add_custom_command(TARGET "${target}" POST_BUILD
    COMMAND "$<$<BOOL:$<TARGET_RUNTIME_DLLS:${target}>>:${CMAKE_COMMAND};-E;copy_if_different;$<TARGET_RUNTIME_DLLS:${target}>;$<TARGET_FILE_DIR:${target}>>"
    COMMAND_EXPAND_LISTS
    VERBATIM
  )
endfunction()

if(QUACK_BUILD_CLIENT)
  add_executable(quackulous-client WIN32
    ${QUACK_CLIENT_SOURCES}
    "${CMAKE_CURRENT_SOURCE_DIR}/src/sys/win_resource.rc"
  )
  quackulous_target_defaults(quackulous-client)
  target_link_libraries(quackulous-client PRIVATE
    SDL2::SDL2main
    SDL2::SDL2
    ZLIB::ZLIB
    gdi32
    ole32
    psapi
    winmm
    ws2_32
  )
  if(QUACK_USE_OPENAL)
    target_compile_definitions(quackulous-client PRIVATE USE_OPENAL)
    if(QUACK_USE_OPENAL_DLOPEN)
      target_compile_definitions(quackulous-client PRIVATE USE_OPENAL_DLOPEN)
      target_include_directories(quackulous-client PRIVATE
        $<TARGET_PROPERTY:OpenAL::OpenAL,INTERFACE_INCLUDE_DIRECTORIES>
      )
    else()
      target_link_libraries(quackulous-client PRIVATE OpenAL::OpenAL)
    endif()
  endif()
  if(QUACK_USE_CURL)
    target_compile_definitions(quackulous-client PRIVATE USE_CURL)
    if(QUACK_USE_CURL_DLOPEN)
      target_compile_definitions(quackulous-client PRIVATE USE_CURL_DLOPEN)
      target_include_directories(quackulous-client PRIVATE
        $<TARGET_PROPERTY:CURL::libcurl,INTERFACE_INCLUDE_DIRECTORIES>
      )
    else()
      target_link_libraries(quackulous-client PRIVATE CURL::libcurl)
    endif()
  endif()
  if(QUACK_USE_VOIP)
    target_compile_definitions(quackulous-client PRIVATE USE_VOIP)
  endif()
  if(QUACK_USE_VOIP OR QUACK_USE_CODEC_OPUS)
    target_link_libraries(quackulous-client PRIVATE Opus::opus)
  endif()
  if(QUACK_USE_CODEC_OPUS)
    target_compile_definitions(quackulous-client PRIVATE USE_CODEC_OPUS)
    target_link_libraries(quackulous-client PRIVATE OpusFile::opusfile)
  endif()
  if(QUACK_USE_CODEC_VORBIS)
    target_compile_definitions(quackulous-client PRIVATE USE_CODEC_VORBIS)
    target_link_libraries(quackulous-client PRIVATE Vorbis::vorbisfile)
  endif()
  if(QUACK_USE_MUMBLE)
    target_compile_definitions(quackulous-client PRIVATE USE_MUMBLE)
  endif()
  set_target_properties(quackulous-client PROPERTIES
    OUTPUT_NAME "tremulous.${QUACK_ARCH_STRING}"
    RUNTIME_OUTPUT_DIRECTORY "${QUACK_RUNTIME_ROOT}/$<CONFIG>"
    VS_DEBUGGER_WORKING_DIRECTORY "${QUACK_RUNTIME_ROOT}/$(Configuration)"
    VS_DEBUGGER_COMMAND_ARGUMENTS "+set sv_pure 0"
  )
  add_dependencies(quackulous-client quackulous-runtime-assets)
  quackulous_copy_runtime_dlls(quackulous-client)
  # OpenAL is loaded at runtime via LoadLibrary (USE_OPENAL_DLOPEN), so it is
  # invisible to TARGET_RUNTIME_DLLS. Stage OpenAL32.dll and its shared
  # transitive runtime dependencies (e.g. fmt) explicitly from imported targets.
  if(QUACK_USE_OPENAL AND QUACK_USE_OPENAL_DLOPEN)
    set(_oal_runtime_dlls "$<TARGET_FILE:OpenAL::OpenAL>")
    if(TARGET fmt::fmt)
      get_target_property(_fmt_type fmt::fmt TYPE)
      if(_fmt_type STREQUAL "SHARED_LIBRARY")
        list(APPEND _oal_runtime_dlls "$<TARGET_FILE:fmt::fmt>")
      endif()
    endif()
    add_custom_command(TARGET quackulous-client POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        ${_oal_runtime_dlls}
        "$<TARGET_FILE_DIR:quackulous-client>"
      COMMENT "Staging OpenAL runtime DLLs"
      VERBATIM
    )
  endif()
endif()

if(QUACK_BUILD_SERVER)
  add_executable(quackulous-dedicated
    ${QUACK_DEDICATED_SOURCES}
    "${CMAKE_CURRENT_SOURCE_DIR}/src/sys/win_resource.rc"
  )
  quackulous_target_defaults(quackulous-dedicated)
  target_compile_definitions(quackulous-dedicated PRIVATE DEDICATED)
  if(QUACK_USE_VOIP)
    target_compile_definitions(quackulous-dedicated PRIVATE USE_VOIP)
  endif()
  target_link_libraries(quackulous-dedicated PRIVATE
    ZLIB::ZLIB
    psapi
    winmm
    ws2_32
  )
  set_target_properties(quackulous-dedicated PROPERTIES
    OUTPUT_NAME "tremded.${QUACK_ARCH_STRING}"
    RUNTIME_OUTPUT_DIRECTORY "${QUACK_RUNTIME_ROOT}/$<CONFIG>"
    VS_DEBUGGER_WORKING_DIRECTORY "${QUACK_RUNTIME_ROOT}/$(Configuration)"
  )
  add_dependencies(quackulous-dedicated quackulous-runtime-assets)
  quackulous_copy_runtime_dlls(quackulous-dedicated)
endif()

if(QUACK_BUILD_CLIENT)
  add_library(quackulous-renderer-opengl1 SHARED
    ${QUACK_RENDERER_GL1_SOURCES}
  )
  quackulous_target_defaults(quackulous-renderer-opengl1)
  target_link_libraries(quackulous-renderer-opengl1 PRIVATE
    SDL2::SDL2
    JPEG::JPEG
    Freetype::Freetype
    gdi32
    ole32
    opengl32
    psapi
    winmm
    ws2_32
  )
  target_compile_definitions(quackulous-renderer-opengl1 PRIVATE BUILD_FREETYPE)
  set_target_properties(quackulous-renderer-opengl1 PROPERTIES
    OUTPUT_NAME "renderer_opengl1_${QUACK_ARCH_STRING}"
    RUNTIME_OUTPUT_DIRECTORY "${QUACK_RUNTIME_ROOT}/$<CONFIG>"
  )
  quackulous_copy_runtime_dlls(quackulous-renderer-opengl1)
endif()

if(QUACK_BUILD_CLIENT AND QUACK_BUILD_RENDERER_OPENGL2)
  add_library(quackulous-renderer-opengl2 SHARED
    ${QUACK_RENDERER_GL2_SOURCES}
    ${QUACK_RENDERER_GL2_SHADER_SOURCES}
  )
  quackulous_target_defaults(quackulous-renderer-opengl2)
  target_include_directories(quackulous-renderer-opengl2 PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/generated/renderergl2/glsl"
  )
  target_link_libraries(quackulous-renderer-opengl2 PRIVATE
    SDL2::SDL2
    JPEG::JPEG
    Freetype::Freetype
    gdi32
    ole32
    opengl32
    psapi
    winmm
    ws2_32
  )
  target_compile_definitions(quackulous-renderer-opengl2 PRIVATE RENDERER_OPENGL2 BUILD_FREETYPE)
  set_target_properties(quackulous-renderer-opengl2 PROPERTIES
    OUTPUT_NAME "renderer_opengl2_${QUACK_ARCH_STRING}"
    RUNTIME_OUTPUT_DIRECTORY "${QUACK_RUNTIME_ROOT}/$<CONFIG>"
  )
  quackulous_copy_runtime_dlls(quackulous-renderer-opengl2)
endif()

if(QUACK_BUILD_GAME_DLLS)
  add_library(quackulous-cgame SHARED ${QUACK_CGAME_SOURCES})
  quackulous_target_defaults(quackulous-cgame)
  target_compile_definitions(quackulous-cgame PRIVATE CGAME)
  set_target_properties(quackulous-cgame PROPERTIES
    OUTPUT_NAME "cgame${QUACK_ARCH_STRING}"
    RUNTIME_OUTPUT_DIRECTORY "${QUACK_RUNTIME_ROOT}/$<CONFIG>/${QUACK_BASEGAME}"
  )

  add_library(quackulous-game SHARED ${QUACK_GAME_DLL_SOURCES})
  quackulous_target_defaults(quackulous-game)
  target_compile_definitions(quackulous-game PRIVATE GAME)
  set_target_properties(quackulous-game PROPERTIES
    OUTPUT_NAME "game${QUACK_ARCH_STRING}"
    RUNTIME_OUTPUT_DIRECTORY "${QUACK_RUNTIME_ROOT}/$<CONFIG>/${QUACK_BASEGAME}"
  )

  add_library(quackulous-ui SHARED ${QUACK_UI_SOURCES})
  quackulous_target_defaults(quackulous-ui)
  target_compile_definitions(quackulous-ui PRIVATE UI)
  set_target_properties(quackulous-ui PROPERTIES
    OUTPUT_NAME "ui${QUACK_ARCH_STRING}"
    RUNTIME_OUTPUT_DIRECTORY "${QUACK_RUNTIME_ROOT}/$<CONFIG>/${QUACK_BASEGAME}"
  )
endif()

if(QUACK_BUILD_CLIENT AND BUILD_TESTING)
  add_test(
    NAME client_version
    COMMAND "$<TARGET_FILE:quackulous-client>" --version
  )
  set_tests_properties(client_version PROPERTIES LABELS "smoke")

  add_test(
    NAME runtime_layout
    COMMAND powershell
      -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/smoke-runtime.ps1"
      -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
      -Arch "${QUACK_ARCH_STRING}"
      -RequireServer "$<IF:$<BOOL:${QUACK_BUILD_SERVER}>,1,0>"
      -RequireOpenGL2 "$<IF:$<BOOL:${QUACK_BUILD_RENDERER_OPENGL2}>,1,0>"
  )
  set_tests_properties(runtime_layout PROPERTIES LABELS "smoke")

  add_test(
    NAME client_startup_smoke
    COMMAND powershell
      -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/startup-smoke.ps1"
      -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
      -TestIQM
  )
  set_tests_properties(client_startup_smoke PROPERTIES
    LABELS "smoke;interactive"
    TIMEOUT 90
  )

  add_test(
    NAME client_bot_defense_smoke
    COMMAND powershell
      -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/startup-smoke.ps1"
      -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
      -TestDefense
  )
  set_tests_properties(client_bot_defense_smoke PROPERTIES
    LABELS "smoke;interactive;bots"
    TIMEOUT 90
  )

  add_test(
    NAME client_renderer_bootstrap
    COMMAND powershell
      -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/client-module-smoke.ps1"
      -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
      -Module renderer
  )
  set_tests_properties(client_renderer_bootstrap PROPERTIES
    LABELS "smoke;bringup;interactive"
    TIMEOUT 90
  )

  if(QUACK_BUILD_RENDERER_OPENGL2)
    add_test(
      NAME client_startup_opengl2_smoke
      COMMAND powershell
        -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/startup-smoke.ps1"
        -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
        -Renderer opengl2 -TestIQM
    )
    set_tests_properties(client_startup_opengl2_smoke PROPERTIES
      LABELS "smoke;interactive"
      TIMEOUT 90
    )

    add_test(
      NAME client_lighting_opengl2_smoke
      COMMAND powershell
        -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/startup-smoke.ps1"
        -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
        -Renderer opengl2 -TestLighting -TestIQM
    )
    set_tests_properties(client_lighting_opengl2_smoke PROPERTIES
      LABELS "smoke;interactive"
      TIMEOUT 90
    )

    add_test(
      NAME client_renderer_opengl2_bootstrap
      COMMAND powershell
        -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/client-module-smoke.ps1"
        -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
        -Module renderer-opengl2
    )
    set_tests_properties(client_renderer_opengl2_bootstrap PROPERTIES
      LABELS "smoke;bringup;interactive"
      TIMEOUT 90
    )

    add_test(
      NAME client_display_ultrawide_windowed_opengl2
      COMMAND powershell
        -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/client-module-smoke.ps1"
        -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
        -Module renderer-opengl2
        -CustomWidth 3440
        -CustomHeight 1440
        -Fullscreen 0
    )
    set_tests_properties(client_display_ultrawide_windowed_opengl2 PROPERTIES
      LABELS "smoke;display;interactive"
      TIMEOUT 90
    )

    add_test(
      NAME client_display_fullscreen_opengl2
      COMMAND powershell
        -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/client-module-smoke.ps1"
        -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
        -Module renderer-opengl2
        -CustomWidth 1920
        -CustomHeight 1080
        -Fullscreen 1
        -ModeRegex "MODE: -1, [0-9]+ x [0-9]+ fullscreen"
    )
    set_tests_properties(client_display_fullscreen_opengl2 PROPERTIES
      LABELS "smoke;display;interactive"
      TIMEOUT 90
    )
  endif()

  add_test(
    NAME client_filesystem_network_bootstrap
    COMMAND powershell
      -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/client-module-smoke.ps1"
      -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
      -Module filesystem-network
  )
  set_tests_properties(client_filesystem_network_bootstrap PROPERTIES
    LABELS "smoke;bringup;interactive"
    TIMEOUT 90
  )

  add_test(
    NAME client_audio_bootstrap
    COMMAND powershell
      -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/client-module-smoke.ps1"
      -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
      -Module audio
  )
  set_tests_properties(client_audio_bootstrap PROPERTIES
    LABELS "smoke;bringup;interactive"
    TIMEOUT 90
  )

  add_test(
    NAME client_audio_openal_bootstrap
    COMMAND powershell
      -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/client-module-smoke.ps1"
      -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
      -Module audio-openal
  )
  set_tests_properties(client_audio_openal_bootstrap PROPERTIES
    LABELS "smoke;bringup;interactive"
    TIMEOUT 90
  )
endif()

if(QUACK_BUILD_SERVER AND BUILD_TESTING)
  add_test(
    NAME dedicated_version
    COMMAND "$<TARGET_FILE:quackulous-dedicated>" --version
  )
  set_tests_properties(dedicated_version PROPERTIES LABELS "server")

  add_test(
    NAME server_bot_progression_smoke
    COMMAND powershell
      -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/bot-progression-smoke.ps1"
      -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-dedicated>"
  )
  add_test(
    NAME server_bot_builders_smoke
    COMMAND powershell
      -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/bot-progression-smoke.ps1"
      -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-dedicated>"
      -Builders -Map transit
  )
  add_test(
    NAME server_bot_strategy_smoke
    COMMAND powershell
      -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/bot-progression-smoke.ps1"
      -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-dedicated>"
      -Strategy
  )
  set_tests_properties(server_bot_progression_smoke server_bot_builders_smoke server_bot_strategy_smoke PROPERTIES
    LABELS "smoke;server;bots;interactive"
    TIMEOUT 90
  )
endif()

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets/" DESTINATION "${QUACK_BASEGAME}")
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/misc/server.cfg" DESTINATION ".")

if(QUACK_BUILD_CLIENT)
  install(TARGETS quackulous-client quackulous-renderer-opengl1
    RUNTIME DESTINATION "."
  )
  if(QUACK_BUILD_RENDERER_OPENGL2)
    install(TARGETS quackulous-renderer-opengl2
      RUNTIME DESTINATION "."
    )
  endif()
endif()

if(QUACK_BUILD_SERVER)
  install(TARGETS quackulous-dedicated
    RUNTIME DESTINATION "."
  )
endif()

if(QUACK_BUILD_GAME_DLLS)
  install(TARGETS quackulous-cgame quackulous-game quackulous-ui
    RUNTIME DESTINATION "${QUACK_BASEGAME}"
  )
endif()

if(QUACK_BUILD_CLIENT AND QUACK_BUILD_SERVER AND BUILD_TESTING)
  add_test(
    NAME integration_multiplayer_handshake
    COMMAND powershell
      -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/multiplayer-smoke.ps1"
      -RuntimeRoot "$<TARGET_FILE_DIR:quackulous-client>"
  )
  set_tests_properties(integration_multiplayer_handshake PROPERTIES
    LABELS "smoke;integration;interactive"
    TIMEOUT 90
  )
endif()
