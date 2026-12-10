// mapview.js - draws the road network, simulated ambulances, emergencies and the routes
// RETURNED BY THE C++ BACKEND. Two renderers share one interface:
//   * LeafletView   - real map (Leaflet + OpenStreetMap), verified coordinates only
//   * SchematicView - plain network diagram (NOT geographic) when there are no verified
//                     coordinates or Leaflet is not installed
// Neither renderer calculates anything: a route is just a list of location ids from the API.
import { h } from './ui.js';
import { icon } from './icons.js';
import { markerPoint } from './journey.js';
import { computeLayout } from './layout.js';
import { isMappable, routeDrawable, groupAmbulancesByBase, emergencyPins, ROUTE_STYLES, locationColor, typeLabel } from './geo.js';

const SVG_NS = 'http://www.w3.org/2000/svg';
const DEFAULT_W = 1000, DEFAULT_H = 700;   // used until the panel size is known
const OSM_TILES = 'https://tile.openstreetmap.org/{z}/{x}/{y}.png';
const OSM_ATTRIBUTION = '&copy; <a href="https://www.openstreetmap.org/copyright" target="_blank" rel="noopener">OpenStreetMap</a> contributors';

export class MapUnavailableError extends Error {}

// ---------------------------------------------------------------- Leaflet loading
let leafletPromise = null;
export function loadLeaflet() {
  if (globalThis.L && globalThis.L.map) return Promise.resolve(globalThis.L);
  if (leafletPromise) return leafletPromise;
  leafletPromise = new Promise((resolve, reject) => {
    const css = document.createElement('link');
    css.rel = 'stylesheet';
    css.href = 'vendor/leaflet/leaflet.css';
    document.head.append(css);
    const script = document.createElement('script');
    script.src = 'vendor/leaflet/leaflet.js';
    script.onload = () => (globalThis.L && globalThis.L.map ? resolve(globalThis.L) : reject(new MapUnavailableError('Leaflet did not load correctly.')));
    script.onerror = () => { leafletPromise = null; css.remove(); script.remove(); reject(new MapUnavailableError('Leaflet is not installed (frontend/vendor/leaflet is empty).')); };
    document.head.append(script);
  });
  return leafletPromise;
}

// model: {locations, roads, ambulances, emergencies, selectedEmergencyId, routes:[{id, kind, locationIds, label}], showRoadLabels}
export async function createMapView(container, { mode, onLocationClick } = {}) {
  if (mode === 'map') {
    const L = await loadLeaflet();
    return new LeafletView(container, L, onLocationClick);
  }
  return new SchematicView(container, onLocationClick);
}

function describeLocation(location, model) {
  const lines = [h('strong', null, location.name), h('div', { class: 'muted' }, `${location.id} · ${typeLabel(location.type)}`)];
  const groups = groupAmbulancesByBase(model.ambulances);
  const here = groups.get(location.id);
  if (here) {
    const all = [...here.available, ...here.busy];
    lines.push(h('div', null, `Ambulances based here (simulated): ${all.map((a) => `${a.id} (${a.status})`).join(', ')}`));
  }
  const pins = emergencyPins(model.emergencies).filter((e) => e.locationId === location.id);
  if (pins.length) lines.push(h('div', null, `Emergencies here: ${pins.map((e) => `${e.id} (${e.status})`).join(', ')}`));
  if (!location.verified) lines.push(h('div', { class: 'faint' }, 'Placeholder data (not verified)'));
  return h('div', { class: 'stack-sm' }, lines);
}

