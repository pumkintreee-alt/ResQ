Optional: the real map (Leaflet + OpenStreetMap)

The dashboard works without this folder's contents: Live Dispatch then shows a schematic network
diagram. To enable the real map, download Leaflet 1.9.x from https://leafletjs.com/download.html and copy
these two files here:

  frontend/vendor/leaflet/leaflet.js
  frontend/vendor/leaflet/leaflet.css

(Leaflet is BSD-2-Clause licensed; keep its licence text with it.) Do NOT copy anything else: ResQ draws
its markers itself and needs no Leaflet image files.

The map is used only when locations in data/map.json have "verified": true AND real latitude/longitude.
Map tiles are loaded from OpenStreetMap, so an internet connection is needed; keep the attribution visible.
Settings / About -> "Check map support" tells you whether Leaflet was found.
