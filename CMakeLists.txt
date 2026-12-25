cmake_minimum_required(VERSION 3.20)
project(CoCFix CXX RC)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "CoCFix must be built as 32-bit (use an x86 developer prompt).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT so the DLL has no VC++ runtime dependency (matters on Proton / Steam Deck).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/third_party/imgui)

# Lighting units without D3D/game dependencies: linked into the DLL and the unit tests.
set(LIGHTING_CORE
  src/features/lighting/shader_names.cpp
  src/features/lighting/bytecode_transforms.cpp
  src/features/lighting/shader_compiler.cpp
  src/features/lighting/lighting_profile.cpp
  src/features/lighting/build_plan.cpp
  src/game/gametext.cpp
  src/features/input/keytokens.cpp
  src/features/graphics/gamma_ramp.cpp
  src/features/graphics/frame_stats.cpp
  src/game/dcotepatch.cpp
  src/features/content/savelist_core.cpp
)

# Version resource: COCFIX_VERSION "X.Y.Z" in common.h is the single source of the version.
file(READ ${CMAKE_SOURCE_DIR}/src/platform/common.h COCFIX_COMMON_H)
if(NOT COCFIX_COMMON_H MATCHES "#define COCFIX_VERSION \"([0-9]+)[.]([0-9]+)[.]([0-9]+)\"")
  message(FATAL_ERROR "COCFIX_VERSION must be MAJOR.MINOR.PATCH in src/platform/common.h")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/platform/common.h)
set_source_files_properties(src/platform/dinput8.rc PROPERTIES COMPILE_DEFINITIONS
  "COCFIX_VER_MAJOR=${CMAKE_MATCH_1};COCFIX_VER_MINOR=${CMAKE_MATCH_2};COCFIX_VER_PATCH=${CMAKE_MATCH_3}")

add_library(dinput8 SHARED
  src/platform/main.cpp
  src/features/audio/audio.cpp
  src/features/audio/audio_init.cpp
  src/platform/log.cpp
  src/platform/config.cpp
  src/hooks/hooks.cpp
  src/game/game.cpp
  src/hooks/d3d9_hooks.cpp
  src/hooks/dinput_hooks.cpp
  src/features/graphics/limiter.cpp
  src/features/ui/panel.cpp
  src/features/ui/menudialog.cpp
  src/features/ui/widgets.cpp
  src/features/ui/settings_window.cpp
  src/features/ui/developer_window.cpp
  src/features/diagnostics/devcmd.cpp
  src/platform/crash.cpp
  src/features/diagnostics/restrack.cpp
  src/hooks/filehooks.cpp
  src/features/content/unlocks.cpp
  src/features/content/savelist.cpp
  src/features/input/gamepad.cpp
  src/features/input/padsdl.cpp
  src/features/graphics/ui2d.cpp
  src/features/graphics/graphics.cpp
  src/features/graphics/gamma.cpp
  src/features/graphics/menubg.cpp
  src/features/ui/menuprompt.cpp
  src/features/input/padgame.cpp
  src/features/ui/glyphs.cpp
  src/features/ui/glyphtext.cpp
  src/features/input/padlayout.cpp
  ${LIGHTING_CORE}
  src/features/lighting/lighting_manager.cpp
  src/features/lighting/lighting_menu.cpp
  src/game/native_menu_layout.cpp
  src/features/lighting/lighting_panel.cpp
  src/features/graphics/brightness.cpp
  src/features/lighting/shader_registry.cpp
  src/features/diagnostics/memwatch.cpp
  src/platform/dinput8.def
  src/platform/dinput8.rc
  ${IMGUI_DIR}/imgui.cpp
  ${IMGUI_DIR}/imgui_draw.cpp
  ${IMGUI_DIR}/imgui_tables.cpp
  ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp
  ${IMGUI_DIR}/backends/imgui_impl_dx9.cpp
  ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
)

# game-harness (optional, separate repository): the dev command queue and screenshot helper.
# Without it the DLL builds with the command channel disabled (what CI does).
set(GAME_HARNESS_DIR "${CMAKE_SOURCE_DIR}/../game-harness" CACHE PATH "game-harness checkout")
if(EXISTS "${GAME_HARNESS_DIR}/include/harness/cmdqueue.h")
  set(HARNESS_INCLUDE "${GAME_HARNESS_DIR}/include")
else()
  message(STATUS "game-harness not found: dev command channel disabled")
