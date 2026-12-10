# ResQ frontend: test report

## What was run, and where

- Browser: headless Chromium 1.63.0 (Playwright) on Linux 6.18.44-fc-v726; Node v22.23.5.
- Server: the **real ResQ C++ code** (DispatchManager, ApiServer, data loader, state store) built against two **dev-only stand-ins** I wrote for cpp-httplib and nlohmann/json, because the real libraries were not available. The real libraries have NOT been run with this code.
- Every end-to-end test starts a fresh server state, drives the UI, and compares what is shown with what the API returns. Any browser console error fails the test.

## Results

| Suite | Result |
|---|---|
| Frontend unit tests (Node: validation, layout, geo rules, API client) | 19 passed, 0 failed |
| End-to-end browser tests (all 7 pages, a11y, keyboard, mobile, responsive) | 34 passed, 0 failed |
| Leaflet code path with a FAKE Leaflet and test-only datasets | 4 passed, 0 failed;2 passed, 0 failed; |
| C++ backend integration test (real code, stand-in libraries, under ASan+UBSan) | 10 tests, 171 checks, 0 failed |

## End-to-end tests (actual output)

```
  PASS shell: sidebar has the 7 pages, the first page is the Dashboard, no console errors
  PASS dashboard: every number equals what the C++ API returns (empty system)
  PASS dashboard: reflects new data after Refresh, shows recent activity and the next emergency
  PASS dashboard: text from the API is shown as plain text (no HTML injection)
  PASS dashboard: unreachable server shows an offline banner and recovers by itself
  PASS new emergency: an empty form shows an error under every field and sends nothing
  PASS new emergency: whitespace-only and too-long descriptions are blocked using the limit from the API
  PASS new emergency: a valid form registers the emergency through the C++ API
  PASS new emergency: a double click sends exactly one request (no duplicate submission)
  PASS new emergency: server and network errors are shown and the typed input is kept
  PASS new emergency: works on a phone-sized screen
  PASS dispatch: with no emergencies it shows empty states and an honest diagram (no verified coordinates)
  PASS dispatch: the queue shows priority order then first-in-first-out, exactly as the C++ API reports
  PASS dispatch: the recommendation shown equals the C++ answer and its route is drawn
  PASS dispatch: complete lifecycle through the UI (assign, hospital, start, complete)
  PASS dispatch: a busy ambulance is excluded from the next recommendation (checked against the API)
  PASS dispatch: only the next emergency can be dispatched; others show why
  PASS dispatch: when every ambulance is busy the page says so instead of inventing an answer
  PASS dispatch: a conflict reported by the server (changed elsewhere) is explained and the view refreshes
  PASS dispatch: diagram nodes open details, zoom works, road distances can be shown
  PASS dispatch: works on a phone-sized screen
  PASS records: empty state, then every emergency with its status, ambulance and hospital
  PASS records: the status filter is applied by the API; priority, search and sorting work on the result
  PASS records: the details panel completes an en-route emergency (with confirmation) and releases the ambulance
  PASS records: a phone-sized screen turns the table into cards without sideways scrolling
  PASS fleet: shows every simulated ambulance from the API and the filters work
  PASS hospitals: lists the data-file hospitals; distances for an emergency match the C++ API
  PASS about: shows real data status, checks the connection and explains map support honestly
  PASS about: refresh settings are saved in the browser and change the polling
  PASS about: resetting needs the typed word RESET and then clears the C++ state
  PASS a11y: every page has landmarks, one h1, unique ids and a name on every interactive control
  PASS keyboard: diagram nodes open with Enter, dialogs close with Escape, and focus stays inside an open dialog
  PASS mobile: the menu opens as a drawer, navigates and closes (button, link, Escape)
  PASS responsive: no page scrolls sideways at phone, tablet, laptop and desktop widths

34 passed, 0 failed
```

## Leaflet code-path tests (actual output)

```
  PASS map: with verified coordinates the real map is used with OpenStreetMap tiles and attribution
  PASS map: every verified location gets exactly one marker at its dataset coordinates (nothing invented)
  PASS map: the route drawn is exactly the list of stops returned by the C++ server
  PASS map: if Leaflet is not installed the page explains it and shows the diagram instead

4 passed, 0 failed
  PASS map: unverified locations are NOT drawn on the map and the page says so
  PASS map: a route through an unverified location is not drawn on the map, with an explanation; the diagram still shows it

2 passed, 0 failed
```

## Bugs found by these tests and fixed

1. Opening `#/dispatch?e=EM-0001` directly lost the requested emergency (selection was cleared before data had loaded), so "Open in Live Dispatch" links could select the wrong emergency.
2. Opening a confirmation from inside the Details panel auto-cancelled it: the browser fires the replaced dialog's `close` event late and it was mistaken for the new dialog closing.
3. The hamburger button was visible on desktop (a later CSS rule overrode `display:none`).
4. The network diagram was drawn on a fixed 1000x700 canvas and shrunk to unreadable text; it now draws in real pixels sized to its panel.
5. (Test bug, in the C++ integration test) a range-for over a temporary reply left a dangling reference.

## Not verified / not implemented

- **Real Leaflet + OpenStreetMap were never run.** Leaflet is not bundled (no internet here) and the placeholder data has no verified coordinates. The map code was exercised only against a fake `L` that records calls; real Leaflet behaviour (tiles, popups, zoom) is untested.
- **The real cpp-httplib / nlohmann/json were never run** with this backend (stand-ins only), and the CMake and Windows/MinGW builds were not run.
- Only Chromium was used. Firefox, Safari and real phones/tablets were not tested; layouts were checked by screenshots at 390, 768, 1024 and 1440 px and by automated overflow checks. No formal colour-contrast audit and no screen-reader testing.
- **Pick-on-map location selection** in New Emergency is not implemented (location is chosen from a list).
- The API has no timestamps, so "recent activity" is ordered by arrival number and shows no times.
- No cancel-emergency, login or multi-user features (not in the proposal). Updates use polling (default 5 s), not push.
- On the real map a route is a straight line between the stops returned by the server (the shown distance is the dataset road distance).
- All road data is placeholder; nothing on screen is a real route or distance until you verify the dataset.
