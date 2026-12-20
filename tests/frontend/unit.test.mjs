// Unit tests for the pure frontend modules (no browser needed). Run: node --test tests/frontend/
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { validateEmergencyForm, PRIORITIES, EMERGENCY_TYPES } from '../../frontend/js/validate.js';
import { computeLayout } from '../../frontend/js/layout.js';
import { api, ApiError } from '../../frontend/js/api.js';
import { buildWayChains } from '../../frontend/js/mapview.js';

// ---------------- validate.js ----------------
const rules = { locationIds: ['N01', 'N02'], maxLength: 20 };

test('validate: a correct form passes and is trimmed', () => {
  const r = validateEmergencyForm({ locationId: ' N01 ', description: '  car crash  ', priority: 'High', emergencyType: 'General' }, rules);
  assert.equal(r.valid, true);
  assert.deepEqual(r.clean, { locationId: 'N01', description: 'car crash', priority: 'High', emergencyType: 'General' });
});
test('validate: every field is required', () => {
  const r = validateEmergencyForm({}, rules);
  assert.equal(r.valid, false);
  assert.deepEqual(Object.keys(r.errors).sort(), ['description', 'emergencyType', 'locationId', 'priority']);
});
test('validate: whitespace-only description is rejected', () => {
  assert.ok(validateEmergencyForm({ locationId: 'N01', description: '    ', priority: 'Low', emergencyType: 'General' }, rules).errors.description);
});
test('validate: description length limit comes from the rules (the server value)', () => {
  assert.equal(validateEmergencyForm({ locationId: 'N01', description: 'x'.repeat(20), priority: 'Low', emergencyType: 'General' }, rules).valid, true);
  assert.ok(validateEmergencyForm({ locationId: 'N01', description: 'x'.repeat(21), priority: 'Low', emergencyType: 'General' }, rules).errors.description);
});
test('validate: unknown location and invalid priority are rejected', () => {
  const r = validateEmergencyForm({ locationId: 'ZZZ', description: 'ok', priority: 'urgent', emergencyType: 'Other' }, rules);
  assert.ok(r.errors.locationId); assert.ok(r.errors.priority);
  assert.deepEqual(PRIORITIES, ['High', 'Medium', 'Low']);
  assert.deepEqual(EMERGENCY_TYPES, ['General', 'Cardiac', 'Respiratory']);
  assert.ok(r.errors.emergencyType);
});

// ---------------- layout.js ----------------
const map = JSON.parse(readFileSync(new URL('../../data/map.json', import.meta.url)));
const nodes = map.locations.map((l) => ({ id: l.id }));
const edges = map.roads.map((r) => ({ from: r.from, to: r.to, distanceKm: r.distanceKm }));

test('layout: deterministic, finite and inside the drawing area', () => {
  const a = computeLayout(nodes, edges, { width: 1000, height: 700, padding: 60 });
  const b = computeLayout(nodes, edges, { width: 1000, height: 700, padding: 60 });
  assert.equal(a.size, nodes.length);
  for (const [id, p] of a) {
    assert.deepEqual(p, b.get(id));
    assert.ok(Number.isFinite(p.x) && Number.isFinite(p.y));
    assert.ok(p.x >= 59 && p.x <= 941 && p.y >= 59 && p.y <= 641, `${id} inside bounds`);
  }
});
test('layout: no two locations sit on top of each other', () => {
  const pos = [...computeLayout(nodes, edges).values()];
  let min = Infinity;
  for (let i = 0; i < pos.length; i++) for (let j = i + 1; j < pos.length; j++) min = Math.min(min, Math.hypot(pos[i].x - pos[j].x, pos[i].y - pos[j].y));
  assert.ok(min > 20, `closest pair is ${min.toFixed(1)}px apart`);
});
test('layout: connected locations end up closer than unconnected ones on average', () => {
  const p = computeLayout(nodes, edges);
  const linked = new Set(edges.map((e) => [e.from, e.to].sort().join('|')));
  let near = 0, nearN = 0, far = 0, farN = 0;
  for (let i = 0; i < nodes.length; i++) for (let j = i + 1; j < nodes.length; j++) {
    const d = Math.hypot(p.get(nodes[i].id).x - p.get(nodes[j].id).x, p.get(nodes[i].id).y - p.get(nodes[j].id).y);
    if (linked.has([nodes[i].id, nodes[j].id].sort().join('|'))) { near += d; nearN++; } else { far += d; farN++; }
  }
  assert.ok(near / nearN < far / farN);
});
test('layout: empty, single node and an isolated node work', () => {
  assert.equal(computeLayout([], []).size, 0);
  assert.equal(computeLayout([{ id: 'A' }], []).size, 1);
  const withIsolated = computeLayout([{ id: 'A' }, { id: 'B' }, { id: 'LONE' }], [{ from: 'A', to: 'B', distanceKm: 2 }]);
  assert.equal(withIsolated.size, 3);
  for (const p of withIsolated.values()) assert.ok(Number.isFinite(p.x) && Number.isFinite(p.y));
});

