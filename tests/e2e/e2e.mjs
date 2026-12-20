// End-to-end tests of the dashboard UI against the real C++ server. Run:
//   RESQ_SERVER_BIN=/path/to/resq_server PLAYWRIGHT_DIR=/path/with/node_modules node tests/e2e/e2e.mjs [filter]
import assert from 'node:assert/strict';
import { startServer, run, shot } from './lib.mjs';

const tests = [];
const test = (name, fn, options = {}) => tests.push({ name, fn, ...options });
const text = async (page, selector) => (await page.locator(selector).first().innerText()).trim();

// ====================== shell + dashboard ======================
test('shell: sidebar has the 7 pages, the first page is the Dashboard, no console errors', async ({ page, server }) => {
  await page.goto(server.url + '/');
  const labels = await page.locator('#nav a .label').allInnerTexts();
  assert.deepEqual(labels, ['Dashboard', 'Live Dispatch', 'New Emergency', 'Emergency Records', 'Ambulance Fleet', 'Hospitals', 'Settings / About']);
  assert.equal(await page.locator('#nav a[aria-current="page"] .label').innerText(), 'Dashboard');
  assert.equal(await text(page, '#page-title'), 'Dashboard');
  await page.waitForSelector('.conn[data-state="online"]');
  assert.match(await text(page, '#sidebar-conn'), /Connected/);
  assert.ok(await page.locator('.banner.warn', { hasText: 'Unverified road data' }).isVisible(), 'placeholder-data warning is shown');
  await shot(page, '01-dashboard-empty');
});

test('dashboard: every number equals what the C++ API returns (empty system)', async ({ page, server, api }) => {
  await page.goto(server.url + '/');
  await page.waitForSelector('[data-testid=stat-total] .value');
  const counts = (await api('GET', '/api/dashboard')).body.counts;
  assert.equal(await text(page, '[data-testid=stat-total] .value'), String(counts.totalEmergencies));
  assert.equal(await text(page, '[data-testid=stat-pending] .value'), String(counts.pending));
  assert.equal(await text(page, '[data-testid=stat-assigned] .value'), String(counts.assigned));
  assert.equal(await text(page, '[data-testid=stat-completed] .value'), String(counts.completed));
  assert.equal(await text(page, '[data-testid=stat-available] .value'), String(counts.ambulancesAvailable));
  assert.equal(await text(page, '[data-testid=stat-busy] .value'), String(counts.ambulancesBusy));
  assert.ok(counts.ambulancesAvailable > 0, 'fleet comes from the data file');
  assert.match(await text(page, '[data-testid=recent-activity]'), /No emergency activity yet/);
  assert.match(await text(page, '[data-testid=next-card]'), /No emergencies are waiting/);
});

test('dashboard: reflects new data after Refresh, shows recent activity and the next emergency', async ({ page, server, api }) => {
  await page.goto(server.url + '/');
  await page.waitForSelector('[data-testid=stat-total] .value');
  const map = (await api('GET', '/api/map')).body;
  const loc = map.locations.find((l) => l.type === 'Junction').id;
  await api('POST', '/api/emergencies', { locationId: loc, description: 'Low one', priority: 'Low' });
  await api('POST', '/api/emergencies', { locationId: loc, description: 'High one', priority: 'High' });
  await page.click('#refresh-btn');
  await page.waitForFunction(() => document.querySelector('[data-testid=stat-total] .value')?.textContent === '2');
  assert.equal(await text(page, '[data-testid=stat-pending] .value'), '2');
  assert.equal(await text(page, '[data-testid=next-id]'), 'EM-0002', 'the High emergency is next');
  assert.equal(await page.locator('[data-testid=activity-item]').count(), 2);
  assert.equal(await text(page, '[data-testid=nav-pending-badge]'), '2');
  await shot(page, '02-dashboard-data');
});

test('dashboard: text from the API is shown as plain text (no HTML injection)', async ({ page, server, api }) => {
  const evil = '<img src=x onerror="window.__pwned=1"><script>window.__pwned=1</script>';
  const map = (await api('GET', '/api/map')).body;
  await api('POST', '/api/emergencies', { locationId: map.locations[0].id, description: evil, priority: 'High' });
  await page.goto(server.url + '/');
  await page.waitForSelector('[data-testid=activity-item]');
  assert.equal(await page.evaluate(() => window.__pwned), undefined);
  assert.equal(await page.locator('main img, main script').count(), 0);
});

test('dashboard: unreachable server shows an offline banner and recovers by itself', async ({ page, server }) => {
  await page.goto(server.url + '/');
  await page.waitForSelector('.conn[data-state="online"]');
  await server.kill();
  await page.click('#refresh-btn');
  await page.waitForSelector('.banner.error', { timeout: 15000 });
  assert.match(await text(page, '.banner.error'), /Cannot reach the ResQ server/);
  assert.equal(await page.locator('#sidebar-conn').getAttribute('data-state'), 'offline');
  assert.ok(await page.locator('[data-testid=stat-total] .value').isVisible(), 'last known data stays visible');
  await server.restart();
  await page.click('.banner.error button');
  await page.waitForSelector('.conn[data-state="online"]', { timeout: 10000 });
  assert.equal(await page.locator('.banner.error').count(), 0);
}, { allowConsole: ['Failed to load resource', 'ERR_CONNECTION_REFUSED', 'net::ERR'] });


// ====================== new emergency ======================
const firstJunction = async (api) => (await api('GET', '/api/map')).body.locations.find((l) => l.type === 'Junction');
const emergencyCount = async (api) => (await api('GET', '/api/emergencies')).body.count;

