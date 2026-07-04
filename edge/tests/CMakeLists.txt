# GoogleTest suite for edge_core. Uses the system GTest package (no download);
# every test targets pure logic, so the suite runs fast and hermetically in CI.
find_package(GTest REQUIRED)
include(GoogleTest)

add_executable(edge_tests
    test_schema.cpp
    test_c2_policy.cpp
    test_mission_manager.cpp
    test_health_manager.cpp
    test_event_bus.cpp
    test_recorder.cpp
)

target_link_libraries(edge_tests PRIVATE
    edge_core
    GTest::gtest
    GTest::gtest_main
)

target_compile_options(edge_tests PRIVATE -Wall -Wextra)

gtest_discover_tests(edge_tests)
