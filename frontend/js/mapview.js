// mapview.js - ResQ's compact, dark OSM vector map.
// The map is drawn locally from the SAME directed OSM graph loaded by C++.
// C++ Dijkstra remains the only routing algorithm; this module only displays
// its road exploration trace and final selected path on the same canvas.
import { createPlayer, describeEvent } from './traceplayer.js';
import { placeCodes } from './placecodes.js';

const ROAD_CLASSES = ['trunk', 'primary', 'secondary', 'tertiary', 'residential', 'unclassified', 'service', 'living_street'];
const ROAD_COLORS = ['#e6a45f', '#d49a76', '#c58c70', '#6e9fbd', '#667a96', '#536984', '#465a76', '#77869b'];
const ROAD_WIDTHS = [1.55, 1.35, 1.15, 0.95, 0.62, 0.52, 0.46, 0.52];
const GENERIC_NAMES = new Set([
  'road', 'residential road', 'unclassified road', 'service road', 'primary road',
  'secondary road', 'tertiary road', 'trunk road', 'living_street road', 'unnamed osm road'
]);
const isPoint = (p) => Array.isArray(p) && p.length >= 2 && Number.isFinite(Number(p[0])) && Number.isFinite(Number(p[1]));
const validLocation = (p) => p && Number.isFinite(Number(p.latitude)) && Number.isFinite(Number(p.longitude));
const pointFromEvent = (p) => p && Number.isFinite(Number(p.latitude)) && Number.isFinite(Number(p.longitude))
  ? [Number(p.latitude), Number(p.longitude)] : null;
const ALT_COLORS = ['#c084fc', '#f472b6'];
const formatMin = (m) => `${Number(Number(m).toFixed(1))} min`;
const clamp = (v, min, max) => Math.max(min, Math.min(max, v));

export class MapUnavailableError extends Error {}

export async function createMapView(container, options = {}) {
  return new VectorMapView(container, options);
}

class VectorMapView {
  constructor(container, options) {
    this.kind = 'map';
    this.onLocationClick = options.onLocationClick || null;
    this.onRoadClick = options.onRoadClick || null;
    this.onTraceStep = options.onTraceStep || null;
    this.onNotice = null;
    this.model = null;
    this.scenario = null;
    this.marker = null;
    this.fitted = false;
    this.stepCount = 0;
    this.renderedTraceStep = 0;
    this.traceRoadStates = new Map();
    this.visitedPoints = new Map();
    this.currentEvent = null;
    this.roadLabelCandidates = [];
    this.edgeById = new Map();
    this.drag = null;
    this.width = 0;
    this.height = 0;
    this.dpr = 1;
    this.centerX = 0;
    this.centerY = 0;
    this.scale = 1;
    this.fitScale = 1;
    this.cosLat = Math.cos(30.2 * Math.PI / 180);

    this.element = document.createElement('div');
    this.element.className = 'mapview resq-vector-map';
    this.element.setAttribute('role', 'img');
    this.element.setAttribute('aria-label', 'ResQ OpenStreetMap road network with C++ Dijkstra route visualization');
    this.baseCanvas = document.createElement('canvas');
    this.baseCanvas.className = 'resq-vector-base';
    this.baseCanvas.setAttribute('aria-hidden', 'true');
    this.overlayCanvas = document.createElement('canvas');
    this.overlayCanvas.className = 'resq-vector-overlay';
    this.overlayCanvas.setAttribute('aria-label', 'Interactive ResQ map; drag to pan, scroll to zoom, select a location or road');
    this.baseContext = this.baseCanvas.getContext('2d');
    this.overlayContext = this.overlayCanvas.getContext('2d');
    this.element.append(this.baseCanvas, this.overlayCanvas);
    container.append(this.element);

    this.resizeObserver = new ResizeObserver(() => this.resize());
    this.resizeObserver.observe(this.element);
    this.bindPointerEvents();
    this.player = createPlayer(0, () => {});
  }

  bindPointerEvents() {
    const canvas = this.overlayCanvas;
    canvas.addEventListener('pointerdown', (event) => {
      this.drag = { x: event.clientX, y: event.clientY, moved: false };
      canvas.setPointerCapture(event.pointerId);
      canvas.classList.add('dragging');
    });
    canvas.addEventListener('pointermove', (event) => {
      if (!this.drag) return;
      const dx = event.clientX - this.drag.x;
      const dy = event.clientY - this.drag.y;
      if (Math.abs(dx) + Math.abs(dy) > 2) this.drag.moved = true;
      this.centerX -= dx / this.scale;
      this.centerY -= dy / this.scale;
      this.drag.x = event.clientX;
      this.drag.y = event.clientY;
      this.drawBase();
      this.drawOverlay();
    });
    canvas.addEventListener('pointerup', (event) => {
      if (!this.drag) return;
      const moved = this.drag.moved;
      this.drag = null;
      canvas.classList.remove('dragging');
      if (!moved) this.handleClick(event);
    });
    canvas.addEventListener('pointercancel', () => {
      this.drag = null;
      canvas.classList.remove('dragging');
    });
    canvas.addEventListener('wheel', (event) => {
      event.preventDefault();
      const rect = canvas.getBoundingClientRect();
      this.zoomAt(event.deltaY < 0 ? 1.18 : 0.85, event.clientX - rect.left, event.clientY - rect.top);
    }, { passive: false });
  }