endif()
target_include_directories(dinput8 PRIVATE src ${IMGUI_DIR} ${IMGUI_DIR}/backends ${HARNESS_INCLUDE})
target_compile_definitions(dinput8 PRIVATE
  WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS
  DIRECTINPUT_VERSION=0x0800
  IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
# Display version (log, settings window, crash report). A release build (the tag in CI, or a clean checkout of the
# tag) shows COCFIX_VERSION. Any other build shows the NEXT release plus a marker, e.g. 1.2.0-pr5.1a2b3c4 or
# 1.2.0-dev.1a2b3c4, so a tester's log cannot be mistaken for a release. CI sets COCFIX_COMMIT and COCFIX_PR (a
# pull request checks out a temporary merge commit); otherwise git is asked on every configure.
function(cocfix_git out)
  execute_process(COMMAND git ${ARGN} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE result OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  set(${out} "${result}" PARENT_SCOPE)
endfunction()
string(REGEX MATCH "#define COCFIX_VERSION \"([0-9]+)[.]([0-9]+)[.]([0-9]+)\"" unused "${COCFIX_COMMON_H}")
set(COCFIX_BASE "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3}")
math(EXPR COCFIX_NEXT_PATCH "${CMAKE_MATCH_3} + 1")
set(COCFIX_NEXT "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${COCFIX_NEXT_PATCH}")   # fallback without git-cliff
if("$ENV{COCFIX_COMMIT}" STREQUAL "")
  cocfix_git(COCFIX_COMMIT describe --always --dirty --abbrev=7 --exclude *)
else()
  string(SUBSTRING "$ENV{COCFIX_COMMIT}" 0 7 COCFIX_COMMIT)
endif()
if("${COCFIX_COMMIT}" STREQUAL "")
  set(COCFIX_COMMIT unknown)
endif()
cocfix_git(COCFIX_TAGGED tag --points-at HEAD --list v${COCFIX_BASE})
cocfix_git(COCFIX_CHANGES status --porcelain --untracked-files=no)
if("$ENV{GITHUB_REF_TYPE}" STREQUAL "tag" OR (NOT "${COCFIX_TAGGED}" STREQUAL "" AND "${COCFIX_CHANGES}" STREQUAL ""))
  set(COCFIX_BUILD_VERSION "${COCFIX_BASE}")
else()
  cocfix_git(COCFIX_BUMPED cliff --bumped-version)   # the number build\release.ps1 would pick
  string(REGEX REPLACE "^v" "" COCFIX_BUMPED "${COCFIX_BUMPED}")
  if(COCFIX_BUMPED MATCHES "^[0-9]+[.][0-9]+[.][0-9]+$" AND COCFIX_BUMPED VERSION_GREATER COCFIX_BASE)
    set(COCFIX_NEXT "${COCFIX_BUMPED}")
  endif()
  if("$ENV{COCFIX_PR}" STREQUAL "")
    set(COCFIX_MARKER dev)
  else()
    set(COCFIX_MARKER "pr$ENV{COCFIX_PR}")
  endif()
  set(COCFIX_BUILD_VERSION "${COCFIX_NEXT}-${COCFIX_MARKER}.${COCFIX_COMMIT}")
endif()
message(STATUS "CoCFix ${COCFIX_BUILD_VERSION}")
file(WRITE ${CMAKE_BINARY_DIR}/version.txt "${COCFIX_BUILD_VERSION}")
target_compile_definitions(dinput8 PRIVATE COCFIX_BUILD_VERSION="${COCFIX_BUILD_VERSION}")
target_compile_options(dinput8 PRIVATE /W3 /utf-8 /arch:SSE2)
target_link_libraries(dinput8 PRIVATE winmm user32 advapi32 dxguid shell32)
set_target_properties(dinput8 PROPERTIES OUTPUT_NAME "dinput8" PREFIX "")

# SDL3 reads the controllers. COCFIX_SDL3 may name an already unpacked SDL3 development package.
set(COCFIX_SDL3 "$ENV{COCFIX_SDL3}" CACHE PATH "unpacked SDL3 VC development package")
if(NOT COCFIX_SDL3)
  include(FetchContent)
  FetchContent_Declare(sdl3 DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-devel-3.4.22-VC.zip
    URL_HASH SHA256=8e2abf2c6a0d91593b1cc9af6da5368f916da7fc8defae1bb1921247ba30954b)
  FetchContent_MakeAvailable(sdl3)
  set(COCFIX_SDL3 "${sdl3_SOURCE_DIR}" CACHE PATH "unpacked SDL3 VC development package" FORCE)
endif()
target_include_directories(dinput8 PRIVATE ${COCFIX_SDL3}/include)
target_link_libraries(dinput8 PRIVATE ${COCFIX_SDL3}/lib/x86/SDL3.lib delayimp)
target_link_options(dinput8 PRIVATE /DELAYLOAD:SDL3.dll)
file(COPY ${COCFIX_SDL3}/lib/x86/SDL3.dll DESTINATION ${CMAKE_BINARY_DIR})

# Unit tests (32-bit console exe; loads <game>\Engine\d3dx9_28.dll and reads Resources\PC\SHADERS).
add_executable(cocfix_tests
  tests/test_main.cpp
  tests/test_audio.cpp
  tests/test_addresses.cpp
  src/features/audio/audio_init.cpp
  tests/test_shader_names.cpp
  tests/test_transforms.cpp
  tests/test_compiler.cpp
  tests/test_profile.cpp
  tests/test_profile_io.cpp
  tests/test_build_plan.cpp
  tests/test_gametext.cpp
  tests/test_keytokens.cpp
  tests/test_framestats.cpp
  tests/test_dcotepatch.cpp
  tests/test_gamma.cpp
  tests/test_config.cpp
  tests/test_savelist.cpp
  tests/test_padmap.cpp
  src/platform/config.cpp
  src/platform/log.cpp
  ${LIGHTING_CORE}
)
target_include_directories(cocfix_tests PRIVATE src tests ${COCFIX_SDL3}/include)
target_compile_definitions(cocfix_tests PRIVATE
  WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS DIRECTINPUT_VERSION=0x0800)
target_compile_options(cocfix_tests PRIVATE /W3 /utf-8)
target_link_libraries(cocfix_tests PRIVATE shell32)
