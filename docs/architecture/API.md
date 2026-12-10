# ResQ HTTP API

Base URL: `http://127.0.0.1:8080` (this computer only). All API bodies are JSON (`Content-Type: application/json`).
This is an **educational simulation**; ETAs are simulated estimates from road distance and an assumed average speed.

> **About the examples.** The numbers (distances, routes, ETAs, queue order) were produced by running the real
> `DispatchManager` on the shipped placeholder data (`data/*.json`). The JSON envelopes follow exactly what
> `backend/src/api/ApiServer.cpp` builds, but the examples were **not captured from a running HTTP server**
> (the libraries needed to build it were not available where this was written). Location names are abridged with `…`.
> The placeholder distances are NOT real road distances.

## How endpoints connect to the DSA classes

| Endpoint | Calls | Data structure / algorithm used |
|---|---|---|
| `POST /api/emergencies` | `DispatchManager::registerEmergency` | `EmergencyPriorityQueue::insert` (custom heap, heapify-up, O(log n)); `Graph::hasVertex` (location check) |
| `GET /api/emergencies/next`, `GET /api/dashboard` | `nextEmergency` | `EmergencyPriorityQueue::peek` (O(1)) |
| `GET /api/emergencies` (queue positions) | `waitingQueue` | `EmergencyPriorityQueue::snapshotInOrder` (copy + repeated extract) |
| `POST /api/dispatch/recommend` | `recommend` | `shortestPath` (**Dijkstra**) once per available ambulance; busy ones skipped; unreachable ones excluded; minimum distance wins (ties: lowest id) |
| `POST /api/dispatch/confirm` | `confirmAssignment` | re-validation + `shortestPath` again + `EmergencyPriorityQueue::extractNext` (heapify-down, O(log n)) |
| `GET /api/hospitals?emergencyId=` | `hospitalOptions` | `shortestPath` (Dijkstra) once per hospital |
| `PUT /api/emergencies/{id}/hospital` | `selectHospital` | `shortestPath` + route reconstruction |
| `PATCH /api/emergencies/{id}/status` | `updateStatus` | state-transition rules; releases the ambulance on Completed |
| `GET /api/routes?from=&to=` | `findRoute` | `shortestPath` over the adjacency-list `Graph` |
| `GET /api/map`, `/api/ambulances`, `/api/hospitals` | read access | `Graph`, ambulance and hospital records |

The HTTP layer validates input, calls these methods, saves the state, and formats JSON. It never computes a route.

## Errors

Every error has this shape:
```json
{ "error": { "code": "AMBULANCE_BUSY", "message": "Ambulance 'AMB-04' is busy and cannot be assigned." } }
```

| Status | Meaning | Codes |
|---|---|---|
| 400 | Malformed or invalid input | `MALFORMED_JSON`, `INVALID_FIELD`, `INVALID_PRIORITY`, `INVALID_STATUS`, `UNKNOWN_LOCATION` |
| 404 | A referenced record or endpoint does not exist | `EMERGENCY_NOT_FOUND`, `AMBULANCE_NOT_FOUND`, `HOSPITAL_NOT_FOUND`, `NOT_FOUND` |
| 409 | Valid request that conflicts with the current state | `INVALID_STATE`, `INVALID_TRANSITION`, `NOT_NEXT_IN_QUEUE`, `NO_PENDING_EMERGENCY`, `AMBULANCE_BUSY`, `AMBULANCE_UNREACHABLE`, `HOSPITAL_UNREACHABLE`, `HOSPITAL_REQUIRED` |
| 413 | Request body larger than 16 KiB | `PAYLOAD_TOO_LARGE` |
| 500 | Internal problem (details only on the server console) | `INTERNAL_ERROR`, `PERSISTENCE_FAILED` |

Input rules: bodies must be JSON objects; ids are text of 1 to 64 characters; `priority` is `High`, `Medium` or `Low`
(any letter case); `description` is 1 to 200 characters after trimming; `status` accepts `EnRoute`, `En Route`,
`en_route`, ... (letter case, spaces, `_` and `-` are ignored). Unknown extra fields are ignored.

---

## GET /api/health
`200` `{"status":"ok","simulation":true}`

## GET /api/dashboard
`200`
```json
{
  "simulation": true,
  "notice": "Educational simulation only. Not a real emergency service. Priorities are demonstration labels, not medical triage.",
  "assumedAverageSpeedKmh": 30.0,
  "limits": { "descriptionMaxLength": 200 },
  "dataStatus": { "allVerified": false, "note": "PLACEHOLDER DATA. ..." },
  "counts": { "pending": 3, "assigned": 0, "enRoute": 0, "completed": 0, "totalEmergencies": 3,
              "ambulancesAvailable": 5, "ambulancesBusy": 0, "hospitals": 5, "locations": 17, "roads": 20 },
  "nextEmergency": { "id": "EM-0001", "priority": "High", "status": "Pending", "queuePosition": 1, "...": "..." }
}
```
`nextEmergency` is `null` when nothing is waiting.

