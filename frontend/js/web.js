// web.js - the "spider-web" view: draws the road network as an SVG and replays the REAL Dijkstra
// trace recorded by the C++ backend. It works offline (no map tiles, no external library) and it
// never calculates a route: every colour comes from the backend's trace, traffic levels and route.
//
//   neon green    active exploration (roads looked at / relaxed, visited nodes)
//   amber / red   moderate / heavy traffic         red dashed + X: blocked road
//   electric blue the final selected route
//   dim grey      unexplored or rejected roads
import { computeLayout } from './layout.js';
import { stateAt, describeEvent, createPlayer } from './traceplayer.js';
import { markerPoint } from './journey.js';

export const WEB_COLORS = {
  bg: '#101827', panel: '#17243A', dim: '#3a4a63', dimNode: '#2a3850',
  green: '#39FF88', red: '#FF414D', blue: '#36B9FF', amber: '#F5B942', text: '#c9d6ea'
};
// Each stage of the journey has its own colours, so the two Dijkstra searches are easy to tell apart:
//   stage 1  ambulance -> emergency : green exploration, blue route
//   stage 2  emergency -> hospital  : violet exploration, pink route
// (traffic colours amber/red are the same in both stages)
export const STAGE_THEME = {
  ambulance: {
    explore: '#39FF88',
    exploreFill: '#12392c',
    route: '#36B9FF',
    name: 'Stage 1: ambulance to emergency'
  },
  hospital: {
    explore: '#B388FF',
    exploreFill: '#2c2250',
    route: '#22C55E',
    name: 'Stage 2: emergency to hospital'
  }
};
export function stageTheme(stage) { return STAGE_THEME[stage] || STAGE_THEME.ambulance; }
const NS = 'http://www.w3.org/2000/svg';
const W = 760, H = 700;   // close to the shape of the panel, so the picture fills it

function el(tag, attrs = {}, ...kids) {
  const node = document.createElementNS(NS, tag);
  for (const [k, v] of Object.entries(attrs)) if (v !== null && v !== undefined) node.setAttribute(k, String(v));
  for (const kid of kids) if (kid) node.append(kid);
  return node;
}

// Colour/width of a road that has NOT been highlighted by the exploration.
export function trafficStyle(level) {
  switch (level) {
    case 'Moderate': return { color: WEB_COLORS.amber, width: 2.4, dash: null, opacity: 0.55 };
    case 'Heavy': return { color: WEB_COLORS.red, width: 3, dash: null, opacity: 0.6 };
    case 'Blocked': return { color: WEB_COLORS.red, width: 3, dash: '3 7', opacity: 0.95 };
    default: return { color: WEB_COLORS.dim, width: 1.6, dash: null, opacity: 0.8 };
  }
}

