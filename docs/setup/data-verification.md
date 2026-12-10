# Data verification checklist

`data/map.json` currently contains PLACEHOLDER values (every location/road has `"verified": false`,
coordinates are empty). The API reports this (`dataStatus.allVerified = false`) so the UI can show an
"UNVERIFIED DATA" banner. Replace the placeholders only with values you have checked yourself.

| Item | What to check | How |
|---|---|---|
| Hospital names / locations | Exact name and the node ambulances really use (entrance/gate) | Government of Balochistan listings, OpenStreetMap |
| Ambulance base points | Whether to use real listings or generic base points | Map listings; reconfirm before use |
| Every location's latitude/longitude | Matches the real junction | OpenStreetMap, satellite view |
| Every road distance (`distanceKm`) | ROAD-ROUTE kilometres between the two exact endpoints, never straight-line | One consistent source (OSM or Google Maps) |
| `source`, `dateChecked`, `verified` | Fill in per road; set `verified: true` only after checking | Your notes |
| One-way streets | v1 treats every road as two-way | OSM tags / observation |
| Connectivity | The server warns at start-up if the network is not connected | Automatic (BFS) |
| `assumedAverageSpeedKmh` | One stated assumption for SIMULATED ETAs | Your decision; keep it labelled |

The proposal's own preliminary figures (0.97 km, 6.1 km, about 10 km) are not road-route measurements and
must not be used as edge weights.
