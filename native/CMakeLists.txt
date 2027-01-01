cmake_minimum_required(VERSION 3.22)
project(E33CoopNative)

# RE-UE4SS épinglé sur le même commit que l'UE4SS.dll livré (ABI C++ non stable).
add_subdirectory(third_party/RE-UE4SS)

# After it, when PolyHook's sources are there, and before anything is compiled.
include(FetchContent)
include(cmake/patch_polyhook.cmake)
FetchContent_GetProperties(PolyHook2 SOURCE_DIR E33_POLYHOOK_DIR)
e33_patch_polyhook("${E33_POLYHOOK_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/common")

add_subdirectory(mod)
