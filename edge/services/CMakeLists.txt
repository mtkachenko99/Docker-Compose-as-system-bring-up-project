# Pure-logic service entrypoints (no MAVSDK). edge_demo runs the full pipeline
# offline and doubles as a deterministic CI smoke test.
add_executable(edge_demo edge_demo.cpp)
target_link_libraries(edge_demo PRIVATE edge_core)
target_compile_options(edge_demo PRIVATE -Wall -Wextra)
