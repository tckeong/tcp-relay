cmake_minimum_required(VERSION 3.20)
project(tcp-relay LANGUAGES CXX)

# Without a build type CMake passes neither -g nor -O; default to a debuggable build.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Threads REQUIRED)

add_executable(tcp-relay
    src/main.cpp
    src/relay_loop.cpp
    src/backend_pool.cpp
)
target_include_directories(tcp-relay PRIVATE include)
target_compile_options(tcp-relay PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(tcp-relay PRIVATE Threads::Threads)
