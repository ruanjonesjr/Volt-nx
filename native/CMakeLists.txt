cmake_minimum_required(VERSION 3.22)
project(volt_nx_native LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

file(GLOB_RECURSE VOLT_NX_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/cpu/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/core/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/hle/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/gpu/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/loader/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/vfs/*.cpp"
)

# gpu.cpp belongs to the retired GPU state implementation. Linking it beside
# gpu_state.cpp defines a second, incompatible GpuState with identical symbols.
list(REMOVE_ITEM VOLT_NX_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/gpu/gpu.cpp")

# Keep the scheduler linked into Android's shared native library as well as host tests.
set(VOLT_NX_SCHEDULER_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/hle/scheduler.cpp")
list(FIND VOLT_NX_SOURCES "${VOLT_NX_SCHEDULER_SOURCE}" VOLT_NX_SCHEDULER_INDEX)
if(VOLT_NX_SCHEDULER_INDEX EQUAL -1)
    list(APPEND VOLT_NX_SOURCES "${VOLT_NX_SCHEDULER_SOURCE}")
endif()

add_library(volt_nx_core STATIC ${VOLT_NX_SOURCES})

target_include_directories(volt_nx_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/cpu"
    "${CMAKE_CURRENT_SOURCE_DIR}/core"
    "${CMAKE_CURRENT_SOURCE_DIR}/hle"
    "${CMAKE_CURRENT_SOURCE_DIR}/gpu"
    "${CMAKE_CURRENT_SOURCE_DIR}/loader"
    "${CMAKE_CURRENT_SOURCE_DIR}/vfs"
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/volt_nx_test.cpp")
    add_executable(volt_nx_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/volt_nx_test.cpp")
    target_link_libraries(volt_nx_test PRIVATE volt_nx_core)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/maxwell_3d_test.cpp")
    add_executable(maxwell_3d_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/maxwell_3d_test.cpp")
    target_link_libraries(maxwell_3d_test PRIVATE volt_nx_core)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/guest_process_test.cpp")
    add_executable(guest_process_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/guest_process_test.cpp")
    target_link_libraries(guest_process_test PRIVATE volt_nx_core)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/scheduler_context_test.cpp")
    add_executable(scheduler_context_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/scheduler_context_test.cpp")
    target_link_libraries(scheduler_context_test PRIVATE volt_nx_core)
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(NAME volt_nx_native_tests COMMAND volt_nx_test)
    if(TARGET scheduler_context_test)
        add_test(NAME scheduler_context_tests COMMAND scheduler_context_test)
    endif()
    if(TARGET guest_process_test)
        add_test(NAME guest_process_tests COMMAND guest_process_test)
    endif()
    if(TARGET maxwell_3d_test)
        add_test(NAME maxwell_3d_tests COMMAND maxwell_3d_test)
    endif()
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/aarch64_flags_test.cpp")
    add_executable(aarch64_flags_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/aarch64_flags_test.cpp")
    target_link_libraries(aarch64_flags_test PRIVATE volt_nx_core)
endif()

if(TARGET aarch64_flags_test)
    add_test(NAME aarch64_flags_tests COMMAND aarch64_flags_test)
endif()
