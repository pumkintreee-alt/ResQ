# ResQ: Phase 1 audit and implementation plan

Status: **audit only. No source file was changed in this phase** (only this plan and a data worksheet were added).

## Approved amendments (after your review; these override anything below that says otherwise)

1. **GPS is out of scope** in every phase (presentation on one laptop, offline).
2. **Data is practical:** a predefined *simulated* road network may be used for the demonstration, always labelled simulated and never presented as verified geography. You supply verified coordinates and distances where reliable sources exist; unverified data stays separate and clearly labelled; missing verification never blocks a phase.
3. **The spider-web Dijkstra visualization is a major priority:** neon green exploration, red/amber traffic, electric-blue final route, driven by the real C++ exploration trace.
4. **Frontend quality over feature count:** dark navy/charcoal design, fewer polished responsive features, most attention on Live Dispatch. The extra Learning Lab topics (stack, queue, linked list, BST, sorting, hash table) are dropped unless requested.
5. **Build baseline corrected** (see finding 5).
6. **The C++ stays explainable** to a third-semester student (graph, custom heap, Dijkstra, traffic weights, ambulance selection, route visualization).
7. **Process:** one phase at a time; intended changes explained before files are modified; exact commands after each phase; wait for your results. Phase 2 (folders) is done; see `docs/testing/` and the Phase 2 summary.
Everything below marked "observed" was run in my sandbox; everything marked "unverified" could not be checked there.

## 1. Key findings (read these first)

1. **Verified Quetta geography cannot come from me.** My environment has no internet, and I will not write coordinates or road distances from memory. You collect the real values with the worksheet (`docs/setup/data-collection-worksheet.md`); I convert and validate them. Until then, any Quetta-named data stays `verified: false`.
2. **Offline presentation vs OpenStreetMap tiles conflict.** OSM map tiles need internet. The spider-web network visualization and all routing work fully offline. Plan: Live Dispatch gets two views, the *Network (spider-web)* view, fully offline and the main demo view, and the *Map* view, which needs internet for tiles but still draws verified nodes and routes without them.
3. **The new "fastest route" rule replaces an earlier rule.** Ambulance selection currently ranks by road distance (your earlier design rule). The new brief ranks by traffic-adjusted travel time. I will adopt the new rule, keep distance as the first tie-breaker and as displayed information, and update tests and docs.
4. **Your two UI symptoms could not be reproduced with the current code** (details in section 4). They most likely come from stale or mixed files (your downloads contained placeholder stubs). I need one screenshot with the browser console open to be certain.
5. **Build baseline (corrected after review):** you built ResQ on Windows with MSYS2 GCC 16.2.0, CMake 4.5.1, Ninja 1.13.2 and the real cpp-httplib and nlohmann/json; `resq_tests.exe` and `resq_api_tests.exe` passed and `resq_server.exe` opened the application in the browser (Git checkpoint `73b179d`). That is the known-good baseline, re-verified after each phase. (My own sandbox tests used stand-in libraries because it has no internet.)

## 2. Baseline (observed in my sandbox)

| Suite | Result |
|---|---|
| C++ core unit tests (strict warnings, `-Werror`) | 78 tests, 13,829 checks, 0 failed |
| Backend integration test (real code + dev stand-in libraries) | 10 tests, 171 checks, 0 failed |
| Mutation check (18 injected bugs) | 18 caught, 0 survived |
| Frontend unit tests (Node) | 19 passed |
| Leaflet code path with a fake Leaflet | 6 passed |
| Browser end-to-end suite | **33 passed, 1 failed**: see D1 |
| Real libraries, CMake, Windows/MinGW build | **verified by you** (checkpoint `73b179d`): tests passed, server and browser worked |

## 3. What already works (will be preserved)

Custom binary min-heap with priority + FIFO ordering; adjacency-list graph with validation and BFS; Dijkstra with route reconstruction; DispatchManager (registration, recommendation, confirm, hospital selection, status rules, save/restore); REST API with validation and clear errors; safe state saving (temp file, backup, rename); a seven-page dashboard; tests for all of these.

## 4. Defects and gaps found

