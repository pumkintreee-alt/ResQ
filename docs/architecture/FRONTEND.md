# ResQ frontend

Plain HTML5 + CSS3 + vanilla JavaScript (ES modules). No framework, no build step, no external fonts or icons.
The C++ server serves the `frontend/` folder; open http://127.0.0.1:8080/ after starting `resq_server`.

**Golden rule:** the browser only displays what the C++ backend decides. Queue order, ambulance recommendations,
assignments, hospital distances and every route (shortest path) come from the API. There is no routing,
distance or availability logic in JavaScript. (`js/layout.js` only decides where to *draw* nodes on the diagram.)

## Pages

| Page | What it does | API calls |
|---|---|---|
| Dashboard | Counts (total, pending, assigned, completed, available/busy ambulances), next emergency, recent activity, status bars | `GET /api/dashboard`, `/api/emergencies` |
| Live Dispatch | Waiting queue, active dispatches, map or network diagram, recommendation + candidate list, confirm assignment, choose hospital, start trip, complete | `POST /api/dispatch/recommend`, `POST /api/dispatch/confirm`, `GET /api/hospitals?emergencyId=`, `PUT .../hospital`, `PATCH .../status` |
| New Emergency | Validated form (location, description, priority), queue preview | `POST /api/emergencies` |
| Emergency Records | Table with search, status filter (server side), priority filter, sorting, details panel with actions | `GET /api/emergencies?status=`, `PATCH .../status` |
| Ambulance Fleet | Simulated fleet with Available/Busy filter and current emergency | `GET /api/ambulances` |
| Hospitals | Hospitals from the data file; road distances from a chosen emergency | `GET /api/hospitals[?emergencyId=]` |
| Settings / About | Connection check, data verification status, map support check, refresh settings, typed-confirmation reset | `GET /api/health`, `/api/dashboard`, `POST /api/admin/reset` |

## Behaviour

- **Loading, empty and error states** on every page; the last data stays visible when the server goes offline and refreshes by itself when it returns.
- **Duplicate submissions are prevented**: buttons are disabled with a spinner while a request runs, and the same operation cannot start twice.
- **Confirmations** before assigning an ambulance, starting a trip, completing an emergency, and resetting (typing `RESET`).
- **Validation** before sending (the description limit is read from the API); the server validates again and its messages are shown.
- **Safety:** text from the API is inserted only with `textContent`, never as HTML.
- **Automatic refresh** every 5 s (configurable, stored in this browser); paused while the tab is hidden.

## Map honesty rules

- Only locations with `"verified": true` and real latitude/longitude are drawn on the real map.
- Roads are drawn only between two verified locations; a route is drawn only if **every** stop on it is verified. Otherwise the page says so and the diagram can show it.
- Without verified coordinates (the current placeholder data) or without Leaflet, Live Dispatch shows a **schematic diagram**, labelled "not geographic".
- Ambulance markers are always at their base and labelled as **simulated positions, not real-time tracking**.
- A route line on the real map is a straight line between the stops the server returned; the distance shown is the dataset's road distance, not the line length.

## Files

```
frontend/
  index.html              shell (sidebar, top bar, toasts, dialog)
  css/styles.css          design tokens + components + responsive rules
  vendor/leaflet/         optional Leaflet files (see README.txt there)
  js/app.js               router, navigation, connection banners
  js/api.js               the only code that calls the backend (timeouts, error normalisation)
  js/store.js             cached API data + polling
  js/actions.js           confirm -> API call -> notification -> refresh
  js/ui.js, icons.js      DOM helpers (safe), toasts, dialogs, icons
  js/validate.js          form validation (pure)
  js/geo.js               what may be drawn on the map (pure)
  js/layout.js            diagram layout (pure, drawing only)
  js/mapview.js           Leaflet renderer + schematic renderer
  js/pages/*.js           the seven pages
```

## Testing

```
node --test tests/frontend/unit.test.mjs                       # pure modules, no browser
RESQ_SERVER_BIN=<path to resq_server> PLAYWRIGHT_DIR=<folder with node_modules/playwright> \
  node tests/e2e/e2e.mjs                                       # all pages, real server, real browser
node tests/e2e/map.mjs                                         # Leaflet code path with a FAKE Leaflet
```
The end-to-end tests start the real `resq_server`, compare what the UI shows with what the API returns,
and fail on any browser console error.

## Known limits

See `docs/testing/FRONTEND_TEST_REPORT.md` ("Not verified / not implemented").
