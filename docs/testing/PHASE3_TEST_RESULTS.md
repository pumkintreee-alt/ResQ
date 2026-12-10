# Phase 3 test results (traffic-aware dispatch, trace, trips)

Only things that were really executed are listed as passed.

## Executed and passed (Linux sandbox, g++ 13.3, `-std=c++17 -Wall -Wextra -Wpedantic`, zero warnings)

| Suite | Command (g++ equivalent of the CMake target) | Result |
|---|---|---|
| Unit tests (`resq_tests`) | all `tests/unit/*.cpp` + core | **102 tests, 15043 checks, 0 failed** (78 older + 24 new in `test_traffic.cpp`) |
| API integration (`resq_api_tests`) | `tests/integration/test_api.cpp` | **10 tests, 171 checks, 0 failed** (unchanged older suite, still green) |
| Traffic API integration (`resq_api_traffic_tests`) | `tests/integration/test_api_traffic.cpp` | **8 tests, 119 checks, 0 failed** |
| DSA report (`resq_report`) | `tests/report/dsa_report.cpp` | **16 / 16 rows PASS** |
| Frontend unit tests | `node --test tests/frontend/unit.test.mjs` (Node 22) | **27 / 27 pass** (8 new: trace replay, player, colours, pickup filter) |
| Browser end-to-end | `python tests/e2e/spiderweb_e2e.py <url>` (headless Chromium, real server) | **30 checks, 0 failed**, no console errors |

New tests cover: our `VertexMinHeap` (order, ties, 400 random items, empty), traffic multipliers and parsing, clear traffic equals plain
shortest path, heavy/moderate traffic changing the route, blocked roads and unreachable targets, Dijkstra trace content (start/visit
order, relax always improves, blocked events, unreachable finish), traffic-aware ambulance selection, both tie-break rules, blocked
excluded with a reason, confirm refused for a blocked ambulance (409), pickup-area rule, presets, invalid road/level, trip lifecycle
with a fake clock (phases, automatic completion, ambulance released, clock moving backwards), time-scale validation, traffic and trip
times surviving export/import and a real server restart, rejected bad saved traffic changing nothing, version-1 state files still loading,
settings validation, automatic completion over HTTP.

The browser test found one real bug (a manually chosen ambulance stayed selected after traffic changed, so "Assign" could assign a
different ambulance than the one recommended). It is fixed and the test now passes.

## NOT executed (be honest in the viva)

* **CMake / Ninja build and MSYS2 GCC 16.2 on Windows**: the sandbox has no CMake or Ninja and no Windows. All binaries were built
  with plain `g++` on Linux. `CMakeLists.txt` and `backend/CMakeLists.txt` were edited (new sources `VertexMinHeap.cpp`, `Traffic.cpp`,
  new test targets) but not run through CMake here. If configure complains, send me the message.
* Old Node/Playwright scripts `tests/e2e/e2e.mjs` and `tests/e2e/map.mjs` were **not run** (no Node Playwright here). They still expect
  the old Live Dispatch defaults (diagram view default, the text "Shortest road distance") and will need small updates.
  `spiderweb_e2e.py` replaces them for the new screens.
* `tests/tools/mutation_check.sh` was not re-run.
* Real OpenStreetMap view: not testable, there are no verified coordinates in the data.


---
# Journey animation update (executed in the Linux sandbox, g++ 13.3, zero warnings)

| Suite | Result |
|---|---|
| Unit tests (also built and run with AddressSanitizer + UBSan: no runtime errors) | **109 tests, 15239 checks, 0 failed** (7 new journey tests) |
| API integration (older suite, unchanged) | **10 tests, 171 checks, 0 failed** |
| Traffic / journey API integration | **9 tests, 156 checks, 0 failed** (new: pause, resume, position, speed, reset, saved state over HTTP) |
| DSA report | **16 / 16 PASS** |
| Frontend unit tests | **34 / 34 pass** (7 new for `journey.js`) |
| Browser e2e, spider-web / traffic (`spiderweb_e2e.py`) | **30 checks, 0 failed** |
| Browser e2e, complete journey (`journey_e2e.py`) | **42 checks, 0 failed** |

`journey_e2e.py` covers: dispatch, route displayed, marker visiting every node of stage 1 (no jump larger than 29 px between samples),
arrival and "patient picked up", automatic switch to the hospital Dijkstra route, the same single marker continuing through every node
of stage 2, hospital reached and trip Completed, ambulance Available, speed change (no jump; 5x -> 30x measured 5.99x faster),
the marker on the Diagram view, pause (marker and server clock frozen), resume (continues from the same place), reset (marker gone,
clock running, ambulance Available).

Bugs found by these tests and fixed: (1) the changed model needed a millisecond clock (1 s steps made the ambulance move in jumps);
(2) after Assign the diagram was not rebuilt for the journey because its cache key was unchanged; (3) the side console showed the raw
word "AtIncident".

Still NOT executed: CMake/Ninja/MSYS2 build on Windows; the older `e2e.mjs` / `map.mjs` scripts.


---
# Merge + stage-colours update (the project you uploaded as ResQ_FINAL_TEST.zip)

Your own edits were kept: `data/map.json` (real place names, 18 roads), `data/map_before_real_locations.json`, the two yellow warning banners
removed from `app.js` and `about.js`, the Map mode removed from `dispatch.js`, `.gitignore`, `package-lock.json`.
`map.json`, `app.js` and `about.js` are byte-identical to your files.

| Suite (executed, fresh builds, g++ 13.3, zero warnings) | Result |
|---|---|
| Unit tests (also with ASan + UBSan, no runtime errors) | 109 tests, 15239 checks, 0 failed |
| API integration (older suite) | 10 tests, 171 checks, 0 failed |
| Traffic + journey API integration | 9 tests, 156 checks, 0 failed |
| DSA report | 16 / 16 |
| Frontend unit tests | 36 / 36 |
| Browser e2e, journey (on YOUR map, Hazara Town) | 52 checks, 0 failed |
| Browser e2e, traffic / spider-web (on YOUR map) | 31 checks, 0 failed |

The two browser tests now read the dataset from the server (pickup area, the road whose Heavy traffic changes the winner, ambulance ids)
instead of hard-coding the old placeholder ids, so they work with your map.

Not executed: CMake/Ninja/MSYS2 build on Windows; the old `e2e.mjs` / `map.mjs` scripts.