test('new emergency: an empty form shows an error under every field and sends nothing', async ({ page, server, api }) => {
  let posts = 0;
  page.on('request', (r) => { if (r.method() === 'POST') posts++; });
  await page.goto(server.url + '/#/new');
  await page.waitForSelector('[data-testid=field-location] option[value]:not([value=""])', { state: 'attached' });
  await page.click('[data-testid=submit]');
  assert.match(await text(page, '[data-testid=error-location]'), /Choose where/);
  assert.match(await text(page, '[data-testid=error-description]'), /short description/);
  assert.match(await text(page, '[data-testid=error-priority]'), /Select a priority/);
  assert.equal(await page.locator('[data-testid=field-location]').getAttribute('aria-invalid'), 'true');
  assert.equal(posts, 0, 'no request was sent');
  assert.equal(await emergencyCount(api), 0);
  await shot(page, '03-new-emergency-errors');
});

test('new emergency: whitespace-only and too-long descriptions are blocked using the limit from the API', async ({ page, server, api }) => {
  const limit = (await api('GET', '/api/dashboard')).body.limits.descriptionMaxLength;
  const loc = await firstJunction(api);
  await page.goto(server.url + '/#/new');
  await page.waitForSelector('[data-testid=field-location] option[value]:not([value=""])', { state: 'attached' });
  await page.selectOption('[data-testid=field-location]', loc.id);
  await page.check('[data-testid=priority-High]', { force: true });
  await page.fill('[data-testid=field-description]', '     ');
  await page.click('[data-testid=submit]');
  assert.match(await text(page, '[data-testid=error-description]'), /short description/);
  await page.fill('[data-testid=field-description]', 'x'.repeat(limit + 1));
  assert.match(await text(page, '[data-testid=counter]'), new RegExp(`${limit + 1} / ${limit}`));
  assert.match(await text(page, '[data-testid=error-description]'), new RegExp(`at most ${limit}`));
  await page.click('[data-testid=submit]');
  assert.equal(await emergencyCount(api), 0);
  await page.fill('[data-testid=field-description]', 'x'.repeat(limit));   // exactly at the limit is fine
  assert.equal(await text(page, '[data-testid=error-description]'), '');
});

test('new emergency: a valid form registers the emergency through the C++ API', async ({ page, server, api }) => {
  const loc = await firstJunction(api);
  await page.goto(server.url + '/#/new');
  await page.waitForSelector('[data-testid=field-location] option[value]:not([value=""])', { state: 'attached' });
  await page.selectOption('[data-testid=field-location]', loc.id);
  await page.fill('[data-testid=field-description]', '  Simulated road accident  ');
  await page.check('[data-testid=priority-High]', { force: true });
  await page.click('[data-testid=submit]');
  await page.waitForSelector('[data-testid=result] .banner.ok');
  assert.match(await text(page, '[data-testid=result]'), /EM-0001 registered/);
  assert.match(await text(page, '.toast.success'), /EM-0001/);
  const created = (await api('GET', '/api/emergencies/EM-0001')).body;
  assert.equal(created.description, 'Simulated road accident', 'trimmed');
  assert.equal(created.priority, 'High'); assert.equal(created.locationId, loc.id); assert.equal(created.status, 'Pending');
  assert.equal(await page.inputValue('[data-testid=field-description]'), '', 'form was cleared');
  await page.waitForSelector('[data-testid=queue-preview] .list-item');
  assert.match(await text(page, '[data-testid=queue-preview]'), /EM-0001/);
  assert.equal(await text(page, '[data-testid=nav-pending-badge]'), '1');
  await shot(page, '04-new-emergency-success');
  await page.click('[data-testid=go-dispatch]');
  await page.waitForFunction(() => location.hash.startsWith('#/dispatch'));
});

test('new emergency: a double click sends exactly one request (no duplicate submission)', async ({ page, server, api }) => {
  const loc = await firstJunction(api);
  let posts = 0;
  await page.route('**/api/emergencies', async (route) => { if (route.request().method() === 'POST') { posts++; await new Promise((r) => setTimeout(r, 500)); } await route.continue(); });
  await page.goto(server.url + '/#/new');
  await page.waitForSelector('[data-testid=field-location] option[value]:not([value=""])', { state: 'attached' });
  await page.selectOption('[data-testid=field-location]', loc.id);
  await page.fill('[data-testid=field-description]', 'Double click test');
  await page.check('[data-testid=priority-Low]', { force: true });
  await page.dblclick('[data-testid=submit]');
  await page.waitForSelector('[data-testid=result] .banner.ok');
  assert.equal(posts, 1);
  assert.equal(await emergencyCount(api), 1);
});

