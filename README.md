# ResQ: Quetta Emergency Response & Ambulance Dispatch Simulation

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=for-the-badge&logo=c%2B%2B&logoColor=white)
![CMake](https://img.shields.io/badge/CMake-Build-064F8C?style=for-the-badge&logo=cmake&logoColor=white)
![Platform](https://img.shields.io/badge/Platform-Windows-0078D4?style=for-the-badge&logo=windows&logoColor=white)
![Tests](https://img.shields.io/badge/Tests-38%20Frontend%20Passing-2ea44f?style=for-the-badge)
![Project](https://img.shields.io/badge/Project-Educational%20Simulation-6f42c1?style=for-the-badge)

CS-250 Data Structures and Algorithms semester project. **Educational simulation, not a real emergency service.**



There is no GPS, no live traffic, no real fleet and no hospital integration. The road network displayed in Live Dispatch is derived from OpenStreetMap data. Traffic levels, ambulances, ambulance movement and ETAs are **simulated**. `data/map.json` contains Quetta locations with approximate coordinates; location anchors are not independently field-verified.



## What it does



A dispatcher registers an emergency at a pickup area. The **custom heap** puts it in priority order. The C++ server runs **Dijkstra with simulated traffic** for every available ambulance, selects the one with the **lowest traffic-adjusted ETA** (tie-breaks: shorter route, then lowest ambulance ID) and explains why.



The browser visualizes the Dijkstra search as an animated "spider web" over the road network. A confirmed dispatch becomes a simulated trip that completes automatically when its simulated time is up.



* **C++17 backend** (`backend/`): custom binary min-heap for emergency priority, a second custom heap inside Dijkstra, weighted graph using an adjacency list, BFS, Dijkstra with traffic, route reconstruction and recorded step trace, dispatch rules, trip lifecycle, REST API using cpp-httplib and nlohmann/json, and JSON persistence.

* **Browser frontend** (`frontend/`): vanilla HTML/CSS/JS. It displays the decisions made by the C++ backend. Live Dispatch renders the OpenStreetMap-derived road network and visualizes Dijkstra exploration and selected routes. Traffic, ambulance movement and trip progress are simulated.



## Quick start (Windows 11, VS Code, MSYS2 UCRT64, CMake, Ninja)

## Screenshots

### Dashboard
![ResQ Dashboard](docs/images/dashboard.png)

### Live Dispatch Map
![Live Dispatch Map](docs/images/live-dispatch-map.png)

### Dijkstra Algorithm Visualization
![Dijkstra Exploration](docs/images/dijkstra-exploration.png)

### Traffic-Aware Route Comparison
![Route Comparison](docs/images/route-comparison.png)

### Active Ambulance Journey
![Active Journey](docs/images/active-journey.png)

### Ambulance Fleet
![Ambulance Fleet](docs/images/ambulance-fleet.png)

### Hospitals
![Hospitals](docs/images/hospitals.png)

Run in PowerShell from the project root (the folder containing `CMakeLists.txt`). `third_party/` already holds `httplib.h` and `nlohmann/json.hpp`.



```powershell

# If you built an older version before, start clean:

Remove-Item -Recurse -Force build -ErrorAction SilentlyContinue



cmake -S . -B build -G Ninja

cmake --build build



.\\build\\resq_tests.exe              # DSA + dispatch unit tests

.\\build\\resq_api_tests.exe          # HTTP API integration tests

.\\build\\resq_api_traffic_tests.exe  # traffic, trace, trip, persistence API tests

.\\build\\resq_report.exe             # readable input / expected / actual table



node --test tests/frontend/unit.test.mjs   # frontend unit tests



.\\build\\resq_server.exe             # Then open http://127.0.0.1:8080/

```



Without CMake: see `docs/setup/BUILD_WINDOWS.md`, section 6.



## Demonstrating the spider-web and the ambulance journey (3 minutes)



1. Start the server, open `http://127.0.0.1:8080/` and go to **Settings / About**. Set *Simulated trip speed* (10x is fine).



2. **New Emergency:** choose *Hazara Town*, enter any description and select High priority. Hospitals and ambulance bases are not offered as pickup areas because they are destinations and starting points, respectively.



3. **Live Dispatch:** open the Dijkstra web and press **Play**, **Pause**, **Step**, **Back** and **Replay**.

   - **Stage 1 (ambulance to emergency):** green = Dijkstra exploring (numbers at nodes are the current best cost); blue = final route.

   - **Stage 2 (emergency to hospital):** violet = exploring; pink = final route.

   - Amber/red = moderate/heavy traffic; red dashed with a cross = blocked road; grey = unexplored.

   - A chip under the picture identifies the current stage, and the legend follows it.

   - The text under the picture explains what the algorithm just did (visit, examine, relax, reject or blocked).



4. **Make traffic change the decision:** click the road *N14 - N15* (Choori Galli to Satellite Town) in the web and press **Heavy**. The server recalculates the recommendation (AMB-04 is physically closest, but AMB-03 now wins) and the web replays the new search. The blue box explains why. Try **Blocked**, the **Rush hour** preset, **Recalculate dispatch**, **Reset traffic** and **Reset demo...**.



5. **Assign, pick a hospital and start the trip.**

   - The white ambulance marker (amber ring, red cross) drives from its base along the Dijkstra route to the emergency (*En route to emergency*).

   - It stops for the pickup (*Emergency reached - patient picked up*).

   - The diagram switches to the emergency-to-hospital Dijkstra search, and the same marker continues (*En route to hospital*).

   - The trip finishes at the hospital (*Patient delivered - journey completed*), and the ambulance becomes Available again.

   - The marker is also shown in the **Diagram** view.

   - When you choose the hospital, the diagram already shows the second search (emergency to hospital) in violet/pink. When you start the trip, it returns to stage 1; when the ambulance reaches the emergency, it switches to stage 2 automatically.

   - At each arrival (emergency, then hospital), the marker gets a green ring and a label (*patient picked up*, *delivered*).



6. Use **Pause simulation / Resume** and the **speed** list in the journey bar above the diagram. Pausing stops the ambulance immediately; resuming continues from the same position. A higher speed makes it move faster without jumping. **Reset demo...** clears the simulation.



## Folders



| Folder | Contents |

|---|---|

| `backend/include/resq`, `backend/src` | `core/` (heap, graph, Dijkstra, traffic), `domain/`, `services/DispatchManager`, `persistence/`, `api/` and `app/` |

| `frontend/` | `index.html`, `css/` and `js/` (including `web.js`, `traceplayer.js` and page modules) |

| `data/` | `map.json`, `hospitals.json`, `ambulances.json`, OpenStreetMap-derived road-network data files and traffic research data |

| `tests/` | `unit/`, `integration/`, `frontend/`, `e2e/`, `report/` and `tools/` |

| `docs/` | `algorithms/`, `architecture/`, `setup/`, `testing/`, `images/` and `VIVA_PREP.md` |

| `state/` | Saved state at runtime (created by the server) |

| `third_party/` | cpp-httplib and nlohmann/json |



## Read next



* `docs/algorithms/README.md` Ã¢â‚¬â€ how the heap, graph, BFS, Dijkstra, traffic cost, selection and lifecycle work.

* `docs/VIVA_PREP.md` Ã¢â‚¬â€ likely instructor questions with answers.

* `docs/architecture/API.md` Ã¢â‚¬â€ every API endpoint.

* `docs/testing/PHASE3_TEST_RESULTS.md` Ã¢â‚¬â€ what was actually run and what was not.

* `docs/setup/data-verification.md` Ã¢â‚¬â€ road-network and location-data notes and verification limitations.



## Honest limitations



* The road network is derived from OpenStreetMap data and rendered locally in the application. It is not a live map service. Location anchors use approximate coordinates and are not independently field-verified.

* Traffic conditions are simulated and can be changed by the dispatcher or through presets. ETAs use an assumed average speed of 30 km/h.

* Ambulances are simulated. Their positions, availability and movement do not represent real vehicles or GPS tracking.

* Hospitals are included as simulated destinations. The application does not connect to hospital systems or track live bed capacity.

* Emergency priorities are demonstration labels, not medical triage.

* ResQ is an educational DSA simulation and must not be used to request or coordinate real emergency assistance.


## Documentation

- [System Architecture](docs/architecture/RESQ_ARCHITECTURE.md)
- [Project Structure](docs/architecture/PROJECT_STRUCTURE.md)
- [API Reference](docs/architecture/API.md)
- [DSA Algorithms](docs/algorithms/README.md)
- [DSA Visual Diagrams](docs/algorithms/DSA_DIAGRAMS.md)
- [DSA Testing Report](docs/testing/DSA_TEST_REPORT.md)
- [Frontend Testing Report](docs/testing/FRONTEND_TEST_REPORT.md)
- [Build Instructions](docs/setup/BUILD_WINDOWS.md)
- [Viva Preparation](docs/VIVA_PREP.md)
- [Project Roadmap](docs/ROADMAP.md)

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for project guidelines.
