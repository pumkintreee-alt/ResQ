cmake_minimum_required(VERSION 3.16)
project(ResQ VERSION 0.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Strict warnings: we want the compiler to help us find mistakes.
if(MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# The project root, so every CMake file can build paths from it.
set(RESQ_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")

# Keep every program directly inside the build folder (build/resq_server.exe,
# build/resq_tests.exe ...), exactly where they were before the folder reorganisation.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# =============================================================================
# 1. Backend: the DSA core library, the HTTP server and its libraries
#    (see backend/CMakeLists.txt)
# =============================================================================
add_subdirectory(backend)

# =============================================================================
# 2. Tests (they use the backend libraries defined above)
# =============================================================================
enable_testing()

# --- DSA core unit tests (no external library needed) ------------------------
add_executable(resq_tests
    tests/unit/test_main.cpp
    tests/unit/test_emergency.cpp
    tests/unit/test_emergency_priority_queue.cpp
    tests/unit/test_helper_selftest.cpp
    tests/unit/test_graph.cpp
    tests/unit/test_dijkstra.cpp
    tests/unit/test_dispatch_manager.cpp
    tests/unit/test_traffic.cpp
)
target_include_directories(resq_tests PRIVATE "${RESQ_ROOT}/tests")
target_link_libraries(resq_tests PRIVATE resq_core)
add_test(NAME resq_unit_tests COMMAND resq_tests)

# --- Readable test report (prints input / expected / actual / result) --------
add_executable(resq_report tests/report/dsa_report.cpp)
target_link_libraries(resq_report PRIVATE resq_core)

# --- HTTP API integration tests (only when the server libraries exist) -------
if(TARGET resq_server_lib)
    add_executable(resq_api_tests tests/integration/test_api.cpp)
    target_include_directories(resq_api_tests PRIVATE "${RESQ_ROOT}/tests")
    target_link_libraries(resq_api_tests PRIVATE resq_server_lib)
    target_compile_definitions(resq_api_tests PRIVATE
        RESQ_FRONTEND_DIR="${RESQ_ROOT}/frontend")
    add_test(NAME resq_api_tests COMMAND resq_api_tests)

    add_executable(resq_api_traffic_tests tests/integration/test_api_traffic.cpp)
    target_include_directories(resq_api_traffic_tests PRIVATE "${RESQ_ROOT}/tests")
    target_link_libraries(resq_api_traffic_tests PRIVATE resq_server_lib)
    add_test(NAME resq_api_traffic_tests COMMAND resq_api_traffic_tests)
endif()
