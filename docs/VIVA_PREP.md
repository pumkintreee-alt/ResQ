# Viva preparation (ResQ)

Short answers a 3rd-semester student can give. Pair each with the code named in brackets.

**1. What is the project?** A simulation of ambulance dispatch for selected places in Quetta. Emergencies are queued by priority,
the best ambulance is chosen with Dijkstra on a road graph with simulated traffic. It is not a real emergency service.

**2. Which data structures did you implement yourself?** A binary min-heap for emergencies, a second small min-heap inside
Dijkstra, a weighted graph as an adjacency list, and BFS with `std::queue`. (`EmergencyPriorityQueue`, `VertexMinHeap`, `Graph`)

**3. How does the heap work? Complexity?** An array where the parent of `i` is `(i-1)/2`. Insert at the end and swap up while
smaller than the parent; extract by moving the last item to the root and swapping down. Insert/extract O(log n), peek O(1).

**4. How are equal priorities handled?** `comesBefore` compares priority, then the arrival (sequence) number, so earlier
arrivals win: first-in-first-out among equals.

**5. Why an adjacency list and not a matrix?** Roads are sparse; a list needs O(V+E) memory, a matrix O(V^2).

**6. Explain Dijkstra.** Keep the best known cost to every vertex. Take the cheapest unfinished vertex (it is now final) and
try to improve its neighbours (relaxation). Repeat until the target is taken. O((V+E) log V) with a heap.

**7. Why can't Dijkstra have negative weights?** It assumes the cheapest unfinished vertex can not be improved later. A negative
road could improve it afterwards. Our distances are > 0 and traffic multipliers are >= 1.

**8. How is the route rebuilt?** Every relaxation stores `previous[v]`. Walk back from the target to the source and reverse.

**9. What is lazy deletion?** The heap can not lower an existing entry, so we push a new cheaper one and skip the old, costlier one
when it comes out (`finished[v]` or cost larger than `cost[v]`).

**10. How does traffic change the result?** Each road gets a multiplier (Clear 1, Moderate 1.5, Heavy 2.5) or is Blocked (skipped).
Dijkstra minimises `distance x multiplier`, so it finds the fastest route, which may be longer in kilometres.

**11. How is the ambulance chosen?** Lowest traffic-adjusted ETA; tie: shorter route; tie: lowest ambulance id. Busy and
unreachable/blocked ambulances are excluded. (`DispatchManager::recommend`)

**12. Why is a closer ambulance sometimes not chosen?** Its route crosses heavy traffic, so its ETA is larger. The server says so
in the explanation (`trafficChangedWinner`, `closestByDistanceId`).

**13. What is the Dijkstra trace and who makes it?** The C++ `findPath` records every step (start, visit, examine, relax, reject,
blocked, finish). The browser only replays that list. JavaScript never computes a route.

**14. What happens if every route is blocked?** The ambulance is excluded as `BLOCKED_BY_TRAFFIC`; if nobody remains the
server answers "no ambulance can reach", and confirming a blocked ambulance is refused with HTTP 409.

**15. What does BFS do here?** `reachableFrom` / `isConnected`: checks that the road network is connected (O(V+E)).

**16. Explain the trip lifecycle.** Pending, Assigned (ambulance confirmed), En Route (hospital chosen, trip started), Completed.
Trip length = ambulance ETA + hospital ETA in simulated minutes; `timeScale` makes it faster than real time. The server completes
trips automatically when the time is over and frees the ambulance.

**17. How is state saved safely?** Write a temporary file, keep a backup, rename over the real file. Corrupt files are moved aside.
Ambulance status is derived from emergencies, so the two can not disagree.

**18. Why can't hospitals be pickup areas?** They are destinations, bases are starting points. The server rejects them
(`INVALID_PICKUP_LOCATION`).

**19. What is not real?** Road distances (placeholders), traffic (chosen on screen), ambulances, ETAs (assumed 30 km/h), priorities
(not triage). No GPS, no live data.

**20. How did you test it?** Unit tests (heap, graph, BFS, Dijkstra, traffic, trace, selection, tie-breaks, lifecycle with a fake
clock, persistence), HTTP integration tests, frontend unit tests, and a browser end-to-end test. See `docs/testing/PHASE3_TEST_RESULTS.md`.

**Be ready to draw:** a 7-element heap array, one Dijkstra table (cost/previous) on the small diamond graph from
`tests/unit/test_traffic.cpp` (S-M-T vs S-X-T) before and after Heavy traffic.


## Journey animation (extra questions)
**21. How does the ambulance move along the route?** The server stores how many minutes each road of the route takes. Given the elapsed
simulated time it walks along the roads, subtracting each road's minutes, and returns "on road i at fraction f". The browser only draws
the marker at that point between the two nodes (`positionOnLeg`, `markerPoint`).

**22. How is the movement tied to the simulation clock?** There is one clock in C++ (`simulationMinutes()`). Position, progress, ETA left
and automatic completion are all calculated from it. The browser has no animation timer of its own for movement: it asks the server where
the ambulance is, a few times a second.

**23. What happens when you pause, resume or change the speed?** Before any change the clock folds in the time already passed
(`syncClock`). Paused: the clock adds nothing, so the position does not change. Resume: it continues from the same value. New speed:
only the time after the change uses the new speed, so there is no jump.

**24. Which Dijkstra runs are used?** Stage 1 uses the route base -> emergency chosen at dispatch, stage 2 the route emergency -> hospital
chosen when the hospital is selected. Both come from the same `findPath`. The diagram shows the exploration for the current stage and
switches to stage 2 automatically.

**25. Why a 0.5 minute pickup stop?** So the state "Emergency reached - patient picked up" exists as a visible moment instead of
flashing past. It is the constant `kPickupDwellMinutes`.

**26. Why are the two Dijkstra searches shown in different colours?** They are two separate runs of the same `findPath`: stage 1 (base to emergency)
is green/blue, stage 2 (emergency to hospital) is violet/pink, so the dispatcher can tell which search is on screen. The colour theme is chosen from
the stage (`stageTheme` in `web.js`); the data (visits, relaxations, routes) still comes from the C++ trace.

**27. When is the second search calculated?** The route emergency to hospital is calculated by the server when the hospital is selected
(`selectHospital`, stored with its road minutes). The diagram shows its search right away, again when the ambulance reaches the emergency, and the
ambulance then drives exactly that stored route.