test('new emergency: server and network errors are shown and the typed input is kept', async ({ page, server, api }) => {
  const loc = await firstJunction(api);
  await page.goto(server.url + '/#/new');
  await page.waitForSelector('[data-testid=field-location] option[value]:not([value=""])', { state: 'attached' });
  await page.selectOption('[data-testid=field-location]', loc.id);
  await page.fill('[data-testid=field-description]', 'Keep this text');
  await page.check('[data-testid=priority-Medium]', { force: true });
  // (a) the server refuses the location (answer simulated in the browser to exercise the error path)
  await page.route('**/api/emergencies', (route) => route.request().method() === 'POST'
    ? route.fulfill({ status: 400, contentType: 'application/json', body: JSON.stringify({ error: { code: 'UNKNOWN_LOCATION', message: "Unknown location id 'X'." } }) }) : route.continue());
  await page.click('[data-testid=submit]');
  await page.waitForSelector('[data-testid=result] .banner.error');
  assert.match(await text(page, '[data-testid=error-location]'), /Unknown location/);
  // (b) the connection fails
  await page.unroute('**/api/emergencies');
  await page.route('**/api/emergencies', (route) => route.request().method() === 'POST' ? route.abort('connectionrefused') : route.continue());
  await page.click('[data-testid=submit]');
  await page.waitForFunction(() => /Cannot reach/.test(document.querySelector('[data-testid=result]')?.textContent || ''));
  assert.equal(await page.inputValue('[data-testid=field-description]'), 'Keep this text');
  assert.equal(await emergencyCount(api), 0);
}, { allowConsole: ['Failed to load resource', 'net::ERR'] });

test('new emergency: works on a phone-sized screen', async ({ page, server, api }) => {
  await page.goto(server.url + '/#/new');
  await page.waitForSelector('[data-testid=emergency-form]');
  assert.equal(await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth), true, 'no horizontal scrolling');
  assert.equal(await page.locator('#sidebar').evaluate((el) => el.getBoundingClientRect().right <= 0), true, 'sidebar is hidden off-screen');
  await shot(page, '05-new-emergency-mobile');
}, { viewport: { width: 390, height: 844 } });


// ====================== live dispatch ======================
const junctions = async (api) => (await api('GET', '/api/map')).body.locations.filter((l) => l.type === 'Junction');
const make = async (api, location, priority, description = 'test') => (await api('POST', '/api/emergencies', { locationId: location, description, priority })).body;
const openDispatch = async (page, server, id) => { await page.goto(server.url + '/#/dispatch' + (id ? `?e=${id}` : '')); await page.waitForSelector('[data-testid=console]'); };
const confirmDialog = async (page) => { await page.waitForSelector('dialog[open] [data-testid=dialog-confirm]'); await page.click('dialog[open] [data-testid=dialog-confirm]'); };

test('dispatch: with no emergencies it shows empty states and an honest diagram (no verified coordinates)', async ({ page, server }) => {
  await openDispatch(page, server);
  assert.match(await text(page, '[data-testid=queue-list]'), /No emergencies are waiting/);
  assert.match(await text(page, '[data-testid=console]'), /Nothing selected/);
  await page.waitForSelector('[data-testid=schematic-map] svg .node');
  assert.ok(await page.locator('[data-testid=mode-map]').isDisabled(), 'the real map is disabled without verified coordinates');
  assert.match(await text(page, '[data-testid=no-coords-notice]'), /No verified coordinates/);
  assert.match(await text(page, '[data-testid=diagram-notice]'), /not geographic/);
  assert.match(await text(page, '[data-testid=map-notices]'), /simulated positions, not real-time tracking/);
  const api = (await (await fetch(server.url + '/api/map')).json());
  assert.equal(await page.locator('svg.schematic g.node').count(), api.locations.length, 'one node per location from the API');
  assert.equal(await page.locator('svg.schematic line.edge').count(), api.roads.length, 'one line per road from the API');
  await shot(page, '06-dispatch-empty');
});

test('dispatch: the queue shows priority order then first-in-first-out, exactly as the C++ API reports', async ({ page, server, api }) => {
  const j = await junctions(api);
  const low = await make(api, j[0].id, 'Low'); const high1 = await make(api, j[1].id, 'High'); const med = await make(api, j[2].id, 'Medium'); const high2 = await make(api, j[3].id, 'High');
  await openDispatch(page, server);
  await page.waitForSelector('[data-testid=queue-item]');
  const ids = await page.locator('[data-testid=queue-item]').evaluateAll((els) => els.map((e) => e.dataset.id));
  assert.deepEqual(ids, [high1.id, high2.id, med.id, low.id]);
  const apiOrder = (await api('GET', '/api/emergencies?status=Pending')).body.emergencies.sort((a, b) => a.queuePosition - b.queuePosition).map((e) => e.id);
  assert.deepEqual(ids, apiOrder);
  assert.match(await text(page, '[data-testid=queue-item]:first-child'), /Next to dispatch/);
  assert.equal(await page.locator('[data-testid=queue-item][aria-pressed=true]').getAttribute('data-id'), high1.id, 'the next emergency is selected automatically');
  assert.equal(await text(page, '[data-testid=queue-count]'), '4');
});

test('dispatch: the recommendation shown equals the C++ answer and its route is drawn', async ({ page, server, api }) => {
  const j = await junctions(api);
  const e = await make(api, j[4].id, 'High', 'Recommendation check');
  const truth = (await api('POST', '/api/dispatch/recommend', { emergencyId: e.id })).body;
  await openDispatch(page, server);
  await page.waitForSelector('[data-testid=recommended-id]');
  assert.equal(await text(page, '[data-testid=recommended-id]'), truth.recommended.ambulanceId);
  assert.equal(await text(page, '[data-testid=recommended-km]'), `${Number(truth.recommended.distanceKm.toFixed(2))} km`);
  assert.equal(await page.locator('[data-testid^=candidate-]').count(), truth.candidates.length);
  const route = page.locator('svg.schematic polyline[data-route-kind=preview]');
  await route.waitFor();
  const points = (await route.getAttribute('points')).trim().split(' ');
  assert.equal(points.length, truth.recommended.route.length, 'the drawn route has the stops the server returned');
  await shot(page, '07-dispatch-recommendation');
});

