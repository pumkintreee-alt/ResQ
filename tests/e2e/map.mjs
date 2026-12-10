// Tests of the Leaflet/OpenStreetMap code path using a FAKE `window.L` that records calls.
// The datasets used here are TEST-ONLY (made-up coordinates written to a temp folder); the project data is untouched.
// This checks ResQ's own logic (what is drawn, what is skipped, fallbacks), NOT real Leaflet behaviour.
//   RESQ_SERVER_BIN=... PLAYWRIGHT_DIR=... node tests/e2e/map.mjs
import assert from 'node:assert/strict';
import { readFileSync, writeFileSync, mkdirSync, copyFileSync, rmSync } from 'node:fs';
import path from 'node:path';
import { startServer, run, shot, root } from './lib.mjs';

// ---- build test datasets ----
const source = JSON.parse(readFileSync(path.join(root, 'data/map.json'), 'utf8'));
function makeDataset(name, isVerified) {
  const dir = `/tmp/resq_map_data_${name}`;
  rmSync(dir, { recursive: true, force: true }); mkdirSync(dir, { recursive: true });
  for (const f of ['hospitals.json', 'ambulances.json']) copyFileSync(path.join(root, 'data', f), path.join(dir, f));
  const map = structuredClone(source);
  map.locations.forEach((l, i) => { if (isVerified(i)) { l.latitude = 30.0 + i * 0.01; l.longitude = 67.0 + (i % 5) * 0.01; l.verified = true; } });
  writeFileSync(path.join(dir, 'map.json'), JSON.stringify(map));
  return { dir, map };
}
const all = makeDataset('all', () => true);
const some = makeDataset('some', (i) => i % 2 === 0);   // every second location is verified

// ---- the fake Leaflet (runs in the browser before the app loads) ----
const FAKE_LEAFLET = () => {
  const log = { maps: 0, tiles: [], markers: [], polylines: [], tooltips: [], removed: 0, fit: 0 };
  window.__leaflet = log;
  const group = () => { const members = []; return { addTo() { return this; }, clearLayers() { members.length = 0; }, eachLayer(fn) { members.forEach(fn); }, _add(x) { members.push(x); } }; };
  window.L = {
    map(el) { log.maps++; el.dataset.fakeLeaflet = '1'; return { setView() { return this; }, fitBounds() { log.fit++; }, zoomIn() {}, zoomOut() {}, invalidateSize() {}, remove() { log.removed++; } }; },
    tileLayer(url, options) { const t = { addTo() { return this; }, on() {} }; log.tiles.push({ url, attribution: options.attribution }); return t; },
    layerGroup() { return group(); },
    divIcon(o) { return o; },
    latLngBounds(points) { return points; },
    marker(latlng, options) { const m = { latlng, className: options.icon.html.className, bindPopup() { return m; }, on() {}, addTo(g) { g._add(m); log.markers.push({ latlng, className: m.className }); return m; }, getLatLng() { return { lat: latlng[0], lng: latlng[1] }; } }; return m; },
    polyline(latlngs, options) { const p = { bindTooltip(text) { log.tooltips.push(text); return p; }, addTo(g) { g._add(p); log.polylines.push({ latlngs, color: options.color, dash: options.dashArray }); return p; } }; return p; }
  };
};

const text = async (page, sel) => (await page.locator(sel).first().innerText()).trim();
const makeEmergency = async (api, location, priority = 'High') => (await api('POST', '/api/emergencies', { locationId: location, description: 'map test', priority })).body;
const ids = (list) => list.map((l) => l.id);

// ================= every location verified =================
const testsAll = [];
const testAll = (name, fn, o = {}) => testsAll.push({ name, fn, ...o });

testAll('map: with verified coordinates the real map is used with OpenStreetMap tiles and attribution', async ({ page, server }) => {
  await page.addInitScript(FAKE_LEAFLET);
  await page.goto(server.url + '/#/dispatch');
  await page.waitForSelector('[data-testid=leaflet-map]');
  assert.equal(await page.locator('[data-testid=mode-map]').isDisabled(), false);
  assert.match(await text(page, '[data-testid=map-title]'), /OpenStreetMap/);
  const log = await page.evaluate(() => window.__leaflet);
  assert.equal(log.tiles.length, 1);
  assert.equal(log.tiles[0].url, 'https://tile.openstreetmap.org/{z}/{x}/{y}.png');
  assert.match(log.tiles[0].attribution, /OpenStreetMap/);
  assert.match(await text(page, '[data-testid=map-notices]'), /simulated positions, not real-time tracking/);
  assert.equal(await page.locator('[data-testid=diagram-notice]').count(), 0);
});

testAll('map: every verified location gets exactly one marker at its dataset coordinates (nothing invented)', async ({ page, server }) => {
  await page.addInitScript(FAKE_LEAFLET);
  await page.goto(server.url + '/#/dispatch');
  await page.waitForSelector('[data-testid=leaflet-map]');
  await page.waitForFunction(() => window.__leaflet.markers.length > 0);
  const markers = (await page.evaluate(() => window.__leaflet.markers));
  const expected = all.map.locations.map((l) => `${l.latitude},${l.longitude}`).sort();
  assert.deepEqual(markers.map((m) => m.latlng.join(',')).sort(), expected);
  assert.equal(markers.filter((m) => m.className.includes('mk-hospital')).length, all.map.locations.filter((l) => l.type === 'Hospital').length);
  const roads = await page.evaluate(() => window.__leaflet.polylines);
  assert.equal(roads.length, all.map.roads.length, 'one line per road of the dataset');
});

