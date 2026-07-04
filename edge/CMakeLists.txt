cmake_minimum_required(VERSION 3.20)
project(edge_platform CXX)

# Single build entry point for the whole edge stack. The MAVSDK-backed
# c2_service is opt-in (EDGE_BUILD_C2) because MAVSDK is only present inside the
# service container; everything else (core library, demo, tests) builds anywhere.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(EDGE_BUILD_C2 "Build the MAVSDK-backed c2_service (requires MAVSDK)" OFF)
option(EDGE_BUILD_TESTS "Build GoogleTest unit tests" ON)

include(FetchContent)
FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install    OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(nlohmann_json)

add_subdirectory(core)
add_subdirectory(services)

if(EDGE_BUILD_C2)
    add_subdirectory(c2)
endif()

if(EDGE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
