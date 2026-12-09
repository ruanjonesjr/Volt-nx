cmake_minimum_required(VERSION 3.22)
project(volt_nx_jni LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../native" volt_nx_core_build)

add_library(volt_nx_jni SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/volt_nx_jni.cpp"
)

target_link_libraries(volt_nx_jni PRIVATE
    volt_nx_core
    log
)
