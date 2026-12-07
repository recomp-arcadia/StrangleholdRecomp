# stranglehold - ReXGlue Recompiled Project (Clean-Room)
#
# Set -DSTRANGLEHOLD_INSTALLER_ONLY=ON (e.g. in GitHub Actions) to build ONLY
# the standalone Clean-Room Windows Setup installer & self-tests without
# requiring the ReXGlue SDK or any local game files.

cmake_minimum_required(VERSION 3.25)
project(stranglehold LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(
  STRANGLEHOLD_INSTALLER_ONLY
  "Build only the Clean-Room Windows installer and asset self-test (no ReXGlue SDK or XEX needed)"
  OFF
)

if (WIN32 AND STRANGLEHOLD_INSTALLER_ONLY)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif ()

# Clean-Room BYOG asset management & configuration (no dependency on recompiled code).
add_library(
  stranglehold_assets STATIC
  src/assets/sha256.cpp
  src/assets/xdvdfs.cpp
  src/assets/asset_manager.cpp
  src/config/user_config.cpp
  src/platform/platform_paths.cpp
)
target_include_directories(stranglehold_assets PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
if (WIN32)
  target_link_libraries(stranglehold_assets PUBLIC comdlg32 ole32 shell32)
endif ()

# Lightweight console self-test verifying BYOG validation & error handling (when tests/ is present).
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/asset_manager_selftest.cpp")
  add_executable(stranglehold_asset_selftest tests/asset_manager_selftest.cpp)
  target_link_libraries(stranglehold_asset_selftest PRIVATE stranglehold_assets)
endif ()

# Clean-Room standalone Windows GUI Installer & Local Builder (when installer/ is present).
# End-user standalone builds omit installer/ so Python3 is not required on the user's PC.
if (WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/installer/win_installer.cpp")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(STRANGLEHOLD_EMBEDDED_SOURCES_H "${CMAKE_CURRENT_BINARY_DIR}/embedded_sources.h")
  file(
    GLOB_RECURSE STRANGLEHOLD_CLEANROOM_SRC_DEPS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*"
    "${CMAKE_CURRENT_SOURCE_DIR}/config/*"
  )
  add_custom_command(
    OUTPUT "${STRANGLEHOLD_EMBEDDED_SOURCES_H}"
    COMMAND
      ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_cleanroom_sources.py"
      --repo-root "${CMAKE_CURRENT_SOURCE_DIR}" --out "${STRANGLEHOLD_EMBEDDED_SOURCES_H}"
    DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_cleanroom_sources.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt"
      "${CMAKE_CURRENT_SOURCE_DIR}/CMakePresets.json"
      "${CMAKE_CURRENT_SOURCE_DIR}/stranglehold_manifest.toml"
      "${CMAKE_CURRENT_SOURCE_DIR}/config.toml.example"
      ${STRANGLEHOLD_CLEANROOM_SRC_DEPS}
    COMMENT "Embedding Clean-Room build sources into StrangleholdRecomp"
    VERBATIM
  )
  add_executable(
    StrangleholdRecomp WIN32 installer/win_installer.cpp "${STRANGLEHOLD_EMBEDDED_SOURCES_H}"
  )
  target_include_directories(StrangleholdRecomp PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  target_link_libraries(
    StrangleholdRecomp PRIVATE stranglehold_assets comctl32 comdlg32 ole32 shell32 uuid
  )
elseif (UNIX AND NOT APPLE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/installer/linux_installer.cpp")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  find_package(Threads REQUIRED)
  set(STRANGLEHOLD_EMBEDDED_SOURCES_H "${CMAKE_CURRENT_BINARY_DIR}/embedded_sources.h")
  file(
    GLOB_RECURSE STRANGLEHOLD_CLEANROOM_SRC_DEPS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*"
    "${CMAKE_CURRENT_SOURCE_DIR}/config/*"
  )
  add_custom_command(
    OUTPUT "${STRANGLEHOLD_EMBEDDED_SOURCES_H}"
    COMMAND
      ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_cleanroom_sources.py"
      --repo-root "${CMAKE_CURRENT_SOURCE_DIR}" --out "${STRANGLEHOLD_EMBEDDED_SOURCES_H}"
    DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_cleanroom_sources.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt"
      "${CMAKE_CURRENT_SOURCE_DIR}/CMakePresets.json"
      "${CMAKE_CURRENT_SOURCE_DIR}/stranglehold_manifest.toml"
      "${CMAKE_CURRENT_SOURCE_DIR}/config.toml.example"
      ${STRANGLEHOLD_CLEANROOM_SRC_DEPS}
    COMMENT "Embedding Clean-Room build sources into StrangleholdRecomp"
    VERBATIM
  )
  add_executable(
    StrangleholdRecomp installer/linux_installer.cpp "${STRANGLEHOLD_EMBEDDED_SOURCES_H}"
  )
  target_include_directories(StrangleholdRecomp PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  target_link_libraries(StrangleholdRecomp PRIVATE stranglehold_assets Threads::Threads)
  target_link_options(
    StrangleholdRecomp PRIVATE -Wl,--as-needed -static-libstdc++ -static-libgcc
  )
  set_target_properties(
    StrangleholdRecomp
    PROPERTIES
      BUILD_RPATH "$ORIGIN:$ORIGIN/lib"
      INSTALL_RPATH "$ORIGIN:$ORIGIN/lib"
      BUILD_WITH_INSTALL_RPATH TRUE
  )
endif ()

if (NOT STRANGLEHOLD_INSTALLER_ONLY)
  # Allow passing the ReXGlue SDK via -DREXGLUE_SDK_DIR=..., REXGLUE_SDK env var,
  # or standard CMAKE_PREFIX_PATH (no hardcoded machine-specific paths).
  set(REXGLUE_SDK_DIR
      ""
      CACHE PATH "Path to installed ReXGlue SDK (optional if REXGLUE_SDK or CMAKE_PREFIX_PATH is set)"
  )
  if (NOT REXSDK_DIR)
    if (REXGLUE_SDK_DIR AND EXISTS "${REXGLUE_SDK_DIR}")
      list(PREPEND CMAKE_PREFIX_PATH "${REXGLUE_SDK_DIR}")
    elseif (DEFINED ENV{REXGLUE_SDK} AND EXISTS "$ENV{REXGLUE_SDK}")
      list(PREPEND CMAKE_PREFIX_PATH "$ENV{REXGLUE_SDK}")
    endif ()
  endif ()

  if (REXSDK_DIR)
    add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
  else ()
    find_package(rexglue 0.12.0 REQUIRED CONFIG)
  endif ()
  rexglue_project(stranglehold OUTPUT_DIR generated/default)

  # Host sources. src/main.cpp stays on the executable.
  set(STRANGLEHOLD_HOST_SOURCES
      src/stranglehold_hooks.cpp
      src/hooks/timing_hooks.cpp
      src/hooks/aspect_hooks.cpp
      src/stubs/xbox_stubs.cpp
      src/ui/settings_overlay.cpp
  )

  # OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
  add_library(stranglehold_common OBJECT ${STRANGLEHOLD_HOST_SOURCES})
  rexglue_setup_host_library(stranglehold_common)

  if (WIN32)
    add_executable(stranglehold WIN32 src/main.cpp)
  else ()
    add_executable(stranglehold src/main.cpp)
  endif ()

  rexglue_setup_target(stranglehold)
  target_link_libraries(stranglehold PRIVATE stranglehold_common stranglehold_assets)
  if (UNIX AND NOT APPLE)
    set_target_properties(
      stranglehold
      PROPERTIES
        BUILD_RPATH "$ORIGIN:$ORIGIN/lib"
        INSTALL_RPATH "$ORIGIN:$ORIGIN/lib"
        INSTALL_RPATH_USE_LINK_PATH FALSE
    )
  endif ()
endif ()