// host: element. options: { onRoadClick(roadId), onStep(info) }
export function createWebView(host, options = {}) {
  const svg = el('svg', { viewBox: `0 0 ${W} ${H}`, class: 'web-svg', role: 'img', 'aria-label': 'Dijkstra exploration of the road network', preserveAspectRatio: 'xMidYMid meet' });
  const defs = el('defs', {}, (() => {
    const f = el('filter', { id: 'glow', x: '-50%', y: '-50%', width: '200%', height: '200%' });
    f.append(el('feGaussianBlur', { stdDeviation: '3.2', result: 'b' }));
    const m = el('feMerge'); m.append(el('feMergeNode', { in: 'b' }), el('feMergeNode', { in: 'SourceGraphic' })); f.append(m);
    return f;
  })());
  const gRoads = el('g'), gRoute = el('g'), gLabels = el('g'), gNodes = el('g');
  // The AMBULANCE MARKER lives in its own layer so it survives redraws. It is a white disc with a red
  // cross inside an amber pulsing ring: clearly different from the green dots Dijkstra is exploring.
  const gMarker = el('g', { 'data-testid': 'ambulance-marker', display: 'none', style: 'transition: transform .35s linear' },
    el('circle', { r: 22, fill: 'none', stroke: WEB_COLORS.amber, 'stroke-width': 2.5, opacity: 0.8, class: 'amb-pulse' }),
    el('circle', { r: 12, fill: '#ffffff', stroke: WEB_COLORS.amber, 'stroke-width': 3 }),
    el('path', { d: 'M0 -6v12M-6 0h12', stroke: WEB_COLORS.red, 'stroke-width': 3.2, 'stroke-linecap': 'round' }));
  const markerLabel = el('text', { y: -28, 'text-anchor': 'middle', 'font-size': 13, 'font-weight': 800, fill: WEB_COLORS.amber, 'pointer-events': 'none', style: 'paint-order:stroke; stroke:#101827; stroke-width:3px' });
  gMarker.append(markerLabel);
  svg.append(defs, el('rect', { width: W, height: H, fill: WEB_COLORS.bg, rx: 10 }), gRoads, gRoute, gNodes, gLabels, gMarker);
  host.append(svg);

  let scenario = null;       // { locations, roads, traffic, trace, route, baseId, pickupId, hospitalId }
  let layout = new Map();
  let layoutKey = '';
  const roadEls = new Map(), nodeEls = new Map(), costEls = new Map();
  let player = createPlayer(0, () => {});
  let selectedRoad = null;
  let lastMarker = null;          // { position, label } from the server, or null
  const roadIdByPair = new Map(); // 'A|B' -> road id (either direction)

  const nameOf = (id) => scenario?.locations.find((l) => l.id === id)?.name || id;
  const shortName = (id) => id;

  function levelOf(roadId) { return scenario?.traffic?.get(roadId) || 'Clear'; }

  function build() {
    gRoads.replaceChildren(); gRoute.replaceChildren(); gNodes.replaceChildren(); gLabels.replaceChildren();
    roadEls.clear(); nodeEls.clear(); costEls.clear(); roadIdByPair.clear();
    if (!scenario) return;
    const key = scenario.locations.map((l) => l.id).join(',') + '|' + scenario.roads.map((r) => r.from + r.to).join(',');
    if (key !== layoutKey) { layout = computeLayout(scenario.locations, scenario.roads, { width: W, height: H, padding: 60 }); layoutKey = key; }
    scenario.roads.forEach((road, roadId) => {
      roadIdByPair.set(`${road.from}|${road.to}`, roadId); roadIdByPair.set(`${road.to}|${road.from}`, roadId);
      const a = layout.get(road.from), b = layout.get(road.to);
      if (!a || !b) return;
      const line = el('line', { x1: a.x, y1: a.y, x2: b.x, y2: b.y, 'stroke-linecap': 'round', 'data-road': roadId });
      const hit = el('line', { x1: a.x, y1: a.y, x2: b.x, y2: b.y, stroke: 'transparent', 'stroke-width': 16, 'data-road-hit': roadId, style: 'cursor:pointer' });
      const title = el('title'); title.textContent = `${road.from} – ${road.to} · ${road.distanceKm} km · click to change traffic`;
      hit.append(title);
      hit.addEventListener('click', () => options.onRoadClick && options.onRoadClick(roadId));
      const mid = { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 };
      const label = el('text', { x: mid.x, y: mid.y - 5, 'text-anchor': 'middle', 'font-size': 12, fill: WEB_COLORS.text, opacity: 0.7, 'pointer-events': 'none' });
      label.textContent = `${road.distanceKm}`;
      const cross = el('text', { x: mid.x, y: mid.y + 5, 'text-anchor': 'middle', 'font-size': 18, 'font-weight': 700, fill: WEB_COLORS.red, 'pointer-events': 'none', display: 'none' });
      cross.textContent = '✕';
      gRoads.append(line, hit); gLabels.append(label, cross);
      roadEls.set(roadId, { line, label, cross });
    });
    for (const loc of scenario.locations) {
      const p = layout.get(loc.id); if (!p) continue;
      const isBase = loc.id === scenario.baseId, isPickup = loc.id === scenario.pickupId, isHospital = loc.id === scenario.hospitalId;
      const radius = isBase || isPickup || isHospital ? 15 : loc.type === 'Hospital' ? 11 : loc.type === 'AmbulanceBase' ? 11 : 8;
      const ring = el('circle', { cx: p.x, cy: p.y, r: radius + 5, fill: 'none', 'stroke-width': 2, opacity: 0 });
      const dot = el('circle', { cx: p.x, cy: p.y, r: radius, fill: WEB_COLORS.dimNode, stroke: WEB_COLORS.dim, 'stroke-width': 1.5, 'data-location-id': loc.id });
      const title = el('title'); title.textContent = `${loc.name} (${loc.type})`; dot.append(title);
      const role = isBase ? 'AMB' : isPickup ? '!' : isHospital ? '+' : loc.type === 'Hospital' ? '+' : loc.type === 'AmbulanceBase' ? 'A' : '';
      const glyph = role ? el('text', { x: p.x, y: p.y + 4, 'text-anchor': 'middle', 'font-size': isBase ? 9 : 14, 'font-weight': 800, fill: '#fff', 'pointer-events': 'none' }) : null;
      if (glyph) glyph.textContent = role;
      const idLabel = el('text', { x: p.x, y: p.y + radius + 14, 'text-anchor': 'middle', 'font-size': 12, fill: WEB_COLORS.text, opacity: 0.85, 'pointer-events': 'none' });
      idLabel.textContent = shortName(loc.id);
      const cost = el('text', { x: p.x, y: p.y - radius - 8, 'text-anchor': 'middle', 'font-size': 13, 'font-weight': 700, fill: WEB_COLORS.green, 'pointer-events': 'none' });
      gNodes.append(ring, dot); if (glyph) gNodes.append(glyph); gLabels.append(idLabel, cost);
      nodeEls.set(loc.id, { ring, dot, cost, radius, role: { isBase, isPickup, isHospital } });
      costEls.set(loc.id, cost);
    }
  }

  function paint(stepCount) {
    if (!scenario) return;
    const trace = scenario.trace;
    const th = stageTheme(scenario.stage);                       // colours of the stage being shown
    const otherTh = stageTheme(scenario.stage === 'hospital' ? 'ambulance' : 'hospital');
    const st = stateAt(trace, stepCount);
    const done = trace && st.finished && stepCount >= st.total;
    const routeRoads = new Set((scenario.route?.segments || []).map((s) => s.roadId));
    // During a journey the selected route stays drawn from the start (the ambulance needs a road to drive on);
    // the OTHER stage's route is drawn faintly so both stages are visible on the same diagram.
    const journey = scenario.journey || null;
    const showRoute = done ||
    (!!(journey && journey.active) && scenario.stage === 'ambulance');
    const otherRoads = new Set();
    if (journey) for (const leg of journey.otherLegs || []) for (let i = 0; i + 1 < leg.length; i++) { const id = roadIdByPair.get(`${leg[i]}|${leg[i + 1]}`); if (id !== undefined) otherRoads.add(id); }
    const routeNodes = new Set((scenario.route?.locations || []).map((l) => l.id));

    for (const [roadId, parts] of roadEls) {
      const level = levelOf(roadId);
      const base = trafficStyle(level);
      let color = base.color, width = base.width, dash = base.dash, opacity = base.opacity, glow = false;
      if (st.relaxedRoads.has(roadId)) { color = th.explore; width = 3.2; opacity = 0.9; dash = null; glow = true; }
      else if (st.examinedRoads.has(roadId) && level !== 'Heavy' && level !== 'Blocked') { color = th.explore; width = 2; opacity = 0.45; }
      if (st.blockedRoads.has(roadId) || level === 'Blocked') { color = WEB_COLORS.red; dash = '3 7'; width = 3; opacity = 1; }
      if (otherRoads.has(roadId) && !routeRoads.has(roadId)) {
        color = otherTh.route;
        width = 5.5;
        opacity = 1;
        dash = null;
        glow = true;
      }
      if (showRoute && routeRoads.has(roadId)) { color = th.route; width = 5.5; opacity = 1; dash = null; glow = true; }
      const current = st.current && st.current.roadId === roadId && ['examine', 'relax', 'reject', 'blocked'].includes(st.current.type);
      if (current) { width += 2; opacity = 1; if (st.current.type === 'reject') color = WEB_COLORS.amber; }
      if (selectedRoad === roadId) { width += 1.5; glow = true; }
      parts.line.setAttribute('stroke', color); parts.line.setAttribute('stroke-width', width);
      parts.line.setAttribute('stroke-opacity', opacity);
      if (dash) parts.line.setAttribute('stroke-dasharray', dash); else parts.line.removeAttribute('stroke-dasharray');
      if (glow) parts.line.setAttribute('filter', 'url(#glow)'); else parts.line.removeAttribute('filter');
      parts.cross.setAttribute('display', level === 'Blocked' ? 'block' : 'none');
      const road = scenario.roads[roadId];
      parts.label.textContent = level === 'Clear' ? `${road.distanceKm}` : `${road.distanceKm} · ${level === 'Blocked' ? 'blocked' : '×' + (level === 'Heavy' ? '2.5' : '1.5')}`;
    }

    for (const [id, parts] of nodeEls) {
      let fill = WEB_COLORS.dimNode, stroke = WEB_COLORS.dim, ring = null;
      if (st.cost.has(id)) { stroke = th.explore; fill = th.exploreFill; }
      if (st.visited.has(id)) { fill = th.explore; stroke = th.explore; }
      if (showRoute && routeNodes.has(id)) { fill = th.route; stroke = th.route; }
      if (parts.role.isPickup) { stroke = WEB_COLORS.red; if (!st.visited.has(id) && !(done && routeNodes.has(id))) fill = '#4a1c26'; }
      if (parts.role.isBase && !st.visited.has(id)) { stroke = WEB_COLORS.blue; fill = '#16405c'; }
      if (parts.role.isHospital && !(showRoute && routeNodes.has(id))) { stroke = WEB_COLORS.green; fill = '#12392c'; }   // the hospital keeps its green cross
      if (st.current && (st.current.type === 'visit' || st.current.type === 'start') && st.current.vertex === id) ring = th.explore;
      parts.dot.setAttribute('fill', fill); parts.dot.setAttribute('stroke', stroke);
      if (ring) { parts.ring.setAttribute('stroke', ring); parts.ring.setAttribute('opacity', 0.9); } else parts.ring.setAttribute('opacity', 0);
      const c = st.cost.get(id);
      parts.cost.textContent = c === undefined ? '' : String(Number(c.toFixed(2)));
      parts.cost.setAttribute('fill', showRoute && routeNodes.has(id) ? th.route : th.explore);
    }
    if (options.onStep) options.onStep({ steps: st.steps, total: st.total, playing: player.playing, finished: !!done, text: describeEvent(st.current, nameOf), visited: st.visitOrder.map((id) => id), event: st.current });
  }

  // Puts the ambulance marker where the SERVER says it is. `marker` = { position, label } or null.
  // The 0.35 s CSS transition only smooths the step between two server answers; the position itself
  // always comes from the simulation clock on the server (so Pause stops it at once).
  function placeMarker(marker) {
    lastMarker = marker || null;
    const point = marker && layout.size ? markerPoint(layout, marker.position) : null;
    if (!point) { gMarker.setAttribute('display', 'none'); return; }
    const wasHidden = gMarker.getAttribute('display') === 'none';
    if (wasHidden) gMarker.style.transition = 'none';
    gMarker.style.transform = `translate(${point.x}px, ${point.y}px)`;
    gMarker.setAttribute('display', 'block');
    markerLabel.textContent = marker.label || '';
    // green ring = arrived (at the emergency or the hospital), amber ring = still driving
    gMarker.firstChild.setAttribute('stroke', marker.arrived ? '#39FF88' : WEB_COLORS.amber);
    gMarker.dataset.arrived = marker.arrived ? '1' : '0';
    const p = marker.position || {};
    gMarker.dataset.x = point.x.toFixed(1); gMarker.dataset.y = point.y.toFixed(1);
    gMarker.dataset.leg = p.leg || ''; gMarker.dataset.fraction = String(p.fraction ?? '');
    gMarker.dataset.from = p.from ? p.from.id : ''; gMarker.dataset.to = p.to ? p.to.id : ''; gMarker.dataset.at = p.atLocation ? p.atLocation.id : '';
    if (wasHidden) { void gMarker.getBoundingClientRect(); gMarker.style.transition = 'transform .35s linear'; }
  }

  const api = {
    setMarker(marker) { placeMarker(marker); },
    // scenario: see the comment above. traffic: Map(roadId -> level)
    setScenario(next, { autoplay = false } = {}) {
      player.destroy();
      scenario = next;
      build();
      const total = next?.trace?.events?.length || 0;
      player = createPlayer(total, paint);
      placeMarker(lastMarker);   // the layout may have changed: put the ambulance back on it
      if (total === 0) paint(0);
      else if (autoplay) player.replay(); else player.toEnd();
    },
    // Only the traffic colours changed (no new trace): repaint at the current step.
    repaint() { paint(player.steps); },
    selectRoad(roadId) { selectedRoad = roadId; paint(player.steps); },
    play() { player.play(); }, pause() { player.pause(); }, step() { player.step(); }, back() { player.back(); },
    replay() { player.replay(); }, toEnd() { player.toEnd(); },
    setSpeed(ms) { player.setSpeed(ms); },
    get playing() { return player.playing; },
    get steps() { return player.steps; },
    get total() { return player.total; },
    destroy() { player.destroy(); svg.remove(); }
  };
  return api;
}
