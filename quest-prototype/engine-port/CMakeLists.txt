cmake_minimum_required(VERSION 3.24)
project(BF2QuestEnginePort LANGUAGES C CXX)

# Compile the original, pinned engine modules without its desktop SDL/Ruffle
# application. This is a native-library milestone, not a playable BF2 port.
if(NOT ANDROID OR NOT ANDROID_ABI STREQUAL "arm64-v8a")
  message(FATAL_ERROR "This target requires the Android NDK and arm64-v8a")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS OFF)
set(OBF2_COMMIT "7314476c23e0676d7666351df5a65154a6fafdc4")
set(OBF2_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../reference/OpenBattlefield2-${OBF2_COMMIT}")
if(NOT EXISTS "${OBF2_SOURCE}/src/core/CMakeLists.txt")
  message(FATAL_ERROR "Pinned OpenBattlefield2 checkout is missing")
endif()

add_library(obf2_flags INTERFACE)
target_compile_options(obf2_flags INTERFACE -Wall -Wextra -Wpedantic)
add_subdirectory("${OBF2_SOURCE}/third_party/miniz" third_party/miniz)
add_subdirectory("${OBF2_SOURCE}/third_party/stb" third_party/stb)

set(engine_modules core conscript vfs mesh anim texture game level loc engine
                   net meme font hud server session)
set(engine_libraries)
foreach(module IN LISTS engine_modules)
  add_subdirectory("${OBF2_SOURCE}/src/${module}" "engine/${module}")
  list(APPEND engine_libraries "obf2_${module}")
endforeach()

option(BF2_LINK_ENGINE_AUDIT "Link all objects for the engine port audit" ON)
if(BF2_LINK_ENGINE_AUDIT)
add_library(bf2_engine_port SHARED port_identity.cpp)
target_compile_definitions(bf2_engine_port PRIVATE OBF2_COMMIT="${OBF2_COMMIT}")
# Include every compiled object so link success cannot merely mean unused
# engine code was discarded. No stub replacements for missing engine symbols.
target_link_libraries(bf2_engine_port PRIVATE
  "-Wl,--whole-archive" ${engine_libraries} miniz stb_image
  "-Wl,--no-whole-archive")
target_link_options(bf2_engine_port PRIVATE
  "-Wl,--no-undefined" "-Wl,-z,max-page-size=16384")
endif()