| ID | Finding | Evidence | Plan |
|---|---|---|---|
| D1 | One e2e test (mobile menu) is flaky. It reads the menu state before the app's `hashchange` handler has run. | Failed 7/8 runs as written, 0/8 when waiting for the page title (scratch copy, project untouched). Product behaviour is correct. | One-line test fix at the start of Phase 2. |
| D2 | ~~Real library / CMake / MinGW build never confirmed.~~ **Resolved:** you confirmed a successful Windows build and test run (checkpoint `73b179d`). | Your report. | Re-verify after every phase. |
| D3 | Leaflet files are absent (`frontend/vendor/leaflet/` has only a README). | Folder listing. | Phase 5: `scripts/setup.ps1` downloads pinned Leaflet 1.9.4, cpp-httplib and nlohmann/json once (needs internet; I cannot test the download). The map never references a missing file and shows a clear message if one is missing. |
| D4 | All map data is placeholder (`Placeholder junction N`, no coordinates). | `data/map.json`. | Phase 3, using your worksheet. |
| D5 | Emergency pickup list includes hospitals and ambulance bases (all 17 locations are selectable). Spec says pickup = Quetta areas, hospitals chosen separately. | `newEmergency.js` groups all types. | Add a `pickup` role; only areas/landmarks are offered. |
| D6 | Roads carry only distance. No speed, traffic, travel time. Dijkstra and ambulance ranking use distance only. | `struct Road`, `Dijkstra.cpp`, `DispatchManager.cpp`. | Phase 4 traffic model (section 6). |
| D7 | No timestamps anywhere; trips are manual; no ETA clock, progress, auto-completion, or time-based statistics. | grep for time fields: none. | Phase 4/6 trip engine; enables the Records times and Analytics page. |
| D8 | Dijkstra exposes no exploration trace; no alternative routes. | `PathResult` has only distance + path. | Phase 4: trace from the real algorithm; fastest vs shortest alternatives. |
| D9 | Folder layout differs from the target (`include/`, `src/` at the root; flat `docs/`). | Tree. | Phase 2. |
| D10 | Missing pages/features: Analytics, DSA Learning Lab, traffic panel, spider-web view, demo mode, hospital map markers/selection on the Hospitals page, fleet position/progress. | Pages list. | Phases 4 to 7. |
| D11 | ~~No GPS action.~~ | n/a | **Removed from scope by your decision.** No GPS in any phase. |
| D12 | Yellow checkboxes: not reproducible. | Audited 15 checkbox/radio controls across 8 page views: 3 custom switches, 9 blue-accent radios, 3 invisible radios under the priority cards; **0 yellow**. | Need your screenshot. Likely causes: stale CSS from the partial downloads, or a browser dark-mode extension / Windows accent colour on a native control. I will restyle every selection control explicitly regardless, so no native colour can leak through. |
| D13 | Map/diagram "not displaying correctly". | Clean run of the current code: diagram panel 450x610, 17 nodes drawn, spread 338x311 px, 0 failed requests, 0 console errors. Wrong working folder: server refuses to start with a clear message. Wrong `--frontend`: `/` returns 404 while the API works. Your downloaded `dispatch.js` is ~1 KB (a stub) and `mapview.js` is the first version (tiny fixed-size diagram). | Replace with `ResQ_project.zip`, then re-check. Phase 5 adds a visible "map status" panel and a startup check that names the exact missing file. |

## 5. Conflicts and recommended resolutions

| ID | Conflict | Simplest defensible resolution |
|---|---|---|
| C1 | Distance-based selection (earlier rule, tests, docs) vs time-based selection (new brief). | Time-based. Tie-breakers: shorter distance, then lowest ID. Update tests/docs. |
| C2 | Verified geography vs a *reproducible* "heavy traffic flips the decision" demo, which needs a designed topology. | Three separate layers: `map.json` (geography, verified flags), `traffic.json` (simulated conditions, never labelled real), `demo_scenario.json` (preset). An integration test asserts the demo outcome on the shipped data and fails loudly if you later change the topology so the scenario no longer works. |
| C3 | Real Quetta names vs "do not invent road connections". | Real area names are used as labels. Any connection or distance I cannot source is marked `verified: false`, and the UI says "sample data". Nothing unverified is ever called a real route. |
| C4 | Folder reorganization vs a working build. | Commit to Git first (`git init`, one commit) so you can revert. Move files by script, update CMake/includes/tests/docs, rebuild, rerun all suites. |
| C5 | DSA Learning Lab vs "no DSA logic in JavaScript". | Heap, graph, BFS and Dijkstra demos call the **real C++ classes** through API endpoints (step traces). Extra course topics (stack, queue, linked list, BST, sorting, hash table) are small C++ classes in a separate `lab` module, clearly labelled "not part of the dispatch engine". These extras are a stretch goal after the core. |
| C6 | ~~GPS conflict between the two briefs.~~ | n/a | **Resolved: GPS is out of scope.** The presentation runs on one laptop, offline. |
| C7 | "No Node.js" vs Node-based tests. | Node/Playwright are used only by the optional test scripts. The app, build and demo need no Node. |
| C8 | Palette. | Adopt the specified tokens (navy `#101827`, `#17243A`, charcoal `#292D35`, neon green `#39FF88` = active exploration only, electric blue `#36B9FF` = final route only, red `#FF414D`, amber `#F5B942`). Existing "available/ok" teal stays distinct from neon green. |

## 6. Technical design for the new features (to be built in Phases 4 to 7)