// ---------------- vector map road-name geometry ----------------
test('mapview: contiguous OSM way segments are combined into a named-road label chain', () => {
  const chains = buildWayChains([
    [0, 1, 0, 0, 0, true, 0.12, 4],
    [1, 2, 1, 0, 0, true, 0.18, 4],
    [2, 3, 2, 0, 0, true, 0.21, 4]
  ]);
  assert.equal(chains.length, 1);
  assert.deepEqual(chains[0].map((part) => part.vertex), [0, 1, 2, 3]);
  assert.equal(chains[0].reduce((sum, part) => sum + part.distanceKm, 0), 0.51);
});
test('mapview: reverse-direction OSM segments still form one visual road chain', () => {
  const chains = buildWayChains([
    [1, 0, 0, 0, 0, false, 0.1, 7],
    [2, 1, 1, 0, 0, false, 0.2, 7]
  ]);
  assert.equal(chains.length, 1);
  assert.equal(chains[0].length, 3);
  assert.deepEqual(new Set(chains[0].map((part) => part.vertex)), new Set([0, 1, 2]));
});

// ---------------- api.js (fetch is replaced by a recorder) ----------------
function mockFetch(handler) {
  const calls = [];
  globalThis.fetch = async (url, options) => { calls.push({ url, options }); return handler(url, options); };
  return calls;
}
const jsonResponse = (status, body) => ({ ok: status >= 200 && status < 300, status, text: async () => (body === undefined ? '' : JSON.stringify(body)) });

