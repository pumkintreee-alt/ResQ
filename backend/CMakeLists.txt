# ---------------------------------------------------------------------------
# Backend build rules. This file is included by the root CMakeLists.txt with
# add_subdirectory(backend), so it has no project() line of its own.
# Paths below are relative to this folder (backend/).
#
#   resq_core        the DSA core: custom heap, graph, Dijkstra, dispatch rules
#                    (needs NO external library)
#   resq_server_lib  JSON data files, saving, REST API (needs the two headers
#                    in third_party/)
#   resq_server      the program you run (resq_server.exe)
# ---------------------------------------------------------------------------

# --- 1. DSA core -------------------------------------------------------------
add_library(resq_core
    src/domain/Emergency.cpp
    src/domain/Ambulance.cpp
    src/core/EmergencyPriorityQueue.cpp
    src/core/Graph.cpp
    src/core/Dijkstra.cpp
    src/core/VertexMinHeap.cpp
    src/core/Traffic.cpp
    src/services/DispatchManager.cpp
)
target_include_directories(resq_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")

# --- 2. HTTP backend (needs two single-header libraries in third_party/) -----
#       third_party/httplib.h          (cpp-httplib)
#       third_party/nlohmann/json.hpp  (nlohmann/json)
set(RESQ_THIRD_PARTY "${RESQ_ROOT}/third_party")
if(EXISTS "${RESQ_THIRD_PARTY}/httplib.h" AND EXISTS "${RESQ_THIRD_PARTY}/nlohmann/json.hpp")
    find_package(Threads REQUIRED)

    add_library(resq_server_lib STATIC
        src/persistence/StaticDataLoader.cpp
        src/persistence/StateStore.cpp
        src/app/Application.cpp
        src/api/ApiServer.cpp
    )
    # third_party is a SYSTEM include so warnings inside the libraries are not shown.
    target_include_directories(resq_server_lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_include_directories(resq_server_lib SYSTEM PUBLIC "${RESQ_THIRD_PARTY}")
    target_link_libraries(resq_server_lib PUBLIC resq_core Threads::Threads)
    if(WIN32)
        # cpp-httplib needs Windows sockets and a Windows 10 API level.
        target_compile_definitions(resq_server_lib PUBLIC _WIN32_WINNT=0x0A00)
        target_link_libraries(resq_server_lib PUBLIC ws2_32 wsock32)
    endif()

    add_executable(resq_server src/main.cpp)
    target_link_libraries(resq_server PRIVATE resq_server_lib)
else()
    message(WARNING
        "HTTP backend NOT built: put httplib.h and nlohmann/json.hpp into third_party/ "
        "(see docs/setup/BUILD_WINDOWS.md). The DSA core and its tests are still built.")
endif()