## GET /api/map
`200` `{"allVerified":false,"dataNote":"...","locations":[{"id":"N01","name":"...","type":"Hospital","latitude":null,"longitude":null,"verified":false}, ...],"roads":[{"from":"N09","to":"N10","distanceKm":1.0,"roadName":"Placeholder road","source":"PLACEHOLDER - not measured","dateChecked":null,"verified":false}, ...]}`

## GET /api/ambulances
`200`
```json
{ "ambulances": [
  { "id": "AMB-01", "name": "Simulated ambulance 01", "baseLocationId": "N06",
    "baseLocationName": "Ambulance base A (near Civil Hospital)", "status": "Available", "currentEmergencyId": null }
] }
```

## GET /api/hospitals
`200` `{"hospitals":[{"id":"H01","name":"Sandeman Provincial (Civil) Hospital","locationId":"N01","locationName":"..."}, ...]}`

### GET /api/hospitals?emergencyId=EM-0001
Adds the Dijkstra road distance from the emergency to every hospital (nearest first, unreachable last). It makes no claim about hospital capacity or suitability.
```json
{ "hospitals": [
  { "id": "H03", "name": "Fatima Jinnah Institute of Chest Diseases", "locationId": "N03", "locationName": "...",
    "reachable": true, "distanceKm": 2.8, "estimatedMinutes": 5.6,
    "route": [ {"id":"N14","name":"Placeholder junction 5"}, {"id":"N15","name":"…"}, {"id":"N03","name":"…"} ] },
  { "id": "H02", "reachable": true, "distanceKm": 3.1, "estimatedMinutes": 6.2, "...": "..." }
], "estimateNote": "Simulated estimate from road distance and an assumed average speed. No live traffic." }
```
Errors: `404 EMERGENCY_NOT_FOUND`.

## GET /api/emergencies[?status=Pending]
`200` `{"count":3,"emergencies":[ <emergency>, ... ]}` in arrival order. An invalid `status` gives `400 INVALID_STATUS`.

An **emergency** object:
```json
{ "id": "EM-0001", "sequence": 1, "locationId": "N14", "locationName": "Placeholder junction 5",
  "description": "Simulated road accident", "priority": "High", "status": "Pending", "queuePosition": 1,
  "assignedAmbulanceId": null, "ambulanceRoute": null,
  "hospitalId": null, "hospitalName": null, "hospitalRoute": null }
```
`queuePosition` is `null` unless the status is `Pending`. A route object is
`{"distanceKm":0.7,"estimatedMinutes":1.4,"locations":[{"id":"...","name":"..."}, ...]}`.

## POST /api/emergencies
Request:
```json
{ "locationId": "N14", "description": "Simulated road accident", "priority": "High" }
```
`201 Created` (header `Location: /api/emergencies/EM-0001`) with the emergency object above.
Errors: `400 MALFORMED_JSON` (empty body, bad JSON, not an object), `400 INVALID_FIELD` (missing/wrong type, empty or
too-long description), `400 INVALID_PRIORITY`, `400 UNKNOWN_LOCATION`, `413 PAYLOAD_TOO_LARGE`.

Queue order after registering `EM-0001` (High), `EM-0002` (Low), `EM-0003` (Medium): **EM-0001, EM-0003, EM-0002**.

## GET /api/emergencies/next
`200` `{"emergency": <emergency>|null, "queueLength": 3, "message": "Highest-priority waiting emergency (equal priority: oldest first)."}`

## GET /api/emergencies/{id}
`200` emergency object, or `404 EMERGENCY_NOT_FOUND`.

