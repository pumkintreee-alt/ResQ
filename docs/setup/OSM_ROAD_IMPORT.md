# ResQ: importing the Quetta road network from OpenStreetMap

## Purpose

This is a one-time data-preparation step for replacing the 18 placeholder road connections in `data/map.json`. It retrieves OpenStreetMap road geometry for the area containing the 17 current ResQ locations and creates a **candidate** network file. It does not change the running application or overwrite `map.json`.

The candidate contains OSM road nodes, individual road segments, one-way direction, road names, any mapped speed limit, coordinates, and a nearest-road suggestion for each current ResQ location. The nearest-road suggestions are for human review only.

## Requirements

- Node.js 18 or later (the project already uses Node for its frontend tests).
- An internet connection.
- The existing project `data/map.json`.

No npm packages are required; the script uses Node's built-in `fetch`.

## Run on Windows PowerShell

Open PowerShell in the ResQ project root (the folder containing `backend`, `data`, `frontend` and `tests`) and run:

```powershell
node --version
node tools/import_osm_roads.mjs
```

The default outputs are:

```text
data/osm_road_network_candidate.json
docs/setup/OSM_ROAD_IMPORT_REPORT.md
```

To change the review threshold (this is not an automatic approval threshold):

```powershell
node tools/import_osm_roads.mjs --max-snap-meters 300
```

The importer now tries these public Overpass instances one at a time:

1. `https://overpass.private.coffee/api/interpreter`
2. `https://maps.mail.ru/osm/tools/overpass/api/interpreter`
3. `https://overpass-api.de/api/interpreter`

If one returns a temporary server/network error (such as HTTP 502, 503 or 504), the importer waits briefly and tries the next instance. It does **not** retry HTTP 429 rate limits or invalid 4xx requests; follow the server's `Retry-After` guidance and do not repeatedly send requests.

To prefer a different endpoint without editing the script:

```powershell
$env:OVERPASS_ENDPOINT = "https://overpass.private.coffee/api/interpreter"
node tools/import_osm_roads.mjs
```

The selected endpoint is tried first, followed by the listed public fallbacks. You may also pass a previously saved Overpass JSON response with `--osm-file PATH` to avoid another network request.

Public Overpass instances are shared, best-effort community services. This importer makes a single bounded-area query, one endpoint at a time; do not run it repeatedly just because a server is temporarily busy.

## What the script retrieves

The query includes mapped motor-vehicle road classes: motorway, trunk, primary, secondary, tertiary, unclassified, residential, living street, service and road. It skips ways explicitly tagged as inaccessible to motor vehicles, private vehicles, vehicles or general access. OSM one-way values are preserved as `forward`, `reverse` or `both`; roundabouts are treated as one-way unless the data says otherwise.

Each consecutive OSM node pair becomes a road-segment candidate with its own geometry and measured length calculated from the OSM coordinates. A mapped `maxspeed` is included only when it can be parsed reliably; the importer does not invent speed limits when tags are absent.

## Critical review before integration

The current ResQ `map.json` explicitly says its location coordinates are approximate and `verified: false`. A nearby OSM road is therefore only a suggestion, not proof that the coordinate identifies the correct entrance, junction or side of a divided road.

Review `OSM_ROAD_IMPORT_REPORT.md` and the candidate JSON. In particular:

1. Confirm each hospital entrance, ambulance base and pickup landmark on a current map or with local knowledge.
2. Investigate every location whose nearest-road distance is large or whose suggested road name is unexpected.
3. Check one-way direction, access restrictions, roundabouts and divided carriageways.
4. Check the weakly connected component count and make sure the required locations connect to one usable road network.
5. Keep all location matches unverified until someone confirms them.

Do **not** copy the candidate over `data/map.json`. The candidate uses a separate graph schema (`nodes` and `roadSegments`) and requires the next integration stage to adapt the C++ graph loader, Dijkstra and map rendering. The existing project continues to use its original simulated 18-road graph until that work is completed.

## OpenStreetMap attribution and service use

The OSM data is made available under the Open Database License (ODbL) 1.0. Retain attribution: **© OpenStreetMap contributors**. The importer makes one area query, not one request per road. Public Overpass instances are shared community resources; if a request is rate-limited (HTTP 429), wait at least 30 seconds before retrying and avoid automated rapid retries.

References:

- OpenStreetMap: https://www.openstreetmap.org/copyright
- Overpass API documentation: https://wiki.openstreetmap.org/wiki/Overpass_API
- Overpass public instances: https://wiki.openstreetmap.org/wiki/Overpass_API
- Overpass shared-server guidance: https://dev.overpass-api.de/overpass-doc/en/preface/commons.html