test('dispatch: complete lifecycle through the UI (assign, hospital, start, complete)', async ({ page, server, api }) => {
  const j = await junctions(api);
  const e = await make(api, j[5].id, 'High', 'Lifecycle');
  const truth = (await api('POST', '/api/dispatch/recommend', { emergencyId: e.id })).body.recommended;
  await openDispatch(page, server, e.id);
  await page.waitForSelector('[data-testid=confirm-assignment]');
  // cancelling the confirmation changes nothing
  await page.click('[data-testid=confirm-assignment]');
  await page.click('dialog[open] [data-testid=dialog-cancel]');
  assert.equal((await api('GET', `/api/emergencies/${e.id}`)).body.status, 'Pending');
  // confirming assigns the ambulance
  await page.click('[data-testid=confirm-assignment]');
  assert.match(await text(page, 'dialog[open]'), new RegExp(truth.ambulanceId));
  await confirmDialog(page);
  await page.waitForSelector('[data-testid=assigned-ambulance]');
  assert.equal(await text(page, '[data-testid=assigned-ambulance]'), truth.ambulanceId);
  const assigned = (await api('GET', `/api/emergencies/${e.id}`)).body;
  assert.equal(assigned.status, 'Assigned'); assert.equal(assigned.assignedAmbulanceId, truth.ambulanceId);
  assert.equal((await api('GET', '/api/ambulances')).body.ambulances.find((a) => a.id === truth.ambulanceId).status, 'Busy');
  await page.waitForSelector('svg.schematic polyline[data-route-kind=ambulance]');
  // hospital: starting is impossible before a destination is saved
  await page.waitForSelector('[data-testid^=hospital-]');
  assert.ok(await page.locator('[data-testid=start-trip]').isDisabled());
  const options = (await api('GET', `/api/hospitals?emergencyId=${e.id}`)).body.hospitals;
  const pick = options[1];
  await page.check(`[data-testid=hospital-${pick.id}]`, { force: true });
  await page.waitForSelector('svg.schematic polyline[data-route-kind=hospital]');
  await page.click('[data-testid=save-hospital]');
  await page.waitForFunction(() => !document.querySelector('[data-testid=start-trip]')?.disabled);
  assert.equal((await api('GET', `/api/emergencies/${e.id}`)).body.hospitalId, pick.id);
  // start the trip
  await page.click('[data-testid=start-trip]');
  await confirmDialog(page);
  await page.waitForSelector('[data-testid=complete-trip]');
  assert.equal((await api('GET', `/api/emergencies/${e.id}`)).body.status, 'En Route');
  assert.equal(await text(page, '[data-testid=destination]'), pick.name);
  await shot(page, '08-dispatch-en-route');
  // complete: the ambulance is released
  await page.click('[data-testid=complete-trip]');
  await confirmDialog(page);
  await page.waitForSelector('.banner.ok');
  assert.equal((await api('GET', `/api/emergencies/${e.id}`)).body.status, 'Completed');
  assert.equal((await api('GET', '/api/ambulances')).body.ambulances.find((a) => a.id === truth.ambulanceId).status, 'Available');
  assert.equal(await page.locator('[data-testid=complete-trip]').count(), 0);
});

test('dispatch: a busy ambulance is excluded from the next recommendation (checked against the API)', async ({ page, server, api }) => {
  const j = await junctions(api);
  const first = await make(api, j[0].id, 'High'); const second = await make(api, j[0].id, 'High');
  const rec1 = (await api('POST', '/api/dispatch/recommend', { emergencyId: first.id })).body.recommended.ambulanceId;
  await api('POST', '/api/dispatch/confirm', { emergencyId: first.id, ambulanceId: rec1 });
  await openDispatch(page, server, second.id);
  await page.waitForSelector('[data-testid=recommended-id]');
  assert.notEqual(await text(page, '[data-testid=recommended-id]'), rec1);
  assert.match(await text(page, '[data-testid=excluded]'), new RegExp(`${rec1} · Busy`));
  assert.equal(await page.locator(`[data-testid=candidate-${rec1}]`).count(), 0, 'a busy ambulance cannot be chosen');
  assert.equal(await text(page, '[data-testid=recommended-id]'), (await api('POST', '/api/dispatch/recommend', { emergencyId: second.id })).body.recommended.ambulanceId);
});

test('dispatch: only the next emergency can be dispatched; others show why', async ({ page, server, api }) => {
  const j = await junctions(api);
  const low = await make(api, j[0].id, 'Low'); const high = await make(api, j[1].id, 'High');
  await openDispatch(page, server, low.id);
  assert.match(await text(page, '[data-testid=console]'), /Waiting in the queue \(position 2\)/);
  assert.equal(await page.locator('[data-testid=confirm-assignment]').count(), 0);
  await page.click('[data-testid=select-next]');
  await page.waitForSelector('[data-testid=confirm-assignment]');
  assert.equal(await text(page, '[data-testid=console-id]'), high.id);
});

