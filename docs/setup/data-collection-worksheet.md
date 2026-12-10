# Quetta data collection worksheet (for Phase 3)

I cannot look up map data, and ResQ must never contain invented coordinates, connections or distances.
Fill this in from real sources, then paste the tables into the chat; I will convert them to `data/map.json`
and validate them. Leave a cell empty if you could not verify it (it will stay `verified: false`).

## How to get the values

- **Coordinates:** open https://www.openstreetmap.org, search the place, right-click the exact spot and choose
  "Show address" (the latitude/longitude appear in the left panel). Google Maps works too (right-click the point; the first menu line is `lat, lon`).
- **Road distance between two nodes:** on openstreetmap.org click "Directions", choose "Car (OSRM)", enter the two points;
  note the distance in km. (Or Google Maps directions.) Use ONE source consistently and write down the date.
- Use the **road** distance, never the straight-line distance.
- Choose points on or next to a real junction/road, so that the road between two nodes is a single clear stretch.

## Table 1: pickup areas and landmarks (candidates; keep 8 to 12)

| ID | Name | Latitude | Longitude | Source (e.g. OSM) | Date checked |
|---|---|---|---|---|---|
| A01 | Quetta Railway Station | | | | |
| A02 | Liaquat Bazaar | | | | |
| A03 | Jinnah Town | | | | |
| A04 | Quetta Cantt | | | | |
| A05 | Satellite Town | | | | |
| A06 | Sariab | | | | |
| A07 | Brewery Road (Goli Mar Chowk) | | | | |
| A08 | Pashtun Bagh | | | | |
| A09 | Marriabad | | | | |
| A10 | Wahdat Colony | | | | |
| A11 | Alamdar Road | | | | |

## Table 2: hospitals (existing records; verify the location of each)

| ID | Name | Latitude | Longitude | Source | Date |
|---|---|---|---|---|---|
| H01 | Sandeman Provincial (Civil) Hospital | | | | |
| H02 | Bolan Medical Complex Hospital | | | | |
| H03 | Fatima Jinnah Institute of Chest Diseases | | | | |
| H04 | Mohtarma Shaheed Benazir Bhutto General Hospital | | | | |
| H05 | Sheikh Khalifa Bin Zayed Hospital | | | | |

## Table 3: ambulance base points

Use generic simulated bases (for example "Base near Civil Hospital"); they are fictional ambulances, not the listed services.

| ID | Name | Latitude | Longitude | Source | Date |
|---|---|---|---|---|---|
| B01 | Base A | | | | |
| B02 | Base B | | | | |
| B03 | Base C | | | | |

## Table 4: roads (about 25 to 30; every node must connect, and there should be at least two different routes between the main areas)

| From (ID) | To (ID) | Road name | Road distance (km) | Typical speed (km/h, optional) | Source | Date |
|---|---|---|---|---|---|---|
| | | | | | | |

Rules: both ends must be IDs from the tables above; no road from a node to itself; one row per pair; distance greater than 0.
Traffic conditions are *not* part of this worksheet: they are simulated separately and never claimed to be real.
