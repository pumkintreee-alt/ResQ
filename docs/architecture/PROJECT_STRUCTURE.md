# Project structure

```
ResQ/
├── CMakeLists.txt            root build file: project settings, add_subdirectory(backend), and the test programs
├── README.md
├── backend/
│   ├── CMakeLists.txt        builds resq_core (DSA), resq_server_lib (API, files) and resq_server
│   ├── include/resq/         headers
│   │   ├── domain/           Emergency, Ambulance, Hospital, OpResult (plain data + small helpers)
│   │   ├── core/             EmergencyPriorityQueue (custom heap), Graph (adjacency list), Dijkstra
│   │   ├── services/         DispatchManager (all dispatch rules)
│   │   ├── persistence/      StaticDataLoader (reads data/*.json), StateStore (saves emergencies)
│   │   ├── app/              Application (start-up wiring)
│   │   └── api/              ApiServer (REST endpoints)
│   └── src/                  the matching .cpp files, and main.cpp
├── frontend/                 index.html, css/, js/ (+ js/pages/), vendor/leaflet/ (optional)
├── data/                     map.json, hospitals.json, ambulances.json
├── state/                    state.json is written here when the server runs
├── tests/
│   ├── unit/                 C++ tests of the DSA core (resq_tests)
│   ├── integration/          C++ tests of the HTTP API (resq_api_tests)
│   ├── frontend/             Node tests of the pure JavaScript modules
│   ├── e2e/                  browser tests (optional; need Node + Playwright)
│   ├── report/, tools/       readable test report program, mutation check script
│   └── TestHelper.h          the small test helper used by the C++ tests
├── third_party/              httplib.h, nlohmann/json.hpp
└── docs/                     setup/, architecture/, testing/, algorithms/, presentation/
```

How the pieces connect: the browser calls the REST API in `backend/src/api/ApiServer.cpp`, which only validates input and calls
`DispatchManager`. `DispatchManager` owns the `Graph`, the `EmergencyPriorityQueue` and the records, and uses `Dijkstra`.
The HTTP layer never contains routing or dispatch decisions, and the frontend only displays the answers.


## Phase 3 additions
* `backend/.../core/Traffic.*` traffic levels and multipliers; `core/VertexMinHeap.*` heap used inside Dijkstra;
  `core/Dijkstra.*` now has `findPath` (traffic + trace).
* `services/DispatchManager` also owns traffic, trip timing and the ambulance-selection rule.
* `frontend/js/web.js` (SVG spider-web), `frontend/js/traceplayer.js` (pure replay logic, unit-tested).
* `tests/unit/test_traffic.cpp`, `tests/integration/test_api_traffic.cpp`, `tests/e2e/spiderweb_e2e.py`.
* `docs/VIVA_PREP.md`, `docs/testing/PHASE3_TEST_RESULTS.md`.
