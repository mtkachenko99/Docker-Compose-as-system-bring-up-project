# edge_core: pure, dependency-light domain library shared by every service.
# Depends only on nlohmann_json (no MAVSDK, no sockets), so it builds and unit
# tests anywhere - including CI runners without a flight stack.
add_library(edge_core
    src/schema.cpp
    src/event_bus.cpp
    src/c2_policy.cpp
    src/mission_manager.cpp
    src/health_manager.cpp
    src/recorder.cpp
)

target_include_directories(edge_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

target_link_libraries(edge_core PUBLIC nlohmann_json::nlohmann_json)

target_compile_features(edge_core PUBLIC cxx_std_20)
target_compile_options(edge_core PRIVATE -Wall -Wextra)