// ================================================================ Leaflet renderer
class LeafletView {
  constructor(container, L, onLocationClick) {
    this.kind = 'map';
    this.L = L;
    this.onLocationClick = onLocationClick;
    this.fitted = false;
    this.tileNoticeShown = false;
    this.element = h('div', { class: 'mapview', 'data-testid': 'leaflet-map' });
    container.append(this.element);
    this.map = L.map(this.element, { zoomControl: true, attributionControl: true, minZoom: 3 }).setView([30.19, 67.0], 12);
    this.tiles = L.tileLayer(OSM_TILES, { maxZoom: 19, attribution: OSM_ATTRIBUTION });
    this.tiles.addTo(this.map);
    this.tiles.on('tileerror', () => {
      if (!this.tileNoticeShown && this.onNotice) { this.tileNoticeShown = true; this.onNotice('Map tiles could not be loaded (offline?). Locations and routes are still drawn.'); }
    });
    this.layers = { roads: L.layerGroup().addTo(this.map), nodes: L.layerGroup().addTo(this.map), pins: L.layerGroup().addTo(this.map), routes: L.layerGroup().addTo(this.map) };
    this.resizeObserver = new ResizeObserver(() => this.map.invalidateSize());
    this.resizeObserver.observe(container);
  }

  update(model) {
    const L = this.L;
    const byId = new Map(model.locations.map((l) => [l.id, l]));
    const point = (l) => [l.latitude, l.longitude];
    Object.values(this.layers).forEach((layer) => layer.clearLayers());

    // roads: only between two verified locations
    for (const road of model.roads) {
      const a = byId.get(road.from), b = byId.get(road.to);
      if (isMappable(a) && isMappable(b)) {
        const line = L.polyline([point(a), point(b)], { color: '#3b4f7a', weight: 3, opacity: 0.8 }).addTo(this.layers.roads);
        if (model.showRoadLabels) line.bindTooltip(`${road.distanceKm} km`, { permanent: true, direction: 'center', className: 'road-label' });
      }
    }

    const groups = groupAmbulancesByBase(model.ambulances);
    for (const location of model.locations.filter(isMappable)) {
      const here = groups.get(location.id);
      let marker;
      if (location.type === 'Hospital') marker = this.pin('mk mk-hospital', icon('hospital'), point(location));
      else if (here) {
        const free = here.available.length;
        marker = this.pin(`mk mk-ambulance${free === 0 ? ' busy' : ''}`, String(free), point(location));
      } else marker = this.pin('mk mk-node', null, point(location));
      marker.bindPopup(describeLocation(location, model));
      marker.on('click', () => this.onLocationClick && this.onLocationClick(location));
      marker.addTo(this.layers.nodes);
    }

    for (const emergency of emergencyPins(model.emergencies)) {
      const location = byId.get(emergency.locationId);
      if (!isMappable(location)) continue;
      const selected = emergency.id === model.selectedEmergencyId;
      const marker = this.pin(`mk mk-emergency${selected ? ' sel' : ''}`, icon('alert'), point(location), 1000);
      marker.bindPopup(h('div', { class: 'stack-sm' }, h('strong', null, `${emergency.id} · ${emergency.priority}`), h('div', null, emergency.description), h('div', { class: 'muted' }, `${emergency.status} at ${emergency.locationName}`)));
      marker.addTo(this.layers.pins);
    }

    this.skipped = [];
    for (const route of model.routes) {
      if (!routeDrawable(route.locationIds, byId)) { this.skipped.push(route); continue; }
      const style = ROUTE_STYLES[route.kind] || ROUTE_STYLES.ambulance;
      L.polyline(route.locationIds.map((id) => point(byId.get(id))), { color: style.color, weight: 6, opacity: 0.95, dashArray: style.dash || null })
        .bindTooltip(route.label || style.name, { sticky: true }).addTo(this.layers.routes);
    }

    if (!this.fitted) this.fit();
  }

  pin(className, content, latlng, zIndexOffset = 0) {
    const el = h('div', { class: className }, content);
    const iconInstance = this.L.divIcon({ className: '', html: el, iconSize: [30, 30], iconAnchor: [15, 15] });
    return this.L.marker(latlng, { icon: iconInstance, zIndexOffset });
  }

  fit() {
    const points = [];
    this.layers.nodes.eachLayer((layer) => points.push(layer.getLatLng()));
    if (points.length) { this.map.fitBounds(this.L.latLngBounds(points), { padding: [40, 40], maxZoom: 16 }); this.fitted = true; }
  }
  zoom(delta) { delta > 0 ? this.map.zoomIn() : this.map.zoomOut(); }
  destroy() { this.resizeObserver.disconnect(); this.map.remove(); this.element.remove(); }
}

