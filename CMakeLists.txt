cmake_minimum_required(VERSION 3.18)
project(volt_nx LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(VOLT_CORE_SOURCES
    native/core/memory.cpp
    native/core/memory_map.cpp
    native/core/logger.cpp
    native/core/emulator_loop.cpp
    native/core/emulator_diagnostics.cpp
    native/core/guest_process.cpp
    native/cpu/aarch64_decoder.cpp
    native/cpu/aarch64_executor.cpp
    native/cpu/aarch64_runner.cpp
    native/cpu/svc.cpp
    native/cpu/svc_table.cpp
    native/hle/service_manager.cpp
    native/hle/scheduler.cpp
    native/hle/svc_dispatcher.cpp
    native/hle/hid_input.cpp
    native/hle/system_timer.cpp
    native/gpu/gpu_state.cpp
    native/gpu/maxwell_3d.cpp
    native/gpu/vertex_fetch.cpp
    native/gpu/gpu_cmd_parser.cpp
    native/gpu/gpu_cmd_queue.cpp
    native/loader/lz4_decode.cpp
    native/loader/nso_loader.cpp
    native/loader/nro_loader.cpp
    native/loader/rom_loader.cpp
    native/loader/nca_reader.cpp
    native/loader/partition_fs.cpp
    native/loader/romfs_reader.cpp
    native/loader/vfs_archive.cpp
    native/vulkan/vk_context.cpp
    native/vulkan/android_presenter.cpp
)

set(VOLT_CORE_INCLUDES
    native/core
    native/cpu
    native/hle
    native/gpu
    native/loader
    native/vulkan
)

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/native/vulkan)
add_library(volt_nx SHARED
    ${VOLT_CORE_SOURCES}
    android/jni/volt_nx_jni.cpp
    native/hle/volt_touch_input.cpp
)
target_include_directories(volt_nx PRIVATE ${VOLT_CORE_INCLUDES})
target_link_libraries(volt_nx PRIVATE log dl android vulkan)

if(NOT ANDROID)
    add_executable(volt_nx_test
        ${VOLT_CORE_SOURCES}
        native/tests/volt_nx_test.cpp
    )
    target_include_directories(volt_nx_test PRIVATE ${VOLT_CORE_INCLUDES})
endif()
