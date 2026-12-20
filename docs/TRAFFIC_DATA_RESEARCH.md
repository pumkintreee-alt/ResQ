# ResQ traffic-data research (Phase 2A)

**Status:** research foundation only. This file does not change runtime routing or traffic controls.

## What the sources support

### 1. Balochistan Government / Traffic Engineering Bureau — December 2026

The Directorate General Public Relations page published on **December 4, 2026** describes a briefing held on **December 3, 2026**. The Balochistan Traffic Engineering Bureau said 24-hour traffic data had been collected, that studies had been completed at ten key locations, and that Quetta's different highways experienced higher traffic pressure during **10:00 AM–1:00 PM** and **7:00–8:00 PM**. The release does not publish the ten locations as a complete list or provide the raw hourly counts.

The same briefing mentions planned one-way loops at Jaffar Khan Jamali Chowk, Commissioner Office Chowk, Prince Road Chowk, Hockey Chowk and Khatm-e-Nabuwat Chowk, and a proposed pilot on Inscomb Road. Those mentions must not be mistaken for confirmation that these are the ten traffic-study locations.

Source: https://dpr.gob.pk/3rd-december-2026-3/

### 2. Quetta respondent survey — 2023

The study *Assessment of Transit Congestion for Sustainable Urban Transport Management in Quetta, Pakistan* reports a convenience sample of 130 respondents and identifies citywide congestion periods of **7:30–8:30 AM** and **4:00–6:00 PM**. It is respondent-based evidence, not a measured road-by-road speed dataset.

Source: https://journals.qurtuba.edu.pk/ojs/index.php/tst/article/view/814

### 3. Quetta driver survey — February 2023

The study *Exploring Causes, Effects and Possible Solutions of Traffic Congestion in Pakistan: The Case of Quetta Metropolitan City* used questionnaires from 400 drivers. It reports that 79% of respondents identified **1:00–3:00 PM** as the most congested period. It identifies Sariab Road, Jinnah Road, Sabzal Road, Zarghoon Road and Brewery Road as notably congested, but does not give each road its own hourly traffic-speed profile.

Source: https://doi.org/10.17605/OSF.IO/MVDKY

### 4. Location-specific traffic-flow chart — 2022

The paper *Urban Sprawl, Its Impact and Challenges: A Case Study of Quetta, Pakistan* includes Figure 6, “Traffic Flux per hour,” on journal page 104. It compares six central locations in three broad windows: **7:00–10:30 AM**, **12:00–3:00 PM**, and **5:00–8:00 PM**. Approximate bar values have been transcribed into `data/traffic_research.json`.

The chart's vertical axis does not state a unit. The transcribed values should therefore be treated only as approximate relative traffic-flow observations, not vehicle counts, speeds, density probabilities or current traffic readings. For example, the chart shows Jinnah Road's highest of the three displayed periods in midday, with a lower evening value. That is why we should not simply mark Jinnah Road high at every evening hour.

Source: https://doi.org/10.36785/jaes.122450

## Important disagreement between sources

The sources do not provide one consistent citywide rush-hour timetable:

- Government briefing (2026): 10 AM–1 PM and 7 PM–8 PM.
- Respondent study (2023): 7:30 AM–8:30 AM and 4 PM–6 PM.
- Driver survey (2023): 1 PM–3 PM was identified by 79% of respondents.
- Location chart (2022): individual locations have different relative patterns across morning, midday and evening windows.

We should preserve the provenance and method of each source. We must not average these windows into a synthetic timetable and label it as observed fact.

## Why this is not yet connected to Dijkstra

The current `data/map.json` has 17 named locations and 18 edges, but every edge is labelled **“Simulated connecting road”** and has `verified: false`. There are no named road segments to match to Jinnah Road, Zarghoon Road or the other source locations. Also, traffic-flow values are not speeds. Applying them directly as Dijkstra travel-time weights would be an unsupported conversion.

The next implementation step is to replace/verify the road graph and retain real road names/edge identifiers. After matching the graph to the named corridors, we can build explicit time-window profiles and a transparent simulation rule that converts a relative traffic index into an assumed road speed. The C++ Dijkstra algorithm will still choose the route.

## Proposed user interaction

The dispatcher should enter a departure time (and weekday/weekend only if the selected evidence supports that distinction). The application should load the matching road profile and show the source, time window and whether the value is measured, survey-reported, chart-derived or simulated. The user should not manually select “high” for an arbitrary road. Avoid calling any index a “probability” unless the underlying source provides repeated observations sufficient to calculate one.