// ================================================================ schematic renderer
function s(tag, attrs, ...children) {
  const el = document.createElementNS(SVG_NS, tag);
  for (const [k, v] of Object.entries(attrs || {})) if (v !== null && v !== undefined) el.setAttribute(k, String(v));
  for (const c of children.flat()) if (c) el.append(c instanceof Node ? c : document.createTextNode(String(c)));
  return el;
}

class SchematicView {
  constructor(container, onLocationClick) {
    this.kind = 'diagram';
    this.onLocationClick = onLocationClick;
    this.layoutKey = '';
    this.positions = new Map();
    this.transform = { scale: 1, x: 0, y: 0 };
    this.model = null;
    this.w = DEFAULT_W; this.h = DEFAULT_H;
    this.element = h('div', { class: 'mapview', 'data-testid': 'schematic-map' });
    this.svg = s('svg', { class: 'schematic', viewBox: `0 0 ${this.w} ${this.h}`, role: 'img', 'aria-label': 'Schematic diagram of the road network' });
    this.viewport = s('g', { class: 'viewport' });
    this.svg.append(this.viewport);
    // The ambulance marker has its own element so it survives every redraw of the diagram.
    this.markerEl = s('g', { 'data-testid': 'ambulance-marker', display: 'none', style: 'transition: transform .35s linear' },
      s('circle', { r: 21, fill: 'none', stroke: '#F5B942', 'stroke-width': 2.5, opacity: 0.8 }),
      s('circle', { r: 11, fill: '#fff', stroke: '#F5B942', 'stroke-width': 3 }),
      s('path', { d: 'M0 -5.5v11M-5.5 0h11', stroke: '#FF414D', 'stroke-width': 3, 'stroke-linecap': 'round' }));
    this.markerText = s('text', { y: -27, 'text-anchor': 'middle', fill: '#F5B942', 'font-size': 12, 'font-weight': 800, style: 'paint-order:stroke;stroke:#101827;stroke-width:3px' });
    this.markerEl.append(this.markerText);
    this.marker = null;
    this.popover = null;
    this.element.append(this.svg);
    container.append(this.element);
    this.attachInteraction();
    // The diagram is drawn in real pixels (viewBox = panel size) so text stays readable; redraw when the panel resizes.
    this.resizeObserver = new ResizeObserver(() => { if (this.measure() && this.model) this.update(this.model); });
    this.resizeObserver.observe(this.element);
  }

  // Returns true when the panel size changed enough to need a new layout.
  measure() {
    const rect = this.element.getBoundingClientRect();
    const w = Math.max(280, Math.round(rect.width) || DEFAULT_W);
    const hgt = Math.max(260, Math.round(rect.height) || DEFAULT_H);
    if (Math.abs(w - this.w) <= 24 && Math.abs(hgt - this.h) <= 24) return false;
    this.w = w; this.h = hgt;
    this.svg.setAttribute('viewBox', `0 0 ${w} ${hgt}`);
    return true;
  }

