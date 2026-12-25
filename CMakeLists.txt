cmake_minimum_required(VERSION 3.22)
project(switch_android_loader LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(switch_loader_core STATIC
    src/nso_loader.cpp
    src/mod0_linker.cpp
    src/aarch64_patcher.cpp
    src/hle_horizon.cpp
    src/hle_nnsdk.cpp
    src/gpu_maxwell_spirv.cpp
    src/nvn_replay.cpp
    src/gfx_vulkan.cpp
    src/platform_audio_input.cpp
    src/port_manifest.cpp
    src/patch_cache.cpp
    src/device_preset.cpp
)

target_include_directories(switch_loader_core PUBLIC src)
target_compile_options(switch_loader_core PRIVATE -Wall -Wextra -Wpedantic)

if(ANDROID)
    add_library(switch_loader SHARED src/android_jni.cpp)
    target_compile_definitions(switch_loader_core PUBLIC HAVE_VULKAN=1)
    target_link_libraries(switch_loader PRIVATE switch_loader_core log android vulkan aaudio)
else()
    find_package(Threads REQUIRED)
    add_executable(switch_loader src/main.cpp)
    target_link_libraries(switch_loader PRIVATE switch_loader_core Threads::Threads)
endif()