test('api: successful JSON responses are returned as objects', async () => {
  mockFetch(() => jsonResponse(200, { status: 'ok' }));
  assert.deepEqual(await api.health(), { status: 'ok' });
});
test('api: error answers become ApiError with the server code and message', async () => {
  mockFetch(() => jsonResponse(409, { error: { code: 'AMBULANCE_BUSY', message: 'AMB-02 is busy.' } }));
  await assert.rejects(api.confirm('EM-0001', 'AMB-02'), (e) => e instanceof ApiError && e.status === 409 && e.code === 'AMBULANCE_BUSY' && e.message === 'AMB-02 is busy.' && e.network === false);
});
test('api: no connection is reported as a NETWORK error', async () => {
  mockFetch(() => { throw new TypeError('Failed to fetch'); });
  await assert.rejects(api.dashboard(), (e) => e instanceof ApiError && e.code === 'NETWORK' && e.network === true && e.status === 0);
});
test('api: an aborted request is reported as TIMEOUT', async () => {
  mockFetch(() => { const e = new Error('aborted'); e.name = 'AbortError'; throw e; });
  await assert.rejects(api.dashboard(), (e) => e.code === 'TIMEOUT' && e.network === true);
});
test('api: unreadable bodies are handled (error page, empty body)', async () => {
  mockFetch(() => ({ ok: false, status: 500, text: async () => '<html>oops</html>' }));
  await assert.rejects(api.dashboard(), (e) => e.status === 500 && e.code === 'HTTP_500');
  mockFetch(() => ({ ok: true, status: 200, text: async () => 'not json' }));
  await assert.rejects(api.dashboard(), (e) => e.code === 'BAD_RESPONSE');
});
test('api: requests use the right method, URL and JSON body', async () => {
  const calls = mockFetch(() => jsonResponse(200, {}));
  await api.createEmergency({ locationId: 'N01', description: 'x', priority: 'High' });
  await api.recommend(); await api.recommend('EM-0001');
  await api.confirm('EM-0001', 'AMB-01');
  await api.selectHospital('EM-0001', 'H01');
  await api.updateStatus('EM-0001', 'EnRoute');
  await api.hospitals('EM-0001'); await api.emergencies('En Route'); await api.route('N1', 'N 2'); await api.reset();
  const seen = calls.map((c) => `${c.options.method} ${c.url} ${c.options.body || ''}`);
  assert.deepEqual(seen, [
    'POST /api/emergencies {"locationId":"N01","description":"x","priority":"High"}',
    'POST /api/dispatch/recommend {}',
    'POST /api/dispatch/recommend {"emergencyId":"EM-0001"}',
    'POST /api/dispatch/confirm {"emergencyId":"EM-0001","ambulanceId":"AMB-01"}',
    'PUT /api/emergencies/EM-0001/hospital {"hospitalId":"H01"}',
    'PATCH /api/emergencies/EM-0001/status {"status":"EnRoute"}',
    'GET /api/hospitals?emergencyId=EM-0001 ',
    'GET /api/emergencies?status=En%20Route ',
    'GET /api/routes?from=N1&to=N%202 ',
    'POST /api/admin/reset {"confirm":true}'
  ]);
  assert.equal(calls[0].options.headers['Content-Type'], 'application/json');
  assert.equal(calls[6].options.headers['Content-Type'], undefined);
});

// ---------------- geo.js ----------------
import { isMappable, isVerified, splitLocations, routeDrawable, groupAmbulancesByBase, emergencyPins, typeLabel } from '../../frontend/js/geo.js';

test('geo: any real in-range coordinate can be shown, while verification remains separate', () => {
  assert.equal(isMappable({ verified: true, latitude: 30.1, longitude: 67.0 }), true);
  assert.equal(isMappable({ verified: false, latitude: 30.1, longitude: 67.0 }), true, 'unverified points remain visible with a warning');
  assert.equal(isVerified({ verified: false, latitude: 30.1, longitude: 67.0 }), false);
  assert.equal(isVerified({ verified: true, latitude: 30.1, longitude: 67.0 }), true);
  assert.equal(isMappable({ verified: true, latitude: null, longitude: null }), false, 'no coordinates');
  assert.equal(isMappable({ verified: true, latitude: 30.1 }), false, 'one coordinate only');
  assert.equal(isMappable({ verified: true, latitude: '30.1', longitude: '67' }), false, 'text, not numbers');
  assert.equal(isMappable({ verified: true, latitude: 95, longitude: 67 }), false, 'latitude out of range');
  assert.equal(isMappable({ verified: true, latitude: NaN, longitude: 67 }), false);
  assert.equal(isMappable(null), false);
});
test('geo: all supplied ResQ anchor coordinates are displayed but remain unverified', () => {
  const { mappable, unmapped } = splitLocations(map.locations);
  assert.equal(mappable.length, map.locations.length);
  assert.equal(unmapped.length, 0);
  assert.ok(mappable.every((location) => location.verified === false));
});
test('geo: route coordinates are drawable when present, even if not field-verified', () => {
  const byId = new Map([['A', { verified: true, latitude: 1, longitude: 1 }], ['B', { verified: true, latitude: 2, longitude: 2 }], ['C', { verified: false, latitude: 3, longitude: 3 }], ['D', { verified: false, latitude: null, longitude: null }]]);
  assert.equal(routeDrawable(['A', 'B'], byId), true);
  assert.equal(routeDrawable(['A', 'B', 'C'], byId), true);
  assert.equal(routeDrawable(['A', 'B', 'D'], byId), false);
  assert.equal(routeDrawable(['A', 'ZZ'], byId), false);
  assert.equal(routeDrawable([], byId), false);
});
test('geo: ambulances are grouped at their base by status; completed emergencies get no pin', () => {
  const groups = groupAmbulancesByBase([{ id: 'A1', baseLocationId: 'N1', status: 'Available' }, { id: 'A2', baseLocationId: 'N1', status: 'Busy' }, { id: 'A3', baseLocationId: 'N2', status: 'Available' }]);
  assert.deepEqual(groups.get('N1').available.map((a) => a.id), ['A1']);
  assert.deepEqual(groups.get('N1').busy.map((a) => a.id), ['A2']);
  assert.equal(groups.get('N2').busy.length, 0);
  assert.deepEqual(emergencyPins([{ id: 'E1', status: 'Pending' }, { id: 'E2', status: 'Completed' }, { id: 'E3', status: 'En Route' }]).map((e) => e.id), ['E1', 'E3']);
  assert.equal(typeLabel('AmbulanceBase'), 'Ambulance base');
});

