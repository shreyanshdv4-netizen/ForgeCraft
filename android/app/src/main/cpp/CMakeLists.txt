cmake_minimum_required(VERSION 3.22.1)
project(forgecraft LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(ENGINE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../engine")

add_library(forgecraft SHARED
    JniBridge.cpp
    ${ENGINE_ROOT}/core/Noise.cpp
    ${ENGINE_ROOT}/core/Jobs.cpp
    ${ENGINE_ROOT}/core/Game.cpp
    ${ENGINE_ROOT}/voxel/Block.cpp
    ${ENGINE_ROOT}/voxel/Chunk.cpp
    ${ENGINE_ROOT}/world/TerrainGen.cpp
    ${ENGINE_ROOT}/world/World.cpp
    ${ENGINE_ROOT}/physics/Physics.cpp
    ${ENGINE_ROOT}/player/Player.cpp
    ${ENGINE_ROOT}/entities/Entity.cpp
    ${ENGINE_ROOT}/inventory/Item.cpp
    ${ENGINE_ROOT}/inventory/Inventory.cpp
    ${ENGINE_ROOT}/crafting/Crafting.cpp
    ${ENGINE_ROOT}/audio/Audio.cpp
    ${ENGINE_ROOT}/audio/AudioBackendSLES.cpp
    ${ENGINE_ROOT}/storage/WorldSave.cpp
    ${ENGINE_ROOT}/input/TouchInput.cpp
    ${ENGINE_ROOT}/renderer/Shader.cpp
    ${ENGINE_ROOT}/renderer/Texture.cpp
    ${ENGINE_ROOT}/renderer/ParticleSystem.cpp
    ${ENGINE_ROOT}/renderer/UIRenderer.cpp
    ${ENGINE_ROOT}/renderer/WorldRenderer.cpp
)

target_include_directories(forgecraft PRIVATE "${ENGINE_ROOT}")

target_compile_options(forgecraft PRIVATE
    -O2
    -Wall
    -Wextra
    -ffunction-sections
    -fdata-sections
)

# 16 KB page alignment for Android 15+ device compatibility
target_link_options(forgecraft PRIVATE
    -Wl,--gc-sections
    -Wl,-z,max-page-size=16384
)

target_link_libraries(forgecraft
    android
    EGL
    GLESv2
    OpenSLES
    log
)
