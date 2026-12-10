// layout.js - places the locations on a plain diagram when there are no verified
// coordinates. This is ONLY drawing (a force-directed layout). It is NOT geographic
// and it does NOT calculate routes: routes always come from the C++ backend.

// nodes: [{id}], edges: [{from, to, distanceKm}]. Returns Map(id -> {x, y}).
// Deterministic: the same input always gives the same picture.
export function computeLayout(nodes, edges, options = {}) {
  const width = options.width || 1000;
  const height = options.height || 700;
  const padding = options.padding || 60;
  const iterations = options.iterations || 420;
  const count = nodes.length;
  const result = new Map();
  if (count === 0) return result;
  if (count === 1) { result.set(nodes[0].id, { x: width / 2, y: height / 2 }); return result; }

  const index = new Map(nodes.map((node, i) => [node.id, i]));
  const links = [];
  let total = 0;
  for (const edge of edges) {
    const a = index.get(edge.from);
    const b = index.get(edge.to);
    if (a === undefined || b === undefined || a === b) continue;
    const distance = Number(edge.distanceKm) > 0 ? Number(edge.distanceKm) : 1;
    links.push({ a, b, distance });
    total += distance;
  }
  const averageDistance = links.length ? total / links.length : 1;

  const k = Math.sqrt((width * height) / count) * 0.8;       // ideal spacing
  const px = new Array(count);
  const py = new Array(count);
  const radius = Math.min(width, height) * 0.36;
  for (let i = 0; i < count; i++) {                           // start on a circle
    const angle = (2 * Math.PI * i) / count;
    px[i] = width / 2 + radius * Math.cos(angle);
    py[i] = height / 2 + radius * Math.sin(angle);
  }

  for (let step = 0; step < iterations; step++) {
    const temperature = (1 - step / iterations) * 0.12 * Math.min(width, height) + 0.5;
    const dx = new Array(count).fill(0);
    const dy = new Array(count).fill(0);

    for (let i = 0; i < count; i++) {                         // every pair pushes apart
      for (let j = i + 1; j < count; j++) {
        let ex = px[i] - px[j];
        let ey = py[i] - py[j];
        let d = Math.hypot(ex, ey);
        if (d < 0.01) { ex = (i % 2 ? 1 : -1) * 0.1; ey = (j % 2 ? 1 : -1) * 0.1; d = Math.hypot(ex, ey); }
        const push = (k * k) / d;
        dx[i] += (ex / d) * push; dy[i] += (ey / d) * push;
        dx[j] -= (ex / d) * push; dy[j] -= (ey / d) * push;
      }
    }
    for (const link of links) {                               // roads pull neighbours to a length
      const ex = px[link.a] - px[link.b];
      const ey = py[link.a] - py[link.b];
      const d = Math.max(Math.hypot(ex, ey), 0.01);
      const ideal = k * (0.55 + 0.45 * Math.sqrt(link.distance / averageDistance));
      const pull = ((d - ideal) * d) / k;
      dx[link.a] -= (ex / d) * pull; dy[link.a] -= (ey / d) * pull;
      dx[link.b] += (ex / d) * pull; dy[link.b] += (ey / d) * pull;
    }
    for (let i = 0; i < count; i++) {                         // move, limited by the temperature
      const length = Math.max(Math.hypot(dx[i], dy[i]), 0.01);
      const move = Math.min(length, temperature);
      px[i] += (dx[i] / length) * move;
      py[i] += (dy[i] / length) * move;
    }
  }

  // Scale and centre so the picture fills the drawing area.
  const minX = Math.min(...px), maxX = Math.max(...px);
  const minY = Math.min(...py), maxY = Math.max(...py);
  const spanX = Math.max(maxX - minX, 1), spanY = Math.max(maxY - minY, 1);
  const scale = Math.min((width - 2 * padding) / spanX, (height - 2 * padding) / spanY);
  const offsetX = (width - spanX * scale) / 2 - minX * scale;
  const offsetY = (height - spanY * scale) / 2 - minY * scale;
  nodes.forEach((node, i) => result.set(node.id, { x: px[i] * scale + offsetX, y: py[i] * scale + offsetY }));
  return result;
}