  update(model) {
    this.model = model;
    this.measure();
    const key = `${this.w}x${this.h}|` + model.locations.map((l) => l.id).join(',') + '|' + model.roads.map((r) => `${r.from}-${r.to}-${r.distanceKm}`).join(',');
    if (key !== this.layoutKey) {
      this.positions = computeLayout(model.locations.map((l) => ({ id: l.id })), model.roads.map((r) => ({ from: r.from, to: r.to, distanceKm: r.distanceKm })), { width: this.w, height: this.h, padding: 56 });
      this.layoutKey = key;
    }
    const pos = (id) => this.positions.get(id);
    const byId = new Map(model.locations.map((l) => [l.id, l]));
    const groups = groupAmbulancesByBase(model.ambulances);
    const layers = { edges: s('g'), routes: s('g'), nodes: s('g'), pins: s('g') };

    for (const road of model.roads) {
      const a = pos(road.from), b = pos(road.to);
      if (!a || !b) continue;
      layers.edges.append(s('line', { class: 'edge', x1: a.x, y1: a.y, x2: b.x, y2: b.y }, s('title', null, `${road.roadName || 'Road'}: ${road.distanceKm} km`)));
      if (model.showRoadLabels) layers.edges.append(s('text', { class: 'edge-label', x: (a.x + b.x) / 2, y: (a.y + b.y) / 2, 'text-anchor': 'middle' }, `${road.distanceKm}`));
    }

    for (const route of model.routes) {
      const style = ROUTE_STYLES[route.kind] || ROUTE_STYLES.ambulance;
      const points = route.locationIds.map(pos).filter(Boolean);
      if (points.length < 2) continue;
      layers.routes.append(s('polyline', { class: 'route', points: points.map((p) => `${p.x},${p.y}`).join(' '), style: `color:${style.color}`, stroke: style.color, 'stroke-dasharray': style.dash || null, 'data-route-kind': route.kind }, s('title', null, route.label || style.name)));
    }

    for (const location of model.locations) {
      const p = pos(location.id);
      if (!p) continue;
      const radius = { Hospital: 12, AmbulanceBase: 11, Landmark: 10 }[location.type] || 8;
      const group = s('g', { class: 'node', transform: `translate(${p.x},${p.y})`, tabindex: 0, role: 'button', 'aria-label': `${location.name} (${location.id})`, 'data-location-id': location.id },
        s('title', null, `${location.name} (${location.id})`),
        s('circle', { r: radius, fill: locationColor(location.type) }),
        location.type === 'Hospital' ? s('path', { d: 'M0 -5v10M-5 0h10', stroke: '#fff', 'stroke-width': 2.4, 'stroke-linecap': 'round' }) : null,
        s('text', { y: radius + 13, 'text-anchor': 'middle' }, location.id));
      const open = (event) => { event.stopPropagation(); if (this.moved) return; this.showPopover(location, p); if (this.onLocationClick) this.onLocationClick(location); };
      group.addEventListener('click', open);
      group.addEventListener('keydown', (event) => { if (event.key === 'Enter' || event.key === ' ') { event.preventDefault(); open(event); } });
      layers.nodes.append(group);

      const here = groups.get(location.id);
      if (here) {
        const free = here.available.length;
        layers.pins.append(s('g', { transform: `translate(${p.x + 15},${p.y - 17})`, 'data-ambulances-at': location.id },
          s('title', null, `${here.available.length} available, ${here.busy.length} busy (simulated position: base)`),
          s('rect', { x: -11, y: -9, width: 22, height: 18, rx: 6, fill: free > 0 ? '#2563eb' : '#b45309', stroke: '#fff', 'stroke-width': 1.5 }),
          s('text', { y: 4, 'text-anchor': 'middle', fill: '#fff', 'font-size': 11, 'font-weight': 700 }, String(free))));
      }
    }

    for (const emergency of emergencyPins(model.emergencies)) {
      const p = pos(emergency.locationId);
      if (!p) continue;
      const selected = emergency.id === model.selectedEmergencyId;
      layers.pins.append(s('g', { transform: `translate(${p.x},${p.y})`, 'data-emergency-at': emergency.id },
        s('title', null, `${emergency.id} · ${emergency.priority} · ${emergency.status}`),
        s('circle', { class: 'em-ring', r: 20 }),
        s('circle', { r: 20, fill: 'none', stroke: selected ? '#fff' : '#ef4444', 'stroke-width': selected ? 3 : 2 }),
        s('circle', { cx: -14, cy: -14, r: 6, fill: '#ef4444', stroke: '#fff', 'stroke-width': 1.5 })));
    }

    this.viewport.replaceChildren(layers.edges, layers.routes, layers.nodes, layers.pins, this.markerEl);
    this.setMarker(this.marker);   // the layout may have moved: put the ambulance back on it
    this.applyTransform();
    this.model.byId = byId;
  }