test('dispatch: when every ambulance is busy the page says so instead of inventing an answer', async ({ page, server, api }) => {
  const j = await junctions(api);
  const fleet = (await api('GET', '/api/ambulances')).body.ambulances;
  for (let i = 0; i < fleet.length; i++) {
    const e = await make(api, j[i % j.length].id, 'High');
    const best = (await api('POST', '/api/dispatch/recommend', { emergencyId: e.id })).body.recommended.ambulanceId;
    assert.equal((await api('POST', '/api/dispatch/confirm', { emergencyId: e.id, ambulanceId: best })).status, 200);
  }
  const waiting = await make(api, j[0].id, 'High', 'nobody free');
  await openDispatch(page, server, waiting.id);
  await page.waitForSelector('[data-testid=no-recommendation]');
  assert.match(await text(page, '[data-testid=no-recommendation]'), /all ambulances are busy/);
  assert.equal(await page.locator('[data-testid=confirm-assignment]').count(), 0);
  assert.equal(await page.locator('[data-testid=excluded] .chip').count(), fleet.length);
  await shot(page, '09-dispatch-none-available');
});

test('dispatch: a conflict reported by the server (changed elsewhere) is explained and the view refreshes', async ({ page, server, api }) => {
  const j = await junctions(api);
  const e = await make(api, j[2].id, 'High');
  await openDispatch(page, server, e.id);
  await page.waitForSelector('[data-testid=confirm-assignment]');
  // another dispatcher assigns the same emergency first
  const other = (await api('POST', '/api/dispatch/recommend', { emergencyId: e.id })).body.recommended.ambulanceId;
  await api('POST', '/api/dispatch/confirm', { emergencyId: e.id, ambulanceId: other });
  await page.click('[data-testid=confirm-assignment]');
  await confirmDialog(page);
  await page.waitForSelector('.toast.error');
  assert.match(await text(page, '.toast.error'), /already Assigned/);
  await page.waitForSelector('[data-testid=assigned-ambulance]');
  assert.equal(await text(page, '[data-testid=assigned-ambulance]'), other);
}, { allowConsole: ['409'] });

test('dispatch: diagram nodes open details, zoom works, road distances can be shown', async ({ page, server, api }) => {
  const j = await junctions(api);
  await make(api, j[0].id, 'High');
  await openDispatch(page, server);
  await page.waitForSelector('svg.schematic g.node');
  await page.locator('svg.schematic g.node').first().click();
  await page.waitForSelector('[data-testid=node-popover]');
  assert.match(await text(page, '[data-testid=node-popover]'), /N\d+/);
  const before = await page.locator('svg.schematic g.viewport').getAttribute('transform');
  await page.click('[data-testid=zoom-in]');
  assert.notEqual(await page.locator('svg.schematic g.viewport').getAttribute('transform'), before);
  await page.click('[data-testid=zoom-fit]');
  assert.equal(await page.locator('svg.schematic g.viewport').getAttribute('transform'), 'translate(0,0) scale(1)');
  assert.equal(await page.locator('svg.schematic .edge-label').count(), 0);
  await page.check('[data-testid=toggle-labels]', { force: true });
  assert.equal(await page.locator('svg.schematic .edge-label').count(), (await api('GET', '/api/map')).body.roads.length);
});

test('dispatch: works on a phone-sized screen', async ({ page, server, api }) => {
  const j = await junctions(api);
  await make(api, j[0].id, 'High');
  await openDispatch(page, server);
  await page.waitForSelector('[data-testid=recommended-id]');
  assert.equal(await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth), true, 'no horizontal scrolling');
  await shot(page, '10-dispatch-mobile');
}, { viewport: { width: 390, height: 844 } });


// ====================== records ======================
// Creates a mix of emergencies in different states using the real API.
async function seedMix(api) {
  const j = await junctions(api);
  const low = await make(api, j[0].id, 'Low', 'alpha low');
  const med = await make(api, j[1].id, 'Medium', 'bravo medium');
  const hi1 = await make(api, j[2].id, 'High', 'charlie high one');
  const hi2 = await make(api, j[3].id, 'High', 'delta high two');
  const best = (id) => api('POST', '/api/dispatch/recommend', { emergencyId: id }).then((r) => r.body.recommended.ambulanceId);
  await api('POST', '/api/dispatch/confirm', { emergencyId: hi1.id, ambulanceId: await best(hi1.id) });             // Assigned
  const hospital = (await api('GET', '/api/hospitals')).body.hospitals[0].id;
  await api('PUT', `/api/emergencies/${hi1.id}/hospital`, { hospitalId: hospital });
  await api('PATCH', `/api/emergencies/${hi1.id}/status`, { status: 'EnRoute' });                                   // En Route
  await api('POST', '/api/dispatch/confirm', { emergencyId: hi2.id, ambulanceId: await best(hi2.id) });             // Assigned
  return { low, med, hi1, hi2 };
}
const rowIds = (page) => page.locator('[data-testid=record-row]').evaluateAll((els) => els.map((e) => e.dataset.id));

test('records: empty state, then every emergency with its status, ambulance and hospital', async ({ page, server, api }) => {
  await page.goto(server.url + '/#/records');
  await page.waitForSelector('[data-testid=records]');
  assert.match(await text(page, '[data-testid=records]'), /No emergencies registered yet/);
  const { hi1 } = await seedMix(api);
  await page.click('#refresh-btn');
  await page.waitForSelector('[data-testid=record-row]');
  assert.equal(await page.locator('[data-testid=record-row]').count(), 4);
  assert.match(await text(page, '[data-testid=result-count]'), /4 of 4/);
  const row = page.locator(`[data-testid=record-row][data-id=${hi1.id}]`);
  const truth = (await api('GET', `/api/emergencies/${hi1.id}`)).body;
  const cells = await row.locator('td').allInnerTexts();
  assert.ok(cells[0].includes(hi1.id)); assert.ok(cells[3].includes('En Route'));
  assert.ok(cells[4].includes(truth.assignedAmbulanceId)); assert.ok(cells[5].includes(truth.hospitalName));
  await shot(page, '11-records');
});