  resize() {
    const rect = this.element.getBoundingClientRect();
    if (!rect.width || !rect.height) return;
    this.width = rect.width;
    this.height = rect.height;
    this.dpr = Math.min(window.devicePixelRatio || 1, 2);
    for (const canvas of [this.baseCanvas, this.overlayCanvas]) {
      canvas.width = Math.round(this.width * this.dpr);
      canvas.height = Math.round(this.height * this.dpr);
      canvas.style.width = `${this.width}px`;
      canvas.style.height = `${this.height}px`;
    }
    this.baseContext.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    this.overlayContext.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    if (!this.fitted && this.model) this.fit();
    else { this.drawBase(); this.drawOverlay(); }
    // The search can start before the canvas has a size, so zoom to it as soon as it does.
    if (!this.searchFocused && this.searchEvents?.length) { this.focusSearch(this.searchEvents); this.drawOverlay(); }
  }

  update(model) {
    this.model = model || {};
    this.codes = placeCodes(this.model.locations);
    this.geometry = this.model.roadGeometry || { points: [], edges: [], roadNames: [], highways: [] };
    this.points = Array.isArray(this.geometry.points) ? this.geometry.points : [];
    this.edges = Array.isArray(this.geometry.edges) ? this.geometry.edges : [];
    this.roadNames = Array.isArray(this.geometry.roadNames) ? this.geometry.roadNames : [];
    this.highways = Array.isArray(this.geometry.highways) ? this.geometry.highways : [];
    this.wayIds = Array.isArray(this.geometry.wayIds) ? this.geometry.wayIds : [];
    this.edgeById.clear();
    const edgesByWay = new Map();
    for (const edge of this.edges) {
      if (!Array.isArray(edge) || edge.length < 8) continue;
      this.edgeById.set(Number(edge[2]), edge);
      const name = String(this.roadNames[Number(edge[3])] || '').trim();
      const highway = String(this.highways[Number(edge[4])] || '').trim();
      const wayIndex = Number(edge[7]);
      if (!name || GENERIC_NAMES.has(name.toLowerCase()) || name.toLowerCase() === `${highway} road` ||
          !this.wayIds[wayIndex]) continue;
      if (!edgesByWay.has(wayIndex)) edgesByWay.set(wayIndex, { name, edgeList: [] });
      edgesByWay.get(wayIndex).edgeList.push(edge);
    }
    this.roadLabelCandidates = [];
    for (const group of edgesByWay.values()) {
      for (const chain of buildWayChains(group.edgeList)) {
        if (chain.length < 2) continue;
        const lengthKm = chain.reduce((sum, item) => sum + item.distanceKm, 0);
        if (lengthKm >= 0.18) this.roadLabelCandidates.push({ name: group.name, pointIndices: chain.map((item) => item.vertex), lengthKm });
      }
    }
    this.roadLabelCandidates.sort((a, b) => b.lengthKm - a.lengthKm);
    if (!this.fitted) this.fit();
    else { this.drawBase(); this.drawOverlay(); }
  }

  project(latitude, longitude) { return [Number(longitude) * this.cosLat, -Number(latitude)]; }
  worldToScreen(point) {
    const world = this.project(point[0], point[1]);
    return [this.width / 2 + (world[0] - this.centerX) * this.scale, this.height / 2 + (world[1] - this.centerY) * this.scale];
  }
  screenToWorld(x, y) {
    return [this.centerX + (x - this.width / 2) / this.scale, this.centerY + (y - this.height / 2) / this.scale];
  }

  // Zoom to the part of the city this search covers, so the exploration is readable.
  focusSearch(events) {
    const points = [];
    for (const event of events) if (event.vertexPoint) points.push(pointFromEvent(event.vertexPoint));
    for (const place of this.scenario?.route?.locations || []) points.push([Number(place.latitude), Number(place.longitude)]);
    for (const alt of this.scenario?.alternatives || []) for (const place of alt.locations || []) points.push([Number(place.latitude), Number(place.longitude)]);
    const usable = points.filter(isPoint);
    if (!usable.length || !this.width || !this.height) return;
    this.searchFocused = true;
    this.fitPoints(usable);
  }

  fitPoints(usable) {
    this.fitted = true;
    const projected = usable.map((point) => this.project(point[0], point[1]));
    const xs = projected.map((p) => p[0]), ys = projected.map((p) => p[1]);
    const minX = Math.min(...xs), maxX = Math.max(...xs), minY = Math.min(...ys), maxY = Math.max(...ys);
    this.centerX = (minX + maxX) / 2;
    this.centerY = (minY + maxY) / 2;
    this.scale = clamp(0.8 * Math.min(this.width / Math.max(maxX - minX, 0.003), this.height / Math.max(maxY - minY, 0.003)), 700, 180000);
    this.drawBase();
  }

  fit() {
    const locations = (this.model?.locations || []).filter(validLocation);
    const points = [];
    for (const location of locations) {
      points.push([Number(location.latitude), Number(location.longitude)]);
      if (Number.isFinite(Number(location.roadLatitude)) && Number.isFinite(Number(location.roadLongitude))) {
        points.push([Number(location.roadLatitude), Number(location.roadLongitude)]);
      }
    }
    if (!points.length) {
      for (const point of this.points) if (isPoint(point)) points.push(point);
    }
    if (!points.length || !this.width || !this.height) return;
    this.cosLat = Math.cos(points.reduce((sum, point) => sum + point[0], 0) / points.length * Math.PI / 180);
    const projected = points.map((point) => this.project(point[0], point[1]));
    let minX = Math.min(...projected.map((p) => p[0]));
    let maxX = Math.max(...projected.map((p) => p[0]));
    let minY = Math.min(...projected.map((p) => p[1]));
    let maxY = Math.max(...projected.map((p) => p[1]));
    const padX = Math.max((maxX - minX) * 0.15, 0.006);
    const padY = Math.max((maxY - minY) * 0.15, 0.006);
    minX -= padX; maxX += padX; minY -= padY; maxY += padY;
    this.centerX = (minX + maxX) / 2;
    this.centerY = (minY + maxY) / 2;
    this.scale = Math.max(500, Math.min(160000, Math.min((this.width - 54) / (maxX - minX), (this.height - 54) / (maxY - minY))));
    this.fitScale = this.scale;
    this.fitted = true;
    this.drawBase();
    this.drawOverlay();
    this.baseScale = this.scale;
  }