**Roads.** Each road gets a stable `id`, `baseSpeedKmh`, and a traffic condition kept in `traffic.json`: Clear / Moderate / Heavy / Blocked.
**Weight.** `travelMinutes = distanceKm / baseSpeedKmh * 60 * factor`. Factors come from data (default Clear 1.0, Moderate 1.5, Heavy 2.5; labelled simulated). Blocked roads are skipped in every calculation. With all roads Clear and one default speed this reduces exactly to distance / speed.
**Dijkstra.** The same algorithm with a `WeightMode` (`Distance` or `TravelTime`); result carries both totals. An optional *trace* records, for each settled node, its cost and each relaxation (`from`, `to`, `road`, `edge cost`, `new cost`, `improved?`) from the real run, so the visualization cannot diverge from the algorithm. Alternatives shown per ambulance: fastest vs shortest, plus (stretch) a route avoiding the slowest road of the fastest one.
**Selection.** For every available ambulance: fastest route, ETA, distance, and the delay caused by traffic (ETA minus the same route at Clear). Pick the lowest ETA; the explanation text is generated from those numbers.
**Trips.** The emergency record gains `registeredAt`, `assignedAt`, `tripStartedAt`, `expectedCompletionAt`, `completedAt`, route distance, assumed speed and duration. A trip has two legs (base to incident, incident to hospital); the phase and position are *computed* from elapsed time, so a browser refresh loses nothing. The backend completes due trips lazily at the start of each request (and on load), saves state, and frees the ambulance. The clock is injectable, so tests use a fake clock. A *simulation speed* setting compresses wall-clock time for demos without touching Dijkstra's result.
**After assignment.** Traffic edits trigger a re-analysis of the remaining route and a clear "keep or change" explanation. Changing the assignment (reassign) needs an explicit confirmation and updates both ambulances. (Stretch inside Phase 6.)
**API additions** (existing endpoints kept): `GET /api/traffic`, `PATCH /api/roads/{id}/traffic`, `POST /api/routes/analyze` (trace + alternatives), `GET /api/trips`, `POST /api/dispatch/reassign`, `GET /api/analytics`, `POST /api/demo/reset`, `GET/PUT /api/settings` (simulation speed).
**Spider-web view.** An SVG radial layout around the source node (drawing only), driven by the backend trace: neon-green expansion, red/amber/blocked road styles, dimming of rejected paths, final route in electric blue, play / pause / step / replay.

## 7. Files

- **Modify:** `Graph`, `Dijkstra`, `DispatchManager`, `Emergency`, `StateStore`, `StaticDataLoader`, `ApiServer`, `main.cpp`, `map.json`, all frontend pages, `styles.css`, `CMakeLists.txt`, docs, tests.
- **New (backend):** traffic model, trip engine, trace structures, analytics, optional `lab/` module. **New (data):** `traffic.json`, `demo_scenario.json`. **New (frontend):** spider-web view, traffic panel, analytics and DSA Lab pages. **New (scripts/docs):** `scripts/setup.ps1`, viva guide, demo script, course-topic coverage matrix, data-verification report.
- **Moved (Phase 2):** into `backend/include`, `backend/src`, `docs/{setup,architecture,algorithms,testing,presentation}`, with root and backend `CMakeLists.txt`.

## 8. Real vs simulated

Simulated and always labelled so: ambulances and their positions, traffic conditions, travel times/ETAs, trips. Never claimed: live GPS of ambulances, live traffic, real fleets, hospital capacity, medical triage. Browser location, if used, is the operator's device only.

## 9. Phases, exit criteria, and what I need from you

| Phase | Done when | You provide |
|---|---|---|
| 2 Folders | New layout builds and all suites pass; no duplicate files | `git init` + commit first |
| 3 Dataset | Real Quetta area names; loader validates; verified vs unverified clearly separated | Filled worksheet (coordinates, road distances, sources, dates) |
| 4 Backend | Traffic-aware routing, trace, trips with timestamps, new endpoints; tests green | none |
| 5 Map | Leaflet available, markers/routes/popups, offline fallback | Run `scripts/setup.ps1` once online |
| 6 Tracking | Movement, ETA, auto-completion, persistence across refresh | none |
| 7 Frontend | Redesign, spider-web, traffic panel, demo mode, Analytics, Lab | none |
| 8 Test/docs | All suites run; viva guide, demo script, coverage matrix | your run results |

Priority within this order follows your second and third briefs: traffic-aware routing, route comparison, the spider-web visualization and a reliable demo are built first; the extra Learning Lab topics are dropped unless you ask for them.

## 10. Risks

Re-organizing folders can break paths (mitigated by Git + full re-test). Verified data may not support a clean demo (mitigated by the scenario regression test and sample-data labelling). Real-library differences may appear when you build (I will fix reported errors). OSM tiles need internet (offline view is the primary demo view). Scope is large: I will deliver phase by phase and not advance while important failures remain.