  // Where the SERVER says the ambulance is: marker = { position, label } or null (see journey.js).
  setMarker(marker) {
    this.marker = marker || null;
    const point = marker ? markerPoint(this.positions, marker.position) : null;
    if (!point) { this.markerEl.setAttribute('display', 'none'); return; }
    const wasHidden = this.markerEl.getAttribute('display') === 'none';
    if (wasHidden) this.markerEl.style.transition = 'none';
    this.markerEl.style.transform = `translate(${point.x}px, ${point.y}px)`;
    this.markerEl.setAttribute('display', 'block');
    this.markerText.textContent = marker.label || '';
    this.markerEl.firstChild.setAttribute('stroke', marker.arrived ? '#39FF88' : '#F5B942');   // green ring = arrived
    this.markerEl.dataset.x = point.x.toFixed(1); this.markerEl.dataset.y = point.y.toFixed(1);
    if (wasHidden) { void this.markerEl.getBoundingClientRect(); this.markerEl.style.transition = 'transform .35s linear'; }
  }

  showPopover(location, p) {
    this.hidePopover();
    const rect = this.element.getBoundingClientRect();
    const k = Math.min(rect.width / this.w, rect.height / this.h);
    const x = (rect.width - this.w * k) / 2 + (p.x * this.transform.scale + this.transform.x) * k;
    const y = (rect.height - this.h * k) / 2 + (p.y * this.transform.scale + this.transform.y) * k;
    const close = h('button', { class: 'icon-btn', type: 'button', style: 'position:absolute;right:6px;top:6px;width:26px;height:26px', 'aria-label': 'Close' }, icon('x'));
    close.addEventListener('click', () => this.hidePopover());
    this.popover = h('div', { class: 'node-popover', role: 'dialog', 'data-testid': 'node-popover', style: `left:${Math.max(8, Math.min(x + 14, rect.width - 270))}px;top:${Math.max(8, Math.min(y + 14, rect.height - 140))}px` }, close, describeLocation(location, this.model));
    this.element.append(this.popover);
  }
  hidePopover() { if (this.popover) { this.popover.remove(); this.popover = null; } }

  applyTransform() { const t = this.transform; this.viewport.setAttribute('transform', `translate(${t.x},${t.y}) scale(${t.scale})`); }
  fit() { this.transform = { scale: 1, x: 0, y: 0 }; this.applyTransform(); }
  zoom(delta, cx = this.w / 2, cy = this.h / 2) {
    const t = this.transform;
    const next = Math.max(0.6, Math.min(5, t.scale * (delta > 0 ? 1.25 : 0.8)));
    t.x = cx - ((cx - t.x) / t.scale) * next;
    t.y = cy - ((cy - t.y) / t.scale) * next;
    t.scale = next;
    this.applyTransform();
  }

  attachInteraction() {
    let drag = null;
    const unitsPerPixel = () => { const r = this.svg.getBoundingClientRect(); return Math.max(this.w / r.width, this.h / r.height); };
    this.svg.addEventListener('pointerdown', (e) => { drag = { x: e.clientX, y: e.clientY, tx: this.transform.x, ty: this.transform.y }; this.moved = false; });
    this.svg.addEventListener('pointermove', (e) => {
      if (!drag) return;
      const dx = e.clientX - drag.x, dy = e.clientY - drag.y;
      if (Math.abs(dx) + Math.abs(dy) > 4) { this.moved = true; this.hidePopover(); }
      if (this.moved) { const k = unitsPerPixel(); this.transform.x = drag.tx + dx * k; this.transform.y = drag.ty + dy * k; this.applyTransform(); }
    });
    const end = () => { drag = null; setTimeout(() => { this.moved = false; }, 0); };
    this.svg.addEventListener('pointerup', end); this.svg.addEventListener('pointerleave', end);
    this.svg.addEventListener('click', () => { if (!this.moved) this.hidePopover(); });
    this.svg.addEventListener('wheel', (e) => {
      e.preventDefault();
      const r = this.svg.getBoundingClientRect(), k = unitsPerPixel();
      this.zoom(e.deltaY < 0 ? 1 : -1, (e.clientX - r.left - (r.width - this.w / k) / 2) * k, (e.clientY - r.top - (r.height - this.h / k) / 2) * k);
    }, { passive: false });
  }
  destroy() { this.resizeObserver.disconnect(); this.element.remove(); }
}