test('records: the status filter is applied by the API; priority, search and sorting work on the result', async ({ page, server, api }) => {
  const { low, med, hi1, hi2 } = await seedMix(api);
  const requests = [];
  page.on('request', (r) => { if (r.url().includes('/api/emergencies?status=')) requests.push(decodeURIComponent(r.url())); });
  await page.goto(server.url + '/#/records');
  await page.waitForSelector('[data-testid=record-row]');
  await page.selectOption('[data-testid=filter-status]', 'Pending');
  await page.waitForFunction(() => document.querySelectorAll('[data-testid=record-row]').length === 2);
  assert.ok(requests.some((u) => u.endsWith('status=Pending')), 'the status filter was sent to the server');
  assert.deepEqual((await rowIds(page)).sort(), [low.id, med.id].sort());
  await page.selectOption('[data-testid=filter-status]', 'Assigned');
  await page.waitForFunction(() => document.querySelectorAll('[data-testid=record-row]').length === 1);
  assert.deepEqual(await rowIds(page), [hi2.id]);
  await page.selectOption('[data-testid=filter-status]', '');
  await page.waitForFunction(() => document.querySelectorAll('[data-testid=record-row]').length === 4);
  await page.selectOption('[data-testid=filter-priority]', 'High');
  assert.deepEqual((await rowIds(page)).sort(), [hi1.id, hi2.id].sort());
  await page.selectOption('[data-testid=filter-priority]', '');
  await page.fill('[data-testid=filter-search]', 'BRAVO');
  assert.deepEqual(await rowIds(page), [med.id]);
  await page.fill('[data-testid=filter-search]', 'zzz-nothing');
  assert.match(await text(page, '[data-testid=records]'), /No emergencies match these filters/);
  await page.click('[data-testid=filter-clear]');
  assert.equal(await page.locator('[data-testid=record-row]').count(), 4);
  await page.selectOption('[data-testid=filter-sort]', 'oldest');
  assert.deepEqual(await rowIds(page), [low.id, med.id, hi1.id, hi2.id]);
  await page.selectOption('[data-testid=filter-sort]', 'priority');
  assert.deepEqual((await rowIds(page)).slice(0, 2).sort(), [hi1.id, hi2.id].sort());
  assert.equal((await rowIds(page))[3], low.id);
  await page.selectOption('[data-testid=filter-sort]', 'queue');
  assert.equal((await rowIds(page))[0], med.id, 'waiting emergencies first (the only waiting ones are medium, then low)');
});

test('records: the details panel completes an en-route emergency (with confirmation) and releases the ambulance', async ({ page, server, api }) => {
  const { hi1 } = await seedMix(api);
  const ambulance = (await api('GET', `/api/emergencies/${hi1.id}`)).body.assignedAmbulanceId;
  await page.goto(server.url + `/#/records?open=${hi1.id}`);
  await page.waitForSelector('[data-testid=detail-panel]');
  assert.match(await text(page, '[data-testid=detail-panel]'), new RegExp(ambulance));
  await page.click('[data-testid=detail-complete]');
  await page.click('dialog[open] [data-testid=dialog-cancel]');           // cancel brings the panel back, nothing changed
  await page.waitForSelector('[data-testid=detail-complete]');
  assert.equal((await api('GET', `/api/emergencies/${hi1.id}`)).body.status, 'En Route');
  await page.click('[data-testid=detail-complete]');
  await confirmDialog(page);
  await page.waitForSelector('.toast.success');
  assert.equal((await api('GET', `/api/emergencies/${hi1.id}`)).body.status, 'Completed');
  assert.equal((await api('GET', '/api/ambulances')).body.ambulances.find((a) => a.id === ambulance).status, 'Available');
  await page.waitForFunction((id) => document.querySelector(`[data-testid=record-row][data-id=${id}] [data-status]`)?.dataset.status === 'Completed', hi1.id);
});

test('records: a phone-sized screen turns the table into cards without sideways scrolling', async ({ page, server, api }) => {
  await seedMix(api);
  await page.goto(server.url + '/#/records');
  await page.waitForSelector('[data-testid=record-row]');
  assert.equal(await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth), true);
  assert.equal(await page.locator('thead').evaluate((el) => el.getBoundingClientRect().right < 0 || getComputedStyle(el).position === 'absolute'), true);
  await shot(page, '12-records-mobile');
}, { viewport: { width: 390, height: 844 } });

// ====================== fleet ======================
test('fleet: shows every simulated ambulance from the API and the filters work', async ({ page, server, api }) => {
  const { hi1 } = await seedMix(api);
  const fleet = (await api('GET', '/api/ambulances')).body.ambulances;
  await page.goto(server.url + '/#/fleet');
  await page.waitForSelector('[data-testid=fleet-row]');
  assert.equal(await page.locator('[data-testid=fleet-row]').count(), fleet.length);
  for (const a of fleet) {
    const row = page.locator(`[data-testid=fleet-row][data-id=${a.id}]`);
    assert.ok((await row.innerText()).includes(a.status), `${a.id} shows ${a.status}`);
    assert.ok((await row.innerText()).includes(a.baseLocationName));
  }
  const busy = fleet.filter((a) => a.status === 'Busy').length;
  assert.ok(busy >= 2, 'the seed made two ambulances busy');
  await page.click('[data-testid=fleet-filter-Busy]');
  assert.equal(await page.locator('[data-testid=fleet-row]').count(), busy);
  await page.click('[data-testid=fleet-filter-Available]');
  assert.equal(await page.locator('[data-testid=fleet-row]').count(), fleet.length - busy);
  assert.match(await text(page, '.banner.info'), /simulated/i);
  await page.goto(server.url + '/#/fleet?status=Busy');
  await page.waitForSelector('[data-testid=fleet-row]');
  assert.equal(await page.locator('[data-testid=fleet-row]').count(), busy, 'the dashboard link opens the Busy filter');
  const link = page.locator('[data-testid=fleet-row] a').first();
  assert.match(await link.innerText(), /EM-\d+/);
  await shot(page, '13-fleet');
});

