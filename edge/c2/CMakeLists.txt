# c2_service target. Added by the top-level build only when EDGE_BUILD_C2=ON
# (MAVSDK is present). The safety policy itself lives in edge_core, so this
# target is just the MAVLink/UDP plumbing around edge::C2Policy.
find_package(MAVSDK REQUIRED)

add_executable(c2_service
    src/main.cpp
    src/fc_link.cpp
    src/c2_controller.cpp
)

target_include_directories(c2_service PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(c2_service PRIVATE
    edge_core
    MAVSDK::mavsdk
    nlohmann_json::nlohmann_json
)

target_compile_options(c2_service PRIVATE -Wall -Wextra)