// ---------------- traceplayer.js (replays the REAL backend trace) ----------------
import { stateAt, describeEvent, createPlayer } from '../../frontend/js/traceplayer.js';
import { trafficStyle } from '../../frontend/js/web.js';
import { pickupLocations } from '../../frontend/js/geo.js';

const sampleTrace = { source: 'S', target: 'T', events: [
  { step: 0, type: 'start', vertex: 'S', costAfter: 0 },
  { step: 1, type: 'visit', vertex: 'S', costAfter: 0 },
  { step: 2, type: 'examine', vertex: 'S', neighbour: 'M', roadId: 0, costBefore: null, costAfter: 1 },
  { step: 3, type: 'relax', vertex: 'S', neighbour: 'M', roadId: 0, costBefore: null, costAfter: 1 },
  { step: 4, type: 'blocked', vertex: 'S', neighbour: 'X', roadId: 2 },
  { step: 5, type: 'visit', vertex: 'M', costAfter: 1 },
  { step: 6, type: 'examine', vertex: 'M', neighbour: 'S', roadId: 0, costBefore: 0, costAfter: 2 },
  { step: 7, type: 'reject', vertex: 'M', neighbour: 'S', roadId: 0, costBefore: 0, costAfter: 2 },
  { step: 8, type: 'finish', vertex: 'T', costAfter: null }
] };

