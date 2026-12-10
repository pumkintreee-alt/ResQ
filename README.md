# ResQ: Quetta Emergency Response & Ambulance Dispatch Simulation

CS-250 Data Structures and Algorithms semester project. **Educational simulation, not a real emergency service.**
There is no GPS, no live traffic, no real fleet and no hospital integration. Traffic levels, ambulances, ETAs and
the road network are **simulated** (`data/map.json` uses real Quetta place names with approximate coordinates; its road connections and distances are simulated, see the data note inside the file).

## What it does

A dispatcher registers an emergency at a pickup area, the **custom heap** puts it in priority order, the C++ server runs
**Dijkstra with simulated traffic** for every available ambulance, picks the one with the **lowest traffic-adjusted ETA**
(tie-breaks: shorter route, then lowest ambulance id) and explains why. The browser shows the real Dijkstra search as an
animated "spider web". A confirmed dispatch becomes a simulated trip that completes by itself when its simulated time is up.

* **C++17 backend** (`backend/`): custom binary min-heap (emergencies), second custom heap inside Dijkstra, weighted
  graph (adjacency list), BFS, Dijkstra with traffic, route reconstruction and a recorded step trace, dispatch rules,
  trip lifecycle, REST API (cpp-httplib + nlohmann/json), JSON persistence.
* **Browser frontend** (`frontend/`): vanilla HTML/CSS/JS. It only *displays* what C++ decided. It works offline
  (no map tiles needed: the web is drawn as SVG).

## Quick start (Windows 11, VS Code, MSYS2 UCRT64, CMake, Ninja)

Run in PowerShell from the project root (the folder containing `CMakeLists.txt`). `third_party/` already holds
`httplib.h` and `nlohmann/json.hpp`.

```powershell
# if you built an older version before, start clean:
Remove-Item -Recurse -Force build -ErrorAction SilentlyContinue

cmake -S . -B build -G Ninja
cmake --build build

.\build\resq_tests.exe              # DSA + dispatch unit tests
.\build\resq_api_tests.exe          # HTTP API integration tests
.\build\resq_api_traffic_tests.exe  # traffic, trace, trip, persistence API tests
.\build\resq_report.exe             # readable input / expected / actual table
node --test tests/frontend/unit.test.mjs   # frontend unit tests

.\build\resq_server.exe             # then open http://127.0.0.1:8080/
```

Without CMake: see `docs/setup/BUILD_WINDOWS.md` section 6.

## Demonstrating the spider-web and the ambulance journey (3 minutes)

1. Start the server, open http://127.0.0.1:8080/ and go to **Settings / About**: set *Simulated trip speed* (10x is fine).
2. **New Emergency**: choose *Hazara Town*, any description, priority High. (Hospitals and ambulance bases are
   not offered: they are destinations / starting points, never pickup areas.)
3. **Live Dispatch** (opens on the *Dijkstra web*): press **Play**, **Pause**, **Step**, **Back**, **Replay**.
   **Stage 1 (ambulance to emergency): green** = Dijkstra exploring (numbers at nodes are the current best cost), **blue** = the final route.
   **Stage 2 (emergency to hospital): violet** exploring and a **pink** route. Amber/red = moderate/heavy traffic, red dashed with a cross = blocked road,
   grey = unexplored. A chip under the picture says which stage is on screen and the legend follows it. The text under the picture says what the
   algorithm just did (visit, examine, relax, reject, blocked).
4. **Make traffic change the decision**: click the road *N14 - N15* (Choori Galli to Satellite Town) in the web, press **Heavy**. The server recalculates
   (AMB-04 is physically closest, but AMB-03 now wins) and the web replays the new search. The blue box explains why.
   Try **Blocked**, the **Rush hour** preset, **Recalculate dispatch**, **Reset traffic**, **Reset demo...**.
5. **Assign**, pick a hospital, **Start trip**. A white ambulance marker (amber ring, red cross) now drives from its base along the
   Dijkstra route to the emergency (status *En route to emergency*), stops for the pickup (*Emergency reached - patient picked up*),
   then the diagram switches to the emergency-to-hospital Dijkstra search and the same marker continues (*En route to hospital*) until
   *Patient delivered - journey completed*. The ambulance is Available again. The marker is also shown in the **Diagram** view.
   The moment you **choose the hospital**, the diagram already shows the second search (emergency to hospital) in violet/pink; when you start the
   trip it returns to stage 1, and when the ambulance reaches the emergency it switches to stage 2 by itself and the same marker keeps driving.
   At each arrival (emergency, then hospital) the marker gets a **green ring** and a label (*patient picked up*, *delivered*).
6. Use **Pause simulation / Resume** and the **speed** list in the journey bar above the diagram. Pausing stops the ambulance at once,
   resuming continues from the same spot, and a higher speed makes it move faster without jumping. **Reset demo...** clears everything.

## Folders

| Folder | Contents |
|---|---|
| `backend/include/resq`, `backend/src` | `core/` (heap, graph, Dijkstra, traffic), `domain/`, `services/DispatchManager`, `persistence/`, `api/`, `app/` |
| `frontend/` | `index.html`, `css/`, `js/` (`web.js` spider-web, `traceplayer.js` replay logic, `pages/`) |
| `data/` | `map.json`, `hospitals.json`, `ambulances.json` (road data is PLACEHOLDER) |
| `tests/` | `unit/`, `integration/`, `frontend/`, `e2e/`, `report/`, `tools/` |
| `docs/` | `algorithms/`, `architecture/`, `setup/`, `testing/`, `VIVA_PREP.md` |
| `state/` | Saved state at run time (created by the server) |
| `third_party/` | cpp-httplib and nlohmann/json (unchanged) |

## Read next

* `docs/algorithms/README.md` how the heap, graph, BFS, Dijkstra, traffic cost, selection and lifecycle work
* `docs/VIVA_PREP.md` likely instructor questions with answers
* `docs/architecture/API.md` every endpoint
* `docs/testing/PHASE3_TEST_RESULTS.md` what was actually run, and what was not
* `docs/setup/data-verification.md` why the road data is placeholder and how to replace it

## Honest limitations

* Road connections and distances are **simulated** (not measured routes). The coordinates are approximate and are only used by the
  schematic layout; the real OpenStreetMap view was removed from Live Dispatch (it can be restored later).
* Traffic is simulated and chosen by the dispatcher or a preset. ETAs use an assumed 30 km/h.
* Priorities are demonstration labels, not medical triage.
