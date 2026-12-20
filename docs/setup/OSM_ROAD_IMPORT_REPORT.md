# ResQ OpenStreetMap road import report

Generated: 2026-12-17T04:56:09.756Z

> **Candidate only.** No coordinates were verified and no anchor was automatically connected to the road graph. Review every location match before integrating this network into ResQ.

## Network summary

- OSM ways returned: 12226
- Routable ways used: 12062
- Routing nodes: 61373
- Road segments: 67489
- Weakly connected components: 20
- Anchors with a nearest-road match: 17/17
- Anchors within the suggested 250 m limit: 17/17

## Location-to-road matches

| ID | ResQ location | Nearest OSM road | Distance | Review status |
|---|---|---|---:|---|
| N01 | Sandeman Provincial (Civil) Hospital | service road | 26.5 m | very_close_review_required |
| N02 | Bolan Medical Complex Hospital | residential road | 58.0 m | plausible_review_required |
| N03 | Fatima Jinnah Institute of Chest Diseases | residential road | 24.7 m | very_close_review_required |
| N04 | Mohtarma Shaheed Benazir Bhutto General Hospital | residential road | 44.8 m | plausible_review_required |
| N05 | Sheikh Khalifa Bin Zayed Hospital | service road | 17.5 m | very_close_review_required |
| N06 | Ambulance Base A | service road | 66.4 m | plausible_review_required |
| N07 | Ambulance Base B | service road | 6.6 m | very_close_review_required |
| N08 | Ambulance base C (near CMH) | Chiltan Road | 22.5 m | very_close_review_required |
| N11 | Pani Taqseem Chowk | secondary road | 12.0 m | very_close_review_required |
| N12 | Science College Chowk | Patel Road | 52.4 m | plausible_review_required |
| N13 | Shuhada-e-Ziarat Chowk | primary road | 2.2 m | very_close_review_required |
| N14 | Choori Galli / Shahlimar Market entrance | Chori Gali | 8.6 m | very_close_review_required |
| N15 | Satellite Town Chowrangi | residential road | 22.1 m | very_close_review_required |
| N16 | Hazara Town | service road | 5.7 m | very_close_review_required |
| N17 | Jinnah Town Chowrangi | Jinnah Town Main Road | 4.7 m | very_close_review_required |
| N18 | Zarghoon Housing Scheme | residential road | 32.3 m | plausible_review_required |
| N19 | Zamzam Family Park | residential road | 22.3 m | very_close_review_required |

## Review checklist

- [ ] Verify the real-world position of every ResQ hospital, base and pickup landmark.
- [ ] Check each suggested road match against a current map or local knowledge.
- [ ] Check one-way directions, private access, road closures and vehicle restrictions.
- [ ] Confirm every dispatch location connects to the road graph.
- [ ] Review network gaps and route geometry before replacing `data/map.json`.

## Source and attribution

- Source: OpenStreetMap contributors, retrieved through the Overpass API.
- License: Open Database License (ODbL) 1.0. Attribution: © OpenStreetMap contributors.
- This report is a connectivity and proximity aid, not a survey of legal road access or real ambulance travel times.