test('traceplayer: step 0 is empty and the end state has everything', () => {
  const none = stateAt(sampleTrace, 0);
  assert.equal(none.visited.size, 0); assert.equal(none.current, null); assert.equal(none.finished, false);
  const all = stateAt(sampleTrace, 99);
  assert.equal(all.steps, 9); assert.equal(all.finished, true);
  assert.deepEqual([...all.visited], ['S', 'M']);
  assert.deepEqual(all.visitOrder, ['S', 'M']);
});
test('traceplayer: relax updates cost/previous, reject and blocked are tracked separately', () => {
  const s = stateAt(sampleTrace, 8);
  assert.equal(s.cost.get('M'), 1); assert.equal(s.previous.get('M'), 'S');
  assert.ok(s.relaxedRoads.has(0)); assert.ok(s.blockedRoads.has(2)); assert.ok(s.rejectedRoads.has(0));
  assert.ok(!s.relaxedRoads.has(2));
});
test('traceplayer: partial replay only applies the first n events', () => {
  const s = stateAt(sampleTrace, 4);
  assert.equal(s.cost.get('M'), 1); assert.equal(s.visited.has('M'), false); assert.equal(s.current.type, 'relax');
});
test('traceplayer: bad input is safe', () => {
  assert.equal(stateAt(null, 5).total, 0);
  assert.equal(stateAt({ events: [] }, -3).steps, 0);
  assert.equal(stateAt(sampleTrace, NaN).steps, 0);
});
test('traceplayer: describeEvent gives a sentence for every event type', () => {
  for (const e of sampleTrace.events) assert.ok(describeEvent(e).length > 5);
  assert.ok(describeEvent(null).includes('Play'));
  assert.ok(describeEvent({ type: 'finish', vertex: 'T', costAfter: null }).includes('NOT'));
});
test('traceplayer: player step / back / replay / pause with a fake timer', () => {
  let tick = null; const seen = [];
  const player = createPlayer(3, (n) => seen.push(n), { setTimer: (fn) => { tick = fn; return 1; }, clearTimer: () => { tick = null; } });
  player.step(); player.step(); assert.equal(player.steps, 2);
  player.back(); assert.equal(player.steps, 1);
  player.play(); assert.equal(player.playing, true);
  tick(); assert.equal(player.steps, 2); tick(); assert.equal(player.steps, 3);
  assert.equal(player.playing, false);               // stops by itself at the end
  player.replay(); assert.equal(player.steps, 0); assert.equal(player.playing, true);
  player.pause(); assert.equal(player.playing, false);
  player.setTotal(0); player.play(); assert.equal(player.playing, false);   // nothing to play
});
test('web: traffic colours (amber moderate, red heavy, dashed red blocked)', () => {
  assert.equal(trafficStyle('Moderate').color, '#F5B942');
  assert.equal(trafficStyle('Heavy').color, '#FF414D');
  assert.equal(trafficStyle('Blocked').dash !== null, true);
  assert.equal(trafficStyle('Clear').color, '#3a4a63');
});
test('geo: hospitals and ambulance bases are never pickup areas', () => {
  const list = pickupLocations([{ id: 'a', type: 'Hospital' }, { id: 'b', type: 'AmbulanceBase' }, { id: 'c', type: 'PickupArea' }, { id: 'd', type: 'Landmark' }]);
  assert.deepEqual(list.map((l) => l.id), ['c', 'd']);
});

// ---------------- journey.js (words and coordinates for the ambulance journey) ----------------
import { PHASE_LABEL, legForPhase, markerPoint, journeyText, clockText } from '../../frontend/js/journey.js';