testAll('map: the route drawn is exactly the list of stops returned by the C++ server', async ({ page, server, api }) => {
  const e = await makeEmergency(api, all.map.locations.find((l) => l.type === 'Junction').id);
  const truth = (await api('POST', '/api/dispatch/recommend', { emergencyId: e.id })).body.recommended.route.map((s) => s.id);
  await page.addInitScript(FAKE_LEAFLET);
  await page.goto(server.url + `/#/dispatch?e=${e.id}`);
  await page.waitForSelector('[data-testid=recommended-id]');
  await page.waitForFunction(() => window.__leaflet.polylines.some((p) => p.dash));
  const preview = (await page.evaluate(() => window.__leaflet.polylines)).filter((p) => p.dash).pop();
  const coord = new Map(all.map.locations.map((l) => [l.id, [l.latitude, l.longitude]]));
  assert.deepEqual(preview.latlngs, truth.map((id) => coord.get(id)));
  assert.equal(await page.locator('[data-testid=route-skipped-notice]').count(), 0);
  await page.click('[data-testid=mode-diagram]');
  await page.waitForSelector('[data-testid=schematic-map]');
  assert.ok((await page.evaluate(() => window.__leaflet.removed)) >= 1, 'the map was destroyed when switching to the diagram');
  await page.click('[data-testid=mode-map]');
  await page.waitForSelector('[data-testid=leaflet-map]');
});

testAll('map: if Leaflet is not installed the page explains it and shows the diagram instead', async ({ page, server }) => {
  await page.goto(server.url + '/#/dispatch');   // no fake Leaflet, and frontend/vendor/leaflet is empty
  await page.waitForSelector('[data-testid=schematic-map]');
  assert.match(await text(page, '.toast.info'), /Real map unavailable/);
  assert.match(await text(page, '[data-testid=diagram-notice]'), /not geographic/);
}, { allowConsole: ['Failed to load resource', '404', 'MIME type'] });

// ================= only some locations verified =================
const testsSome = [];
const testSome = (name, fn, o = {}) => testsSome.push({ name, fn, ...o });

testSome('map: unverified locations are NOT drawn on the map and the page says so', async ({ page, server }) => {
  await page.addInitScript(FAKE_LEAFLET);
  await page.goto(server.url + '/#/dispatch');
  await page.waitForSelector('[data-testid=leaflet-map]');
  await page.waitForFunction(() => window.__leaflet.markers.length > 0);
  const verified = some.map.locations.filter((l) => l.verified);
  const markers = await page.evaluate(() => window.__leaflet.markers);
  assert.equal(markers.length, verified.length);
  assert.deepEqual(markers.map((m) => m.latlng.join(',')).sort(), verified.map((l) => `${l.latitude},${l.longitude}`).sort());
  const unverified = some.map.locations.length - verified.length;
  assert.match(await text(page, '[data-testid=map-notices]'), new RegExp(`${unverified} location\\(s\\) without verified coordinates`));
  const roads = await page.evaluate(() => window.__leaflet.polylines);
  const verifiedIds = new Set(ids(verified));
  assert.equal(roads.length, some.map.roads.filter((r) => verifiedIds.has(r.from) && verifiedIds.has(r.to)).length, 'only roads between two verified locations');
});

testSome('map: a route through an unverified location is not drawn on the map, with an explanation; the diagram still shows it', async ({ page, server, api }) => {
  const verifiedIds = new Set(ids(some.map.locations.filter((l) => l.verified)));
  let chosen = null;
  for (const loc of some.map.locations.filter((l) => l.type === 'Junction')) {   // find an emergency whose recommended route crosses an unverified location
    const e = await makeEmergency(api, loc.id);
    const rec = (await api('POST', '/api/dispatch/recommend', { emergencyId: e.id })).body.recommended;
    if (rec.route.some((s) => !verifiedIds.has(s.id))) { chosen = e; break; }
    await api('POST', '/api/admin/reset', { confirm: true });
  }
  assert.ok(chosen, 'found an emergency with a route through an unverified location');
  await page.addInitScript(FAKE_LEAFLET);
  await page.goto(server.url + `/#/dispatch?e=${chosen.id}`);
  await page.waitForSelector('[data-testid=recommended-id]');
  await page.waitForSelector('[data-testid=route-skipped-notice]');
  assert.equal((await page.evaluate(() => window.__leaflet.polylines)).filter((p) => p.dash).length, 0, 'no preview route was drawn on the map');
  await page.click('[data-testid=mode-diagram]');
  await page.waitForSelector('svg.schematic polyline[data-route-kind=preview]');
});

const serverAll = await startServer({ port: 18091, dataDir: all.dir, stateDir: '/tmp/resq_e2e_state_all' });
const okAll = await run(testsAll, { server: serverAll, only: process.argv[2] });
await serverAll.stop();
const serverSome = await startServer({ port: 18092, dataDir: some.dir, stateDir: '/tmp/resq_e2e_state_some' });
const okSome = await run(testsSome, { server: serverSome, only: process.argv[2] });
await serverSome.stop();
process.exit(okAll && okSome ? 0 : 1);
