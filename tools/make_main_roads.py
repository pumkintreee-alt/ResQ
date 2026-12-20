#!/usr/bin/env python3
"""Builds the main-roads-only routing file from the full OSM network.
Keeps every main road, plus only the minor segments needed to reach each ResQ location."""
import json, heapq, collections
MAIN = {f"{c}{s}" for c in ("motorway", "trunk", "primary", "secondary", "tertiary") for s in ("", "_link")}
d = json.load(open("data/osm_road_network_resq.json", encoding="utf-8"))
segs = d["roadSegments"]; by_id = {s["id"]: s for s in segs}
out, back = collections.defaultdict(list), collections.defaultdict(list)
for i, s in enumerate(segs):
    cost = s["distanceKm"] * (1 if s["highway"] in MAIN else 30)  # minor roads only when unavoidable
    f, t, way = s["from"], s["to"], s["direction"]
    arcs = [(f, t)] if way == "forward" else [(t, f)] if way in ("reverse", "backward") else [(f, t), (t, f)]
    for a, b in arcs:
        out[a].append((b, cost, i)); back[b].append((a, cost, i))
def tree(graph, start):
    dist, prev, q = {start: 0}, {}, [(0, start)]
    while q:
        c, v = heapq.heappop(q)
        if c > dist[v]: continue
        for n, w, i in graph[v]:
            if c + w < dist.get(n, 1e18):
                dist[n] = c + w; prev[n] = (v, i); heapq.heappush(q, (c + w, n))
    return prev
hub = max((s for s in segs if s["highway"] == "primary"), key=lambda s: len(out[s["from"]]))["from"]
keep = {i for i, s in enumerate(segs) if s["highway"] in MAIN}
for graph in (out, back):
    prev = tree(graph, hub)
    for snap in d["anchorSnaps"]:
        seg = by_id[snap["segmentId"]]; keep.add(segs.index(seg))
        for end in (seg["from"], seg["to"]):
            v = end
            while v != hub and v in prev:
                v, i = prev[v]; keep.add(i)
d["roadSegments"] = [segs[i] for i in sorted(keep)]
used = {x for s in d["roadSegments"] for x in (s["from"], s["to"])}
d["nodes"] = [n for n in d["nodes"] if n["id"] in used]
d["summary"].update(nodes=len(d["nodes"]), roadSegments=len(d["roadSegments"]))
json.dump(d, open("data/osm_road_network_main.json", "w", encoding="utf-8"), ensure_ascii=False, separators=(",", ":"))
minor = [s for s in d["roadSegments"] if s["highway"] not in MAIN]
print(len(segs), "->", len(d["roadSegments"]), "segments; minor access:", len(minor), round(sum(s["distanceKm"] for s in minor), 2), "km")