  zoomAt(factor, x = this.width / 2, y = this.height / 2) {
    const world = this.screenToWorld(x, y);
    this.scale = clamp(this.scale * factor, 700, 180000);
    this.centerX = world[0] - (x - this.width / 2) / this.scale;
    this.centerY = world[1] - (y - this.height / 2) / this.scale;
    this.drawBase();
    this.drawOverlay();
  }

  drawGrid(ctx) {
    ctx.save();
    ctx.strokeStyle = '#1a2a40';
    ctx.lineWidth = 1;
    const step = this.scale > 26000 ? 0.002 : this.scale > 13000 ? 0.005 : this.scale > 6500 ? 0.01 : this.scale > 3000 ? 0.02 : 0.05;
    const bounds = this.visibleGeoBounds();
    const firstLat = Math.floor(bounds.south / step) * step;
    const firstLon = Math.floor(bounds.west / step) * step;
    for (let lat = firstLat; lat <= bounds.north + step; lat += step) {
      const y = this.worldToScreen([lat, bounds.west])[1];
      ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(this.width, y); ctx.stroke();
    }
    for (let lon = firstLon; lon <= bounds.east + step; lon += step) {
      const x = this.worldToScreen([bounds.south, lon])[0];
      ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, this.height); ctx.stroke();
    }
    ctx.restore();
  }

  visibleGeoBounds() {
    const leftTop = this.screenToWorld(0, 0);
    const rightBottom = this.screenToWorld(this.width, this.height);
    return {
      south: Math.min(-leftTop[1], -rightBottom[1]), north: Math.max(-leftTop[1], -rightBottom[1]),
      west: Math.min(leftTop[0], rightBottom[0]) / this.cosLat, east: Math.max(leftTop[0], rightBottom[0]) / this.cosLat
    };
  }

  drawBase() {
    if (!this.baseContext || !this.width || !this.height) return;
    const ctx = this.baseContext;
    ctx.clearRect(0, 0, this.width, this.height);
    ctx.fillStyle = '#0d1828';
    ctx.fillRect(0, 0, this.width, this.height);
    this.drawGrid(ctx);

    const paths = ROAD_CLASSES.map(() => new Path2D());
    const visible = this.visibleGeoBounds();
    for (const edge of this.edges) {
      const a = this.points[Number(edge[0])];
      const b = this.points[Number(edge[1])];
      if (!isPoint(a) || !isPoint(b)) continue;
      if ((a[0] < visible.south - 0.01 && b[0] < visible.south - 0.01) ||
          (a[0] > visible.north + 0.01 && b[0] > visible.north + 0.01) ||
          (a[1] < visible.west - 0.01 && b[1] < visible.west - 0.01) ||
          (a[1] > visible.east + 0.01 && b[1] > visible.east + 0.01)) continue;
      const s1 = this.worldToScreen(a);
      const s2 = this.worldToScreen(b);
      if ((s1[0] < -24 && s2[0] < -24) || (s1[0] > this.width + 24 && s2[0] > this.width + 24) ||
          (s1[1] < -24 && s2[1] < -24) || (s1[1] > this.height + 24 && s2[1] > this.height + 24)) continue;
      const highway = String(this.highways[Number(edge[4])] || 'unclassified');
      const classIndex = Math.max(0, ROAD_CLASSES.indexOf(highway));
      paths[classIndex].moveTo(s1[0], s1[1]);
      paths[classIndex].lineTo(s2[0], s2[1]);
    }
    for (let index = 0; index < paths.length; index += 1) {
      ctx.strokeStyle = ROAD_COLORS[index];
      ctx.globalAlpha = index <= 2 ? 0.88 : index === 3 ? 0.74 : 0.56;
      ctx.lineWidth = ROAD_WIDTHS[index];
      ctx.stroke(paths[index]);
    }
    ctx.globalAlpha = 1;
    // Road names are hidden on purpose: the map shows only ResQ location names.
    this.drawAttribution(ctx);
  }

  drawRoadLabels(ctx) {
    if (!this.roadLabelCandidates.length) return;
    const occupied = [];
    const zoomBoost = this.scale / Math.max(1, this.fitScale);
    const maxLabels = zoomBoost > 2.8 ? 80 : zoomBoost > 1.7 ? 52 : 32;
    ctx.save();
    ctx.font = '11px "Segoe UI", "Noto Sans Arabic", Arial, sans-serif';
    for (const candidate of this.roadLabelCandidates) {
      if (occupied.length >= maxLabels) break;
      const screenPoints = candidate.pointIndices.map((index) => this.points[index]).filter(isPoint).map((point) => this.worldToScreen(point));
      if (screenPoints.length < 2) continue;
      let totalLength = 0;
      const lengths = [];
      for (let i = 1; i < screenPoints.length; i += 1) {
        const length = Math.hypot(screenPoints[i][0] - screenPoints[i - 1][0], screenPoints[i][1] - screenPoints[i - 1][1]);
        lengths.push(length); totalLength += length;
      }
      const textWidth = ctx.measureText(candidate.name).width;
      if (totalLength < Math.max(64, textWidth + 24)) continue;
      let target = totalLength / 2;
      let x = 0, y = 0, angle = 0;
      for (let i = 0; i < lengths.length; i += 1) {
        const length = lengths[i];
        if (target <= length || i === lengths.length - 1) {
          const fraction = length > 0 ? clamp(target / length, 0, 1) : 0.5;
          const a = screenPoints[i], b = screenPoints[i + 1];
          x = a[0] + (b[0] - a[0]) * fraction;
          y = a[1] + (b[1] - a[1]) * fraction;
          angle = Math.atan2(b[1] - a[1], b[0] - a[0]);
          break;
        }
        target -= length;
      }
      if (Math.abs(angle) > Math.PI / 2) angle += angle > 0 ? -Math.PI : Math.PI;
      const box = { left: x - textWidth / 2 - 9, right: x + textWidth / 2 + 9, top: y - 11, bottom: y + 11 };
      if (box.right < 4 || box.left > this.width - 4 || box.bottom < 4 || box.top > this.height - 4) continue;
      if (occupied.some((item) => !(box.right < item.left || box.left > item.right || box.bottom < item.top || box.top > item.bottom))) continue;
      occupied.push(box);
      ctx.save(); ctx.translate(x, y); ctx.rotate(angle);
      ctx.fillStyle = 'rgba(8,17,30,.88)'; ctx.strokeStyle = 'rgba(140,173,205,.38)'; ctx.lineWidth = 1;
      this.roundRect(ctx, -textWidth / 2 - 8, -10, textWidth + 16, 20, 5); ctx.fill(); ctx.stroke();
      ctx.fillStyle = '#e0ebf8'; ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
      ctx.fillText(candidate.name, 0, 0, Math.max(80, this.width * 0.25));
      ctx.restore();
    }
    ctx.restore();
  }

  drawAttribution(ctx) {
    const text = `© OpenStreetMap contributors · ODbL 1.0 · ${this.edges.length.toLocaleString()} road segments`;
    ctx.save();
    ctx.font = '10px "Segoe UI", Arial, sans-serif';
    const width = ctx.measureText(text).width + 16;
    ctx.fillStyle = 'rgba(9,18,32,.86)';
    ctx.strokeStyle = 'rgba(75,102,135,.45)';
    this.roundRect(ctx, 9, this.height - 29, width, 20, 5);
    ctx.fill(); ctx.stroke();
    ctx.fillStyle = '#a9bdd5'; ctx.textAlign = 'left'; ctx.textBaseline = 'middle';
    ctx.fillText(text, 17, this.height - 19);
    ctx.restore();
  }

  roundRect(ctx, x, y, width, height, radius) {
    const r = Math.min(radius, width / 2, height / 2);
    ctx.beginPath();
    ctx.moveTo(x + r, y);
    ctx.arcTo(x + width, y, x + width, y + height, r);
    ctx.arcTo(x + width, y + height, x, y + height, r);
    ctx.arcTo(x, y + height, x, y, r);
    ctx.arcTo(x, y, x + width, y, r);
    ctx.closePath();
  }

  drawOverlay() {
    if (!this.overlayContext || !this.width || !this.height) return;
    const ctx = this.overlayContext;
    ctx.clearRect(0, 0, this.width, this.height);
    this.tagBoxes = [];
    if (this.scenario?.bothRoutes && !this.replayRoutes) {
      // After the hospital is saved: only the two selected routes, the road costs and the ambulance; no search.
      if (!this.bothFitted && this.width) { this.bothFitted = true; this.fitPoints([...this.scenario.bothRoutes.first, ...this.scenario.bothRoutes.second].filter(validLocation).map((p) => [Number(p.latitude), Number(p.longitude)])); this.drawBase(); }
      this.drawRoute(ctx, this.scenario.bothRoutes.first, '#39c9ff');
      this.drawRoute(ctx, this.scenario.bothRoutes.second, '#e879f9');
      this.drawRoadCosts(ctx); this.drawPlaces(ctx); this.drawAmbulance(ctx);
      return;
    }
    if (this.replayRoutes) {
      // Last part of the full replay: the search is gone, both selected routes stay and the ambulance drives along them.
      this.drawRoute(ctx, this.replayRoutes.first, '#39c9ff');
      this.drawRoute(ctx, this.replayRoutes.second, '#e879f9');
      this.drawRoadCosts(ctx); this.drawPlaces(ctx); this.drawAmbulance(ctx);
      return;
    }

    // C++ Dijkstra edge exploration overlays, painted incrementally by trace step.
    // Once the search is over it is faded, so the selected route stands out.
    const done = this.stepCount > 0 && this.stepCount >= (this.scenario?.trace?.events?.length || 0);
    for (const [roadId, type] of this.traceRoadStates) {
      const edge = this.edgeById.get(Number(roadId));
      if (!edge) continue;
      const a = this.points[Number(edge[0])], b = this.points[Number(edge[1])];
      if (!isPoint(a) || !isPoint(b)) continue;
      const s1 = this.worldToScreen(a), s2 = this.worldToScreen(b);
      const style = type === 'relax' ? ['#39ff88', 3.6, 0.96] :
        type === 'reject' ? ['#f5b942', 2.4, 0.82] :
        type === 'blocked' ? ['#ff414d', 3.5, 0.96] : ['#4eb6cf', 1.9, 0.62];
      ctx.save();
      ctx.strokeStyle = style[0]; ctx.lineWidth = style[1]; ctx.globalAlpha = done ? style[2] * 0.3 : style[2];
      if (type === 'blocked') ctx.setLineDash([5, 5]);
      ctx.beginPath(); ctx.moveTo(...s1); ctx.lineTo(...s2); ctx.stroke();
      ctx.restore();
    }

    for (const point of done ? [] : this.visitedPoints.values()) {
      const p = this.worldToScreen(point);
      ctx.beginPath(); ctx.fillStyle = 'rgba(57,255,136,.82)'; ctx.strokeStyle = '#d7ffe8'; ctx.lineWidth = 1;
      ctx.arc(p[0], p[1], 2, 0, Math.PI * 2); ctx.fill();
    }

    const event = this.currentEvent;
    if (event && eventHasPoints(event)) {
      const a = this.worldToScreen([event.vertexPoint.latitude, event.vertexPoint.longitude]);
      const b = this.worldToScreen([event.neighbourPoint.latitude, event.neighbourPoint.longitude]);
      ctx.save(); ctx.strokeStyle = '#f2fff8'; ctx.lineWidth = 5; ctx.globalAlpha = 0.96;
      ctx.beginPath(); ctx.moveTo(...a); ctx.lineTo(...b); ctx.stroke(); ctx.restore();
      this.drawPulse(ctx, b[0], b[1], '#ffffff');
    } else if (event?.vertexPoint) {
      const p = this.worldToScreen([event.vertexPoint.latitude, event.vertexPoint.longitude]);
      this.drawPulse(ctx, p[0], p[1], '#39ff88');
    }

    const route = this.scenario?.route?.locations || [];
    // The selected route appears only after the Dijkstra search has finished playing (no spoiler while it runs).
    const total = this.scenario?.trace?.events?.length || 0;
    const searching = this.stepCount < total && (this.stepCount > 0 || this.autoplayPending);
    const showRoute = route.length > 1 && !searching && (this.stepCount >= total || this.scenario?.journey?.active === true);
    if (showRoute) {
      if (this.scenario?.previousRoute?.locations?.length > 1) this.drawPreviousRoute(ctx, this.scenario.previousRoute.locations);
      this.drawRoute(ctx, route);
    }
    // While choosing an ambulance, the other bases' routes are drawn too, each tagged with its time and distance.
    const alternatives = showRoute && !this.scenario?.journey?.active ? this.scenario?.alternatives || [] : [];
    alternatives.forEach((alt, index) => this.drawAlternativeLine(ctx, alt, ALT_COLORS[index % ALT_COLORS.length]));
    this.drawRoadCosts(ctx);
    this.drawPlaces(ctx);
    alternatives.forEach((alt, index) => this.drawAlternativeTag(ctx, alt, ALT_COLORS[index % ALT_COLORS.length]));
    if (showRoute && this.scenario?.routeLabel && !this.scenario?.journey?.active) this.drawRouteTag(ctx, route, this.scenario.routeLabel, '#39c9ff');

    this.drawAmbulance(ctx);
  }

  drawPulse(ctx, x, y, color) {
    ctx.save(); ctx.strokeStyle = color; ctx.lineWidth = 2; ctx.shadowColor = color; ctx.shadowBlur = 12;
    ctx.beginPath(); ctx.arc(x, y, 7, 0, Math.PI * 2); ctx.stroke(); ctx.restore();
  }

  drawRoute(ctx, locations, colorOverride) {
    const points = locations.filter(validLocation).map((p) => this.worldToScreen([Number(p.latitude), Number(p.longitude)]));
    if (points.length < 2) return;
    ctx.save();
    ctx.lineCap = 'round'; ctx.lineJoin = 'round';
    ctx.strokeStyle = '#081321'; ctx.lineWidth = 10; ctx.globalAlpha = 0.96;
    ctx.beginPath(); points.forEach((p, index) => index ? ctx.lineTo(...p) : ctx.moveTo(...p)); ctx.stroke();
    const routeColor = colorOverride || (this.scenario?.stage === 'hospital' ? '#e879f9' : '#39c9ff');  // hospital leg: magenta
    ctx.strokeStyle = routeColor; ctx.lineWidth = 5.5; ctx.shadowColor = routeColor; ctx.shadowBlur = 13;
    ctx.beginPath(); points.forEach((p, index) => index ? ctx.lineTo(...p) : ctx.moveTo(...p)); ctx.stroke();
    ctx.shadowBlur = 0;
    this.drawEndpoint(ctx, points[0], '#39ff88', 'START');
    this.drawEndpoint(ctx, points[points.length - 1], '#ff6b91', 'DESTINATION');
    ctx.restore();
  }

  // Zoomed in: every road shows its cost, the number Dijkstra adds up (distance in km x traffic multiplier).
  // The route with the smallest total cost is the one it selects.
  drawRoadCosts(ctx) {
    if (!this.baseScale || this.scale < this.baseScale * 2.4 || !this.edges.length) return;
    const MULT = { Clear: 1, Moderate: 1.5, Heavy: 2.5 };
    const traffic = this.model?.traffic instanceof Map ? this.model.traffic : new Map();
    const seen = new Set(), boxes = [];
    ctx.save();
    ctx.font = 'bold 10px "Segoe UI", Arial, sans-serif'; ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
    for (const edge of this.edges) {
      const key = Number(edge[0]) < Number(edge[1]) ? `${edge[0]}-${edge[1]}` : `${edge[1]}-${edge[0]}`;
      if (seen.has(key)) continue;
      const a = this.points[Number(edge[0])], b = this.points[Number(edge[1])];
      if (!isPoint(a) || !isPoint(b)) continue;
      const [ax, ay] = this.worldToScreen(a), [bx, by] = this.worldToScreen(b);
      const x = (ax + bx) / 2, y = (ay + by) / 2;
      if (x < 0 || y < 0 || x > this.width || y > this.height || Math.hypot(ax - bx, ay - by) < 46) continue;
      seen.add(key);
      const level = traffic.get(Number(edge[2])) || 'Clear';
      const text = level === 'Blocked' ? 'blocked' : (Number(edge[6]) * (MULT[level] || 1)).toFixed(2);
      const w = ctx.measureText(text).width + 8;
      if (boxes.some((o) => Math.abs(o.x - x) < (o.w + w) / 2 && Math.abs(o.y - y) < 15)) continue;
      boxes.push({ x, y, w });
      ctx.fillStyle = 'rgba(8,17,30,.9)'; ctx.strokeStyle = level === 'Heavy' ? '#ff5c72' : level === 'Moderate' ? '#f5b942' : 'rgba(150,190,230,.55)'; ctx.lineWidth = 1;
      this.roundRect(ctx, x - w / 2, y - 7, w, 14, 4); ctx.fill(); ctx.stroke();
      ctx.fillStyle = '#e8f4ff'; ctx.fillText(text, x, y + 0.5);
    }
    ctx.restore();
  }

  drawAlternativeLine(ctx, alt, color) {
    const points = (alt.locations || []).filter(validLocation).map((p) => this.worldToScreen([Number(p.latitude), Number(p.longitude)]));
    if (points.length < 2) return;
    ctx.save();
    ctx.lineCap = 'round'; ctx.lineJoin = 'round'; ctx.setLineDash([3, 7]);
    ctx.strokeStyle = color; ctx.lineWidth = 3.4; ctx.globalAlpha = 0.95;
    ctx.beginPath(); points.forEach((p, index) => index ? ctx.lineTo(...p) : ctx.moveTo(...p)); ctx.stroke();
    ctx.restore();
  }

  drawAlternativeTag(ctx, alt, color) {
    this.drawRouteTag(ctx, alt.locations, `${alt.ambulanceId} · ${formatMin(alt.minutes)} · ${Number(alt.km).toFixed(1)} km`, color);
  }

  // A small label in the middle of a route: ambulance, time and distance.
  drawRouteTag(ctx, locations, text, color) {
    const points = (locations || []).filter(validLocation);
    if (points.length < 2) return;
    // Near the ambulance's base end, where the routes are still apart; later tags move down if they would overlap.
    const spot = points[Math.min(points.length - 2, Math.floor(points.length * 0.22))];
    let [x, y] = this.worldToScreen([Number(spot.latitude), Number(spot.longitude)]);
    ctx.save();
    ctx.font = 'bold 11px "Segoe UI", Arial, sans-serif';
    const width = ctx.measureText(text).width + 14;
    const boxes = this.tagBoxes || (this.tagBoxes = []);
    for (let tries = 0; tries < 8 && boxes.some((b) => Math.abs(b.x - x) < (b.w + width) / 2 && Math.abs(b.y - y) < 24); tries += 1) y += 24;
    boxes.push({ x, y, w: width });
    ctx.fillStyle = 'rgba(8,17,30,.94)'; ctx.strokeStyle = color; ctx.lineWidth = 1.5;
    this.roundRect(ctx, x - width / 2, y - 11, width, 22, 6); ctx.fill(); ctx.stroke();
    ctx.fillStyle = '#f4fbff'; ctx.textAlign = 'center'; ctx.textBaseline = 'middle'; ctx.fillText(text, x, y + 0.5);
    ctx.restore();
  }

  // The route the C++ server chose before the last traffic change (dashed amber), shown under the new one.
  drawPreviousRoute(ctx, locations) {
    const points = locations.filter(validLocation).map((p) => this.worldToScreen([Number(p.latitude), Number(p.longitude)]));
    if (points.length < 2) return;
    ctx.save();
    ctx.lineCap = 'round'; ctx.lineJoin = 'round'; ctx.setLineDash([10, 8]);
    ctx.strokeStyle = '#f5b942'; ctx.lineWidth = 4.5; ctx.globalAlpha = 0.9;
    ctx.beginPath(); points.forEach((p, index) => index ? ctx.lineTo(...p) : ctx.moveTo(...p)); ctx.stroke();
    ctx.restore();
  }

  drawEndpoint(ctx, point, color, label) {
    ctx.save();
    ctx.fillStyle = color; ctx.strokeStyle = '#f4fbff'; ctx.lineWidth = 2;
    ctx.beginPath(); ctx.arc(point[0], point[1], 6.5, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
    ctx.font = 'bold 9px "Segoe UI", Arial'; ctx.textAlign = 'center'; ctx.textBaseline = 'bottom';
    ctx.fillStyle = '#f4fbff'; ctx.shadowColor = '#06111d'; ctx.shadowBlur = 5;
    ctx.fillText(label, point[0], point[1] - 10);
    ctx.restore();
  }

  drawPlaces(ctx) {
    const locations = (this.model?.locations || []).filter(validLocation);
    const labels = [];
    for (const location of locations) {
      const original = this.worldToScreen([Number(location.latitude), Number(location.longitude)]);
      const hasSnap = Number.isFinite(Number(location.roadLatitude)) && Number.isFinite(Number(location.roadLongitude));
      const snap = hasSnap ? this.worldToScreen([Number(location.roadLatitude), Number(location.roadLongitude)]) : original;
      if (hasSnap && Math.hypot(original[0] - snap[0], original[1] - snap[1]) > 1.2) {
        ctx.save(); ctx.setLineDash([4, 4]); ctx.strokeStyle = '#d7e3f4aa'; ctx.lineWidth = 1.25;
        ctx.beginPath(); ctx.moveTo(...original); ctx.lineTo(...snap); ctx.stroke(); ctx.restore();
      }
      ctx.save();
      ctx.fillStyle = '#55a5ff'; ctx.strokeStyle = '#e0efff'; ctx.lineWidth = 1.4;
      ctx.beginPath(); ctx.arc(original[0], original[1], location.id === this.selectedLocationId ? 6.5 : 4.5, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
      if (hasSnap) {
        ctx.fillStyle = '#39d98a'; ctx.strokeStyle = '#d9ffec';
        ctx.beginPath(); ctx.arc(snap[0], snap[1], location.id === this.selectedLocationId ? 6.3 : 4.4, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
      }
      ctx.restore();
      const name = this.codes?.get(location.id) || location.id;
      labels.push({ location, x: snap[0] + 9, y: snap[1] - 8, name, selected: location.id === this.selectedLocationId });
    }

    // Prioritise selected location and hospitals/bases; skip overlapping labels at overview scale.
    labels.sort((a, b) => Number(b.selected) - Number(a.selected) || typePriority(b.location.type) - typePriority(a.location.type));
    const occupied = [];
    ctx.save(); ctx.font = '10px "Segoe UI", "Noto Sans Arabic", Arial, sans-serif';
    for (const item of labels) {
      let shown = item.name;
      // Try four positions around the marker; if the name still collides, show only the ID there.
      const place = (text) => {
        const width = ctx.measureText(text).width + 14;
        const mx = item.x - 9, my = item.y + 8;
        return [[mx + 9, my - 20], [mx - 9 - width, my - 20], [mx + 9, my + 2], [mx - 9 - width, my + 2], [mx - width / 2, my - 30], [mx - width / 2, my + 10]]
          .map(([left, top]) => ({ left, top, right: left + width, bottom: top + 18 }))
          .find((box) => box.left >= 2 && box.right <= this.width - 2 && box.top >= 2 && box.bottom <= this.height - 2 &&
            !occupied.some((o) => !(box.right < o.left || box.left > o.right || box.bottom < o.top || box.top > o.bottom)));
      };
      let box = place(shown);
      if (!box) continue;
      occupied.push(box);
      ctx.fillStyle = 'rgba(8,17,30,.87)'; ctx.strokeStyle = item.selected ? '#55a5ff' : 'rgba(118,151,184,.36)'; ctx.lineWidth = 1;
      this.roundRect(ctx, box.left, box.top, box.right - box.left, box.bottom - box.top, 5); ctx.fill(); ctx.stroke();
      ctx.fillStyle = '#e2edf9'; ctx.textAlign = 'left'; ctx.textBaseline = 'middle'; ctx.fillText(shown, box.left + 7, box.top + 10);
    }
    ctx.restore();
  }

  drawAmbulance(ctx) {
    const position = this.marker?.position;
    if (!position) return;
    let point = null;
    if (position.atLocation && Number.isFinite(Number(position.atLocation.latitude)) && Number.isFinite(Number(position.atLocation.longitude))) {
      point = [Number(position.atLocation.latitude), Number(position.atLocation.longitude)];
    } else if (position.from && position.to) {
      const f = clamp(Number(position.fraction) || 0, 0, 1);
      point = [
        Number(position.from.latitude) + (Number(position.to.latitude) - Number(position.from.latitude)) * f,
        Number(position.from.longitude) + (Number(position.to.longitude) - Number(position.from.longitude)) * f
      ];
    }
    if (!point) return;
    const p = this.worldToScreen(point);
    ctx.save(); ctx.fillStyle = '#f59e0b'; ctx.strokeStyle = '#fff'; ctx.lineWidth = 2;
    ctx.shadowColor = '#f59e0b'; ctx.shadowBlur = 13;
    ctx.beginPath(); ctx.arc(p[0], p[1], 11, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
    ctx.shadowBlur = 0; ctx.font = '15px Arial'; ctx.textAlign = 'center'; ctx.textBaseline = 'middle'; ctx.fillText('🚑', p[0], p[1]);
    ctx.restore();
  }

  handleClick(event) {
    const rect = this.overlayCanvas.getBoundingClientRect();
    const x = event.clientX - rect.left, y = event.clientY - rect.top;
    let bestLocation = null, bestLocationDistance = 17;
    for (const location of this.model?.locations || []) {
      if (!validLocation(location)) continue;
      const candidates = [[Number(location.latitude), Number(location.longitude)]];
      if (Number.isFinite(Number(location.roadLatitude)) && Number.isFinite(Number(location.roadLongitude))) candidates.push([Number(location.roadLatitude), Number(location.roadLongitude)]);
      for (const point of candidates) {
        const screen = this.worldToScreen(point);
        const distance = Math.hypot(screen[0] - x, screen[1] - y);
        if (distance < bestLocationDistance) { bestLocationDistance = distance; bestLocation = location; }
      }
    }
    if (bestLocation) {
      this.selectedLocationId = bestLocation.id;
      this.onLocationClick?.(bestLocation);
      this.drawOverlay();
      return;
    }
    let bestRoad = null, bestDistance = 7;
    for (const edge of this.edges) {
      const a = this.points[Number(edge[0])], b = this.points[Number(edge[1])];
      if (!isPoint(a) || !isPoint(b)) continue;
      const p1 = this.worldToScreen(a), p2 = this.worldToScreen(b);
      const distance = distanceToSegment(x, y, p1[0], p1[1], p2[0], p2[1]);
      if (distance < bestDistance) { bestDistance = distance; bestRoad = Number(edge[2]); }
    }
    if (bestRoad !== null) this.onRoadClick?.(bestRoad);
  }

  setScenario(scenario, { autoplay = false } = {}) {
    this.stopJourney();
    this.bothFitted = false;
    this.player?.destroy();
    this.scenario = scenario || null;
    this.renderedTraceStep = 0;
    this.stepCount = 0;
    this.traceRoadStates.clear();
    this.visitedPoints.clear();
    this.currentEvent = null;
    const events = Array.isArray(this.scenario?.trace?.events) ? this.scenario.trace.events : [];
    this.player = createPlayer(events.length, (steps) => {
      this.stepCount = steps;
      if (steps > 0) this.autoplayPending = false;
      this.paintTrace(steps);
      const event = steps > 0 ? events[steps - 1] : null;
      const nameOf = (id) => this.model?.locations?.find((location) => location.id === id)?.name || id || 'unknown junction';
      this.onTraceStep?.({ steps, total: events.length, playing: this.player.playing, finished: steps >= events.length, text: describeEvent(event, nameOf) });
    }, { intervalMs: 40, stride: Math.max(1, Math.ceil(events.length / 150)) });  // about 6 s at normal speed
    this.searchEvents = events;
    this.searchFocused = false;
    this.focusSearch(events);
    this.paintTrace(0);
    this.autoplayPending = autoplay;
    if (autoplay) this.player.play();
  }

  paintTrace(steps) {
    if (!this.scenario) return;
    const events = this.scenario.trace?.events || [];
    const limit = Math.min(Math.max(0, steps), events.length);
    if (limit < this.renderedTraceStep) {
      this.traceRoadStates.clear();
      this.visitedPoints.clear();
      this.renderedTraceStep = 0;
    }
    for (let index = this.renderedTraceStep; index < limit; index += 1) {
      const event = events[index];
      this.currentEvent = event;
      if (event.type === 'visit' && event.vertexPoint) this.visitedPoints.set(event.vertex, pointFromEvent(event.vertexPoint));
      if (Number.isInteger(event.roadId) && ['examine', 'relax', 'reject', 'blocked'].includes(event.type)) {
        this.traceRoadStates.set(event.roadId, event.type);
      }
    }
    this.renderedTraceStep = limit;
    if (limit === 0) this.currentEvent = null;
    else this.currentEvent = events[limit - 1] || null;
    this.drawOverlay();
  }

  repaint() { this.drawOverlay(); }
  // Drives the ambulance along both selected routes (base to patient, then patient to hospital) in `ms` milliseconds.
  playJourney(first, second, label, ms, onDone) {
    this.stopJourney();
    const path = [...first, ...second].filter(validLocation).map((p) => [Number(p.latitude), Number(p.longitude)]);
    if (path.length < 2) { onDone && onDone(); return; }
    const lengths = path.slice(1).map((p, i) => Math.hypot((p[0] - path[i][0]) * 111.2, (p[1] - path[i][1]) * 96.1));
    const total = lengths.reduce((a, b) => a + b, 0) || 1;
    this.replayRoutes = { first, second };
    this.fitPoints(path);
    const start = performance.now();
    const step = (now) => {
      const progress = Math.min(1, (now - start) / ms);
      let left = progress * total, i = 0;
      while (i < lengths.length - 1 && left > lengths[i]) { left -= lengths[i]; i += 1; }
      const f = lengths[i] ? Math.min(1, left / lengths[i]) : 1;
      const lat = path[i][0] + (path[i + 1][0] - path[i][0]) * f, lon = path[i][1] + (path[i + 1][1] - path[i][1]) * f;
      this.marker = { position: { atLocation: { latitude: lat, longitude: lon } }, label, arrived: progress >= 1 };
      this.drawOverlay();
      if (progress < 1) this.journeyFrame = requestAnimationFrame(step);
      else { this.journeyFrame = null; onDone && onDone(); }
    };
    this.journeyFrame = requestAnimationFrame(step);
  }

  stopJourney() {
    if (this.journeyFrame) cancelAnimationFrame(this.journeyFrame);
    this.journeyFrame = null; this.replayRoutes = null; this.marker = null;
  }

  setMarker(marker) { this.marker = marker || null; this.drawOverlay(); }
  get playing() { return !!this.player?.playing; }
  play() { this.player?.play(); }
  pause() { this.player?.pause(); }
  step() { this.player?.step(); }
  back() { this.player?.back(); }
  replay() { this.player?.replay(); }
  setSpeed(ms) { this.player?.setSpeed(ms); }
  zoom(delta) { this.zoomAt(delta > 0 ? 1.22 : 0.82); }
  destroy() {
    this.player?.destroy();
    this.resizeObserver?.disconnect();
    this.element.remove();
  }
}


export function buildWayChains(edges) {
  const incident = new Map();
  const visited = new Set();
  const add = (vertex, edge) => {
    if (!incident.has(vertex)) incident.set(vertex, []);
    incident.get(vertex).push(edge);
  };
  for (const edge of edges) {
    add(Number(edge[0]), edge);
    add(Number(edge[1]), edge);
  }
  const chains = [];
  const starts = [...incident.entries()].sort((a, b) => a[1].length - b[1].length).map(([vertex]) => vertex);
  for (const start of starts) {
    for (const firstEdge of incident.get(start) || []) {
      const firstId = Number(firstEdge[2]);
      if (visited.has(firstId)) continue;
      const chain = [];
      let current = start;
      let edge = firstEdge;
      let guard = 0;
      while (edge && guard++ <= edges.length + 1) {
        const edgeId = Number(edge[2]);
        if (visited.has(edgeId)) break;
        visited.add(edgeId);
        const a = Number(edge[0]), b = Number(edge[1]);
        const next = current === a ? b : a;
        chain.push({ vertex: current, distanceKm: Number(edge[6]) || 0 });
        current = next;
        const nextEdges = (incident.get(current) || []).filter((candidate) => !visited.has(Number(candidate[2])));
        if (nextEdges.length !== 1) {
          if (nextEdges.length === 0) break;
          // A junction can split one named way into multiple drawable chains.
          break;
        }
        edge = nextEdges[0];
      }
      if (chain.length) {
        chain.push({ vertex: current, distanceKm: 0 });
        chains.push(chain);
      }
    }
  }
  return chains;
}

function typePriority(type) {
  if (type === 'Hospital') return 3;
  if (type === 'AmbulanceBase') return 2;
  return 1;
}

function eventHasPoints(event) {
  return !!event?.vertexPoint && !!event?.neighbourPoint &&
    Number.isFinite(Number(event.vertexPoint.latitude)) && Number.isFinite(Number(event.vertexPoint.longitude)) &&
    Number.isFinite(Number(event.neighbourPoint.latitude)) && Number.isFinite(Number(event.neighbourPoint.longitude));
}

function distanceToSegment(px, py, ax, ay, bx, by) {
  const dx = bx - ax, dy = by - ay;
  const lengthSquared = dx * dx + dy * dy;
  if (!lengthSquared) return Math.hypot(px - ax, py - ay);
  const t = clamp(((px - ax) * dx + (py - ay) * dy) / lengthSquared, 0, 1);
  return Math.hypot(px - (ax + t * dx), py - (ay + t * dy));
}