// ====================== hospitals ======================
test('hospitals: lists the data-file hospitals; distances for an emergency match the C++ API', async ({ page, server, api }) => {
  const hospitals = (await api('GET', '/api/hospitals')).body.hospitals;
  const j = await junctions(api);
  const e = await make(api, j[3].id, 'High', 'distance check');
  await page.goto(server.url + '/#/hospitals');
  await page.waitForSelector('[data-testid=hospital-card]');
  assert.equal(await page.locator('[data-testid=hospital-card]').count(), hospitals.length);
  assert.match(await text(page, '.banner.info'), /no information about beds/);
  assert.equal(await page.locator('[data-testid=hospital-km]').count(), 0, 'no distances without a selected emergency');
  await page.selectOption('[data-testid=hospital-emergency-select]', e.id);
  await page.waitForSelector('[data-testid=hospital-km]');
  const truth = (await api('GET', `/api/hospitals?emergencyId=${e.id}`)).body.hospitals;
  const ids = await page.locator('[data-testid=hospital-card]').evaluateAll((els) => els.map((x) => x.dataset.id));
  assert.deepEqual(ids, truth.map((h) => h.id), 'cards follow the server order (nearest first)');
  const shown = await page.locator('[data-testid=hospital-km]').allInnerTexts();
  assert.deepEqual(shown, truth.filter((h) => h.reachable).map((h) => `${Number(h.distanceKm.toFixed(2))} km`));
  assert.match(await text(page, '[data-testid=hospital-list]'), /Shortest road distance/);
  await shot(page, '14-hospitals');
});

// ====================== settings / about ======================
test('about: shows real data status, checks the connection and explains map support honestly', async ({ page, server, api }) => {
  const dash = (await api('GET', '/api/dashboard')).body;
  await page.goto(server.url + '/#/about');
  await page.waitForSelector('[data-testid=data-panel] .kv');
  assert.match(await text(page, '[data-testid=data-panel]'), /NOT verified/);
  assert.match(await text(page, '[data-testid=data-panel]'), new RegExp(`Locations\\s*${dash.counts.locations}`));
  assert.match(await text(page, '[data-testid=data-panel]'), /0 of \d+/);
  await page.click('[data-testid=check-connection]');
  await page.waitForFunction(() => /OK, answered in/.test(document.querySelector('[data-testid=connection-panel]').textContent));
  await page.click('[data-testid=check-map]');
  await page.waitForFunction(() => /Canvas map renderer is available|does not provide the 2D canvas/.test(document.querySelector('[data-testid=map-message]').textContent));
  assert.match(await text(page, '[data-testid=map-message]'), /Canvas map renderer/);
  await shot(page, '15-about');
}, { allowConsole: ['Failed to load resource', '404', 'MIME type'] });

test('about: refresh settings are saved in the browser and change the polling', async ({ page, server }) => {
  await page.goto(server.url + '/#/about');
  await page.waitForSelector('[data-testid=setting-auto]');
  await page.selectOption('[data-testid=setting-interval]', '10000');
  await page.uncheck('[data-testid=setting-auto]');
  assert.match(await text(page, '[data-testid=connection-panel]'), /manual only/);
  await page.reload();
  await page.waitForSelector('[data-testid=setting-auto]');
  assert.equal(await page.isChecked('[data-testid=setting-auto]'), false, 'the setting survives a reload');
  assert.equal(await page.inputValue('[data-testid=setting-interval]'), '10000');
});

test('about: resetting needs the typed word RESET and then clears the C++ state', async ({ page, server, api }) => {
  await seedMix(api);
  await page.goto(server.url + '/#/about');
  await page.waitForSelector('[data-testid=reset-simulation]');
  await page.click('[data-testid=reset-simulation]');
  await page.waitForSelector('dialog[open] [data-testid=typed-confirm-input]');
  assert.ok(await page.locator('dialog[open] [data-testid=dialog-confirm]').isDisabled());
  await page.fill('dialog[open] [data-testid=typed-confirm-input]', 'reset please');
  assert.ok(await page.locator('dialog[open] [data-testid=dialog-confirm]').isDisabled(), 'a wrong phrase keeps the button disabled');
  await page.click('dialog[open] [data-testid=dialog-cancel]');
  assert.equal((await api('GET', '/api/emergencies')).body.count, 4, 'cancelling deletes nothing');
  await page.click('[data-testid=reset-simulation]');
  await page.fill('dialog[open] [data-testid=typed-confirm-input]', 'RESET');
  await page.click('dialog[open] [data-testid=dialog-confirm]');
  await page.waitForSelector('.toast.success');
  assert.equal((await api('GET', '/api/emergencies')).body.count, 0);
  assert.equal((await api('GET', '/api/dashboard')).body.counts.ambulancesBusy, 0);
});