## POST /api/dispatch/recommend
Advice only: **changes nothing**. Request (the field is optional; empty body or `{}` means "the next emergency"):
```json
{ "emergencyId": "EM-0001" }
```
`200` (values from the real run on placeholder data):
```json
{
  "emergencyId": "EM-0001",
  "incidentLocation": { "id": "N14", "name": "Placeholder junction 5" },
  "recommendationFound": true,
  "recommended": { "ambulanceId": "AMB-04", "baseLocationId": "N08",
                   "baseLocationName": "Ambulance base C (Sarwar Road, near CMH)",
                   "distanceKm": 0.7, "estimatedMinutes": 1.4,
                   "route": [ {"id":"N08","name":"…"}, {"id":"N14","name":"Placeholder junction 5"} ] },
  "candidates": [
    { "ambulanceId": "AMB-04", "distanceKm": 0.7, "estimatedMinutes": 1.4, "...": "..." },
    { "ambulanceId": "AMB-05", "distanceKm": 0.7, "estimatedMinutes": 1.4, "...": "..." },
    { "ambulanceId": "AMB-03", "distanceKm": 2.9, "estimatedMinutes": 5.8, "...": "..." },
    { "ambulanceId": "AMB-01", "distanceKm": 5.1, "estimatedMinutes": 10.2, "...": "..." },
    { "ambulanceId": "AMB-02", "distanceKm": 5.1, "estimatedMinutes": 10.2, "...": "..." } ],
  "excluded": [],
  "message": "Ambulance AMB-04 has the shortest road route.",
  "estimateNote": "Simulated estimate from road distance and an assumed average speed. No live traffic."
}
```
Equal distances (AMB-04 / AMB-05) are ordered by ambulance id. Busy ambulances appear in `excluded` with reason `BUSY`;
ambulances with no road route appear with `UNREACHABLE`. **If nobody can be recommended the answer is still `200`**
with `"recommendationFound": false`, `"recommended": null` and an explanatory `message`
(for example "No ambulance is available: all ambulances are busy.").
Errors: `404 EMERGENCY_NOT_FOUND`, `409 NOT_NEXT_IN_QUEUE` (only the head of the queue can be processed),
`409 INVALID_STATE` (not Pending), `409 NO_PENDING_EMERGENCY` (queue empty and no id given), `400 INVALID_FIELD`, `400 MALFORMED_JSON`.

## POST /api/dispatch/confirm
The dispatcher's explicit confirmation. The server recomputes the route; it never trusts the client.
```json
{ "emergencyId": "EM-0001", "ambulanceId": "AMB-04" }
```
`200`:
```json
{ "message": "Ambulance AMB-04 assigned to EM-0001.",
  "emergency": { "id": "EM-0001", "status": "Assigned", "queuePosition": null, "assignedAmbulanceId": "AMB-04",
                 "ambulanceRoute": { "distanceKm": 0.7, "estimatedMinutes": 1.4, "locations": [ "…" ] }, "...": "..." },
  "ambulance": { "id": "AMB-04", "status": "Busy", "currentEmergencyId": "EM-0001", "...": "..." } }
```
Errors: `404 EMERGENCY_NOT_FOUND` / `AMBULANCE_NOT_FOUND`; `409 INVALID_STATE` (already assigned: no duplicate assignment),
`409 NOT_NEXT_IN_QUEUE`, `409 AMBULANCE_BUSY`, `409 AMBULANCE_UNREACHABLE`; `400` for malformed JSON / missing fields.
After this call the next recommendation (for `EM-0003`) excludes `AMB-04` as `BUSY` and recommends `AMB-01` at 3.9 km
(`AMB-01` and `AMB-02` tie; the lower id wins).

## PUT /api/emergencies/{id}/hospital
Choose the destination (emergency must be `Assigned`; may be changed until the trip starts).
```json
{ "hospitalId": "H03" }
```
`200` `{"emergency": {..., "hospitalId":"H03","hospitalName":"...","hospitalRoute":{"distanceKm":2.8,"estimatedMinutes":5.6,"locations":[...]}}}`.
Errors: `404` emergency/hospital not found, `409 INVALID_STATE`, `409 HOSPITAL_UNREACHABLE`, `400`.

## PATCH /api/emergencies/{id}/status
```json
{ "status": "EnRoute" }
```
Allowed: `Assigned -> EnRoute` (needs a hospital: otherwise `409 HOSPITAL_REQUIRED`) and `EnRoute -> Completed`
(the ambulance becomes Available again). `Pending` emergencies can only be assigned through `/api/dispatch/confirm`.
Everything else (skipping, going back, repeating, changing a Completed emergency) is `409 INVALID_TRANSITION`.
`200` `{"emergency": {...}, "ambulance": {"id":"AMB-04","status":"Available","currentEmergencyId":null,...}}`.
Errors: `400 INVALID_STATUS` / `MALFORMED_JSON` / `INVALID_FIELD`, `404 EMERGENCY_NOT_FOUND`.

## GET /api/routes
**Between two locations:** `GET /api/routes?from=N09&to=N05`
```json
{ "from": {"id":"N09","name":"Quetta Railway Station"}, "to": {"id":"N05","name":"Sheikh Khalifa Bin Zayed Hospital"},
  "reachable": true, "distanceKm": 4.2, "estimatedMinutes": 8.4,
  "route": [ {"id":"N09","name":"…"}, {"id":"N10","name":"…"}, {"id":"N17","name":"…"}, {"id":"N05","name":"…"} ],
  "estimateNote": "Simulated estimate from road distance and an assumed average speed. No live traffic." }
```
If the two locations are not connected: `200` with `"reachable": false`, `"distanceKm": null`, `"route": []`.
Unknown location: `400 UNKNOWN_LOCATION`.