test('journey: the four status labels match the phases the server sends', () => {
  assert.equal(PHASE_LABEL.ToIncident, 'En route to emergency');
  assert.equal(PHASE_LABEL.AtIncident, 'Emergency reached — patient picked up');
  assert.equal(PHASE_LABEL.ToHospital, 'En route to hospital');
  assert.equal(PHASE_LABEL.Completed, 'Patient delivered — journey completed');
});
test('journey: stage 1 uses the ambulance route, stage 2 (from the pickup on) the hospital route', () => {
  assert.equal(legForPhase('NotStarted'), 'ambulance');
  assert.equal(legForPhase('ToIncident'), 'ambulance');
  assert.equal(legForPhase('AtIncident'), 'hospital');
  assert.equal(legForPhase('ToHospital'), 'hospital');
  assert.equal(legForPhase('Completed'), 'hospital');
});
test('journey: markerPoint moves along a road and sits exactly on nodes', () => {
  const pos = new Map([['A', { x: 0, y: 0 }], ['B', { x: 100, y: 50 }]]);
  assert.deepEqual(markerPoint(pos, { from: { id: 'A' }, to: { id: 'B' }, fraction: 0.5 }), { x: 50, y: 25 });
  assert.deepEqual(markerPoint(pos, { from: { id: 'A' }, to: { id: 'B' }, fraction: 0 }), { x: 0, y: 0 });
  assert.deepEqual(markerPoint(pos, { from: { id: 'A' }, to: { id: 'B' }, fraction: 1 }), { x: 100, y: 50 });
  assert.deepEqual(markerPoint(pos, { atLocation: { id: 'B' }, from: { id: 'A' }, to: { id: 'B' }, fraction: 0.2 }), { x: 100, y: 50 });
  assert.deepEqual(markerPoint(pos, { from: { id: 'A' }, to: { id: 'B' }, fraction: 7 }), { x: 100, y: 50 });   // clamped
});
test('journey: markerPoint is safe with missing data', () => {
  const pos = new Map([['A', { x: 1, y: 2 }]]);
  assert.equal(markerPoint(pos, null), null);
  assert.equal(markerPoint(null, { atLocation: { id: 'A' } }), null);
  assert.equal(markerPoint(pos, { from: { id: 'A' }, to: { id: 'ZZ' }, fraction: 0.5 }), null);
});
test('journey: journeyText says where the ambulance is, where it goes and how far it got', () => {
  const e = { status: 'En Route', assignedAmbulanceId: 'AMB-01' };
  const names = { pickup: 'Pickup 7', hospital: 'Hospital 2' };
  const mid = journeyText(e, { phase: 'ToIncident', percent: 40, position: { from: { name: 'N10' }, to: { name: 'N17' }, fraction: 0.5 } }, names);
  assert.equal(mid.label, 'En route to emergency');
  assert.match(mid.where, /between N10 and N17 \(50%/);
  assert.match(mid.going, /Pickup 7/);
  assert.equal(mid.percent, 40);
  const pick = journeyText(e, { phase: 'AtIncident', percent: 60, position: { atLocation: { name: 'Pickup 7' } } }, names);
  assert.equal(pick.label, 'Emergency reached — patient picked up');
  assert.match(pick.where, /is at Pickup 7/);
  const done = journeyText({ ...e, status: 'Completed' }, { phase: 'Completed', percent: 100, position: { atLocation: { name: 'Hospital 2' } } }, names);
  assert.equal(done.label, 'Patient delivered — journey completed');
  assert.equal(done.active, false);
});
test('journey: nothing to show before an ambulance is dispatched', () => {
  assert.equal(journeyText(null, null, {}).active, false);
  assert.match(journeyText({ status: 'Pending' }, null, {}).label, /No ambulance/);
});
test('journey: clock text for running and paused', () => {
  assert.equal(clockText({ paused: true, timeScale: 10 }), 'Simulation paused');
  assert.match(clockText({ paused: false, timeScale: 30 }), /running.*30×/);
  assert.equal(clockText(null), '');
});

// ---------------- stage colours (stage 1 vs stage 2 of the journey) ----------------
import { STAGE_THEME, stageTheme } from '../../frontend/js/web.js';
test('web: the two Dijkstra stages use different colours', () => {
  const a = stageTheme('ambulance'), h = stageTheme('hospital');
  assert.notEqual(a.explore, h.explore);
  assert.notEqual(a.route, h.route);
  assert.equal(a.explore, '#39FF88'); assert.equal(a.route, '#36B9FF');   // stage 1: green + blue
  assert.equal(h.explore, '#B388FF'); assert.equal(h.route, '#22C55E');   // stage 2: violet + green
  assert.deepEqual(stageTheme('anything-else'), STAGE_THEME.ambulance);   // safe default
  assert.match(h.name, /hospital/i);
});
test('journey: remaining simulated minutes are shown while the trip is active', () => {
  const e = { status: 'En Route', assignedAmbulanceId: 'AMB-01' };
  const t = journeyText(e, { phase: 'ToHospital', percent: 70, remainingMinutes: 2.34, position: { atLocation: { name: 'X' } } }, { pickup: 'P', hospital: 'H' });
  assert.match(t.going, /about 2\.3 min left/);
  const done = journeyText({ ...e, status: 'Completed' }, { phase: 'Completed', percent: 100, remainingMinutes: 0, position: {} }, { pickup: 'P', hospital: 'H' });
  assert.doesNotMatch(done.going, /min left/);
});