// ====================== accessibility, keyboard, responsiveness ======================
const PAGES = ['dashboard', 'dispatch', 'new', 'records', 'fleet', 'hospitals', 'about'];

test('a11y: every page has landmarks, one h1, unique ids and a name on every interactive control', async ({ page, server, api }) => {
  await seedMix(api);
  await page.goto(server.url + '/');
  assert.equal(await page.locator('html').getAttribute('lang'), 'en');
  for (const name of PAGES) {
    await page.goto(server.url + `/#/${name}`);
    await page.waitForSelector('#main > *');
    await page.waitForTimeout(250);
    const report = await page.evaluate(() => {
      const label = (el) => (el.getAttribute('aria-label') || '').trim() || (el.labels && [...el.labels].map((l) => l.textContent).join(' ').trim()) ||
        (el.getAttribute('aria-labelledby') && document.getElementById(el.getAttribute('aria-labelledby'))?.textContent.trim()) || (el.textContent || '').trim() || (el.getAttribute('title') || '').trim();
      const unnamed = [...document.querySelectorAll('button, a[href], input:not([type=hidden]), select, textarea, [role=button]')].filter((el) => !label(el)).map((el) => el.outerHTML.slice(0, 90));
      const ids = [...document.querySelectorAll('[id]')].map((e) => e.id); const dup = ids.filter((id, i) => ids.indexOf(id) !== i);
      return { unnamed, dup, h1: document.querySelectorAll('h1').length, main: document.querySelectorAll('main').length, nav: document.querySelectorAll('nav').length };
    });
    assert.deepEqual(report.unnamed, [], `${name}: controls without an accessible name`);
    assert.deepEqual(report.dup, [], `${name}: duplicate ids`);
    assert.equal(report.h1, 1, `${name}: exactly one h1`); assert.equal(report.main, 1); assert.ok(report.nav >= 1);
  }
});

test('keyboard: diagram nodes open with Enter, dialogs close with Escape, and focus stays inside an open dialog', async ({ page, server, api }) => {
  const j = await junctions(api); const e = await make(api, j[0].id, 'High');
  await openDispatch(page, server, e.id);
  await page.waitForSelector('svg.schematic g.node');
  await page.locator('svg.schematic g.node').first().focus();
  await page.keyboard.press('Enter');
  await page.waitForSelector('[data-testid=node-popover]');
  await page.waitForSelector('[data-testid=confirm-assignment]');
  await page.focus('[data-testid=confirm-assignment]');
  await page.keyboard.press('Enter');
  await page.waitForSelector('dialog[open]');
  // A native modal dialog keeps the page behind it inert: Tab cycles inside the dialog or leaves to the browser UI (body), never to the page behind.
  for (let i = 0; i < 6; i++) { await page.keyboard.press('Tab'); assert.equal(await page.evaluate(() => !!document.activeElement.closest('dialog[open]') || document.activeElement === document.body), true, 'focus never lands on the page behind the dialog'); }
  await page.keyboard.press('Escape');
  await page.waitForFunction(() => !document.querySelector('dialog[open]'));
  assert.equal((await api('GET', `/api/emergencies/${e.id}`)).body.status, 'Pending', 'Escape cancelled the assignment');
});

test('mobile: the menu opens as a drawer, navigates and closes (button, link, Escape)', async ({ page, server }) => {
  await page.goto(server.url + '/');
  await page.waitForSelector('[data-testid=stats]');
  assert.equal(await page.locator('#menu-btn').isVisible(), true);
  await page.click('#menu-btn');
  assert.equal(await page.locator('#menu-btn').getAttribute('aria-expanded'), 'true');
  await page.waitForFunction(() => document.getElementById('sidebar').getBoundingClientRect().left >= 0);   // wait for the slide-in
  await shot(page, '16-mobile-menu');
  await page.keyboard.press('Escape');
  await page.waitForFunction(() => document.getElementById('menu-btn').getAttribute('aria-expanded') === 'false');
  await page.click('#menu-btn'); await page.click('[data-testid=nav-fleet]');
  // Wait for the app to finish navigating (it sets the page title and closes the menu together). Waiting only for the
  // URL hash was a race: the hash changes before the app's hashchange handler has run.
  await page.waitForFunction(() => document.getElementById('page-title').textContent === 'Ambulance Fleet');
  assert.equal(await page.evaluate(() => location.hash), '#/fleet');
  assert.equal(await page.locator('#menu-btn').getAttribute('aria-expanded'), 'false');
  assert.equal(await text(page, '#page-title'), 'Ambulance Fleet');
}, { viewport: { width: 390, height: 844 } });

test('responsive: no page scrolls sideways at phone, tablet, laptop and desktop widths', async ({ page, server, api }) => {
  await seedMix(api);
  for (const [w, h] of [[390, 844], [768, 1024], [1024, 768], [1440, 900]]) {
    await page.setViewportSize({ width: w, height: h });
    for (const name of PAGES) {
      await page.goto(server.url + `/#/${name}`);
      await page.waitForSelector('#main > *');
      await page.waitForTimeout(200);
      const overflow = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
      assert.ok(overflow <= 0, `${name} at ${w}px overflows by ${overflow}px`);
    }
    await page.goto(server.url + '/#/dispatch'); await page.waitForTimeout(400); await shot(page, `17-dispatch-${w}`);
  }
});

// ====================== runner ======================
const server = await startServer();
const ok = await run(tests, { server, only: process.argv[2] });
await server.stop();
process.exit(ok ? 0 : 1);