**Stored routes of an emergency:** `GET /api/routes?emergencyId=EM-0001` ->
`{"emergencyId":"EM-0001","incidentLocation":{...},"ambulanceRoute":{...}|null,"hospitalRoute":{...}|null,"estimateNote":"..."}`.
Giving neither form (or both) is `400`; unknown emergency is `404`.

## POST /api/admin/reset
Deletes all emergencies and frees all ambulances. Requires an explicit confirmation:
`{"confirm": true}` -> `200 {"message":"The simulation was reset."}`; anything else -> `400`.

## Saving and restarting
After every change the server writes `state/state.json` (temporary file, backup `*.bak`, then rename).
On start-up it reloads it, rebuilds the priority queue with the original arrival order and sequence counter, and
derives which ambulances are Busy from the saved emergencies. A missing file means a fresh start; an unreadable or
inconsistent file is moved to `state.json.corrupt` and the server starts empty (with a message on the console).
Missing or invalid `data/*.json` files stop the server with a clear message.


---
# Phase 3 additions (traffic, trace, trips, settings)

All traffic values are SIMULATED. Errors use the usual `{"error":{"code","message"}}` shape.

## Changed fields
* `POST /api/dispatch/recommend` candidates now contain `estimatedMinutes` (traffic-adjusted), `freeFlowMinutes`,
  `trafficCostKm`, `shortestDistanceKm`, `worstTraffic`, `segments[]` (roadId, from, to, distanceKm, traffic).
  The response adds `explanation`, `selectionRule`, `tieBreak` (`none|distance|ambulanceId`), `closestByDistanceId`,
  `trafficChangedWinner` and `trace` (the real Dijkstra trace of the winner; `null` when nobody is eligible).
  `excluded[].reason` is `BUSY`, `UNREACHABLE` or `BLOCKED_BY_TRAFFIC`.
* Emergencies add `createdAt`, `dispatchedAt`, `tripStartedAt`, `completedAt` (seconds since 1970 or null) and `trip`
  (`phase` NotStarted/ToIncident/ToHospital/Completed, `percent`, `elapsedMinutes`, `totalMinutes`, `remainingMinutes`, `timeScale`).
* `POST /api/emergencies` returns 400 `INVALID_PICKUP_LOCATION` for hospitals and ambulance bases.
* Dashboard `counts` add `roadsModerate`, `roadsHeavy`, `roadsBlocked`, `activeTrips`; body adds `timeScale`, `trafficNotice`.
* `POST /api/admin/reset` now also clears traffic.

## New endpoints
| Method and path | Body / query | Result |
|---|---|---|
| `GET /api/traffic` | | `roads[]` (`roadId`, `from`, `to`, `distanceKm`, `level`, `multiplier`), `levels`, `presets`, `summary` |
| `PUT /api/traffic` | `{"roadId":3,"level":"Heavy"}` or `{"from":"N10","to":"N11","level":"Blocked"}` | updated road + summary. 400 `INVALID_TRAFFIC_LEVEL`, `INVALID_FIELD`; 404 `ROAD_NOT_FOUND` |
| `POST /api/traffic/preset` | `{"preset":"clear|moderate|heavy|rush_hour"}` | summary; 400 on an unknown preset |
| `POST /api/traffic/reset` | | every road Clear |
| `GET /api/dijkstra/trace` | `?from=N06&to=N10` | route, `distanceKm`, `trafficCostKm`, `estimatedMinutes`, `segments`, `trace.events[]` (`step`, `type`, `vertex`, `neighbour`, `roadId`, `costBefore`, `costAfter`, `costAfterMinutes`); 400 for missing/unknown ids |
| `GET /api/settings` | | `timeScale`, `timeScaleMin`, `timeScaleMax`, `assumedAverageSpeedKmh` |
| `PUT /api/settings` | `{"timeScale":30}` | validated (1 to 600), saved |

Trips complete automatically: before every `/api/...` request the server finishes trips whose simulated time is over and saves.


---
# Journey additions
* `GET /api/simulation` -> `{ paused, timeScale, simMinutes, trips:[{ emergencyId, status, ambulanceId, trip }] }` for every Assigned / En Route trip. Cheap enough to poll 3 times a second.
* `POST /api/simulation/pause` and `POST /api/simulation/resume` -> same body. Repeating them is harmless.
* `trip` now also has `paused`, `pickupMinutes` and `position`: `{ leg: "ambulance"|"hospital"|null, segmentIndex, from, to, fraction, atLocation }`.
  `phase` can be `NotStarted`, `ToIncident`, `AtIncident`, `ToHospital`, `Completed`. `totalMinutes` includes the pickup stop.
* `GET /api/settings` and the dashboard also report `paused`. `POST /api/admin/reset` resets the clock to 0 and un-pauses.
* Positions are SIMULATED (no GPS).
