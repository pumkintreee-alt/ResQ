# Algorithms and data structures in ResQ

Everything here is hand-written C++ (no `std::priority_queue`). Files are in `backend/src/core/` unless noted.

## 1. Custom heap for emergencies (`EmergencyPriorityQueue`)
* **What:** binary min-heap in a `std::vector`. "Smallest" means "served first": higher priority first, and among equal
  priorities the earlier arrival (smaller sequence number) first, so equal priorities are FIFO (`comesBefore`).
* **How:** parent `(i-1)/2`, children `2i+1`, `2i+2`. Insert = push at the end + *heapify-up*. Extract = move last to root +
  *heapify-down*. Peek = look at index 0.
* **Complexity:** insert and extract O(log n), peek O(1), space O(n).
* **Edge cases:** empty queue returns `nullopt`; invalid priority is rejected; the sequence counter survives a restart.

## 2. Second custom heap inside Dijkstra (`VertexMinHeap`)
Same idea, entries are `(cost, vertex)`; ties are broken by the smaller vertex index so the visit order is repeatable.
O(log n) push/pop. It replaced `std::priority_queue` so the whole shortest-path code is our own.

## 3. Graph (`Graph`)
Undirected weighted graph as an **adjacency list**: `adjacency_[v]` is a vector of `Road{to, distanceKm, name, edgeId}`.
A road is stored in both end-vertices' lists and shares one `edgeId` (so traffic is stored once per road).
Space O(V+E). Why not a matrix: road networks are sparse. `addRoad` rejects unknown ids, loops, duplicates, and any
distance that is not a finite number > 0 (this is also why Dijkstra is safe).

## 4. BFS (`Graph::reachableFrom`, `isConnected`)
FIFO queue, each vertex queued once: O(V+E). Used to check that the loaded road network is connected.

## 5. Dijkstra (`findPath` in `Dijkstra.cpp`)
Keep `cost[v]` (infinity at first). Repeatedly take the unfinished vertex with the smallest cost from the heap (**visit**:
its cost is final), then **relax** each neighbour: if `cost[u] + w < cost[v]`, update `cost[v]`, remember `previous[v]`,
push `v`. Stale heap entries are skipped (*lazy deletion*). Stops when the target is visited. **O((V+E) log V)**.
Route reconstruction: walk `previous` from the target back to the source and reverse.
Negative weights break the "smallest cost is final" argument, so they are impossible here (distances > 0, multipliers >= 1).

## 6. Traffic-adjusted cost (`Traffic.h`)
Each road has a simulated level: Clear x1.0, Moderate x1.5, Heavy x2.5, Blocked = road is skipped.
`cost = distanceKm * multiplier`. ETA (minutes) = `cost / speedKmh * 60`. The speed is constant, so minimising cost
minimises time: Dijkstra finds the **fastest** route, which is not always the **shortest** one. Result fields:
`distanceKm` (physical length of the chosen route) and `costKm` (traffic-adjusted).
Presets (`clear`, `moderate`, `heavy`, `rush_hour`) are fixed rules (rush hour = road number mod 4), so a demo can be repeated.

## 7. Dijkstra trace
`findPath(..., DijkstraTrace*)` records events in the exact order they happen: `start`, `visit`, `examine` (a road is
looked at), `relax` (cheaper cost found), `reject` (not cheaper), `blocked`, `finish` (cost null = unreachable).
The browser replays this list; it never runs Dijkstra itself. `frontend/js/traceplayer.js` (`stateAt`) only rebuilds
"what was known after n events".

## 8. Ambulance selection (`DispatchManager::recommend`)
For every **available** ambulance: run Dijkstra with traffic from its base to the pickup. Busy ambulances are excluded
(`BUSY`); no route at all = `UNREACHABLE`; reachable only through blocked roads = `BLOCKED_BY_TRAFFIC`.
Sort the rest by 1) lowest ETA, 2) shortest route distance, 3) lowest ambulance id (values rounded to 1e-6 so floating-point
noise counts as a tie). The first one wins. The server also reports the other candidates, which ambulance is physically
closest, whether traffic changed the winner, which tie-break rule decided, and a text explanation. A second Dijkstra run
without traffic gives the "physically closest" comparison. Cost: one or two Dijkstra runs per available ambulance.

## 9. Dispatch and trip lifecycle
`Pending -> Assigned` (confirm: server recomputes the route, heap `extractNext`, ambulance Busy, `dispatchedAt` and ETA stored)
`-> En Route` (needs a hospital; `tripStartedAt`) `-> Completed` (ambulance released).
Simulated time: `elapsedSimMinutes = realSeconds * timeScale / 60`. Total trip = ambulance ETA + hospital ETA (both fixed
when planned). Phase is `ToIncident` then `ToHospital`. Before every API request the server calls `advanceTrips()` and
completes finished trips, then saves. A dispatcher may also press "Complete now". The clock can be replaced in tests.

## 10. Persistence
`state/state.json` (schema version 2) holds emergencies (with times and ETAs), traffic of non-Clear roads and the
simulation speed. Saving writes `.tmp`, keeps `.bak`, then renames. Version-1 files still load. A corrupt or inconsistent
file is moved to `.corrupt` and the server starts empty. `importState` validates everything first and changes nothing on error.
Ambulance status is *derived* from the emergencies, so it can never disagree with them.

## 11. The ambulance journey (simulation clock + position)
**One clock.** `DispatchManager` keeps a *simulation clock* in simulated minutes. While running it grows by
`real seconds x timeScale / 60`; while paused it does not grow. Before the speed or the paused state changes, the time that has
passed is folded in (`syncClock`), so earlier progress is always counted with the old speed: **changing the speed or pausing can never
make the ambulance jump**. The real clock has millisecond resolution so the movement is smooth. Reset sets the clock to 0 and un-pauses.
**Trip time.** When a trip starts, `tripStartSimMinutes` is stored. Elapsed trip time = `simulationMinutes() - tripStartSimMinutes`.
Trip = ambulance ETA + 0.5 min pickup stop + hospital ETA (all simulated minutes).
**Position.** When a route is planned, the minutes needed for each road are stored (`ambulanceLegMinutes`, `hospitalLegMinutes`,
slower through heavy traffic). `positionOnLeg` walks along the roads of the route subtracting each road's minutes until the elapsed time
runs out: the ambulance is on road *i* at `fraction` of it. Phases: `ToIncident` (stage 1, Dijkstra route base -> emergency),
`AtIncident` (patient picked up), `ToHospital` (stage 2, Dijkstra route emergency -> hospital), `Completed`.
Complexity: O(number of roads on the route) per query.
**Frontend.** The browser does not move the ambulance by itself. It asks `GET /api/simulation` about 3 times a second and puts the
marker at the position the server returns; a 0.35 s CSS transition only smooths the step between two answers. When the server says
"paused" the answers stop changing, so the marker stops. Stage 2 automatically shows the emergency-to-hospital Dijkstra search; the
stage 1 route stays visible as a faint dashed line.
**Saved state.** `simMinutes`, `paused`, `savedAtMillis`, each trip's `tripStartSimMinutes` and road minutes are saved. After a restart a
running clock catches up for the time the server was off (like a real clock); a paused clock does not.
