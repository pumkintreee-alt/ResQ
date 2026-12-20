#!/usr/bin/env node
/**
 * ResQ one-time OpenStreetMap road-network importer.
 *
 * Downloads routable road ways for the bounding box containing data/map.json,
 * builds a candidate node/segment network, and reports the nearest mapped road
 * segment for every existing ResQ location. It DOES NOT modify map.json and it
 * DOES NOT automatically mark any location as verified or attach it to a road.
 *
 * Usage:
 *   node tools/import_osm_roads.mjs
 *   node tools/import_osm_roads.mjs --map data/map.json --out data/osm_road_network_candidate.json
 *   node tools/import_osm_roads.mjs --osm-file path/to/overpass-response.json
 */

import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const SCRIPT_DIR = path.dirname(fileURLToPath(import.meta.url));
const PROJECT_ROOT = path.resolve(SCRIPT_DIR, '..');
const DEFAULT_MAP = path.join(PROJECT_ROOT, 'data', 'map.json');
const DEFAULT_OUTPUT = path.join(PROJECT_ROOT, 'data', 'osm_road_network_candidate.json');
const DEFAULT_REPORT = path.join(PROJECT_ROOT, 'docs', 'setup', 'OSM_ROAD_IMPORT_REPORT.md');
const DEFAULT_ENDPOINTS = [
  // Public instances listed by the OpenStreetMap Wiki. They are best-effort
  // community services, so use one request at a time and fail over only on
  // server/network failures (not on query errors or rate limits).
  'https://overpass.private.coffee/api/interpreter',
  'https://maps.mail.ru/osm/tools/overpass/api/interpreter',
  'https://overpass-api.de/api/interpreter'
];
const USER_AGENT = 'ResQ-Educational-OSM-Importer/1.0';
const ROAD_CLASSES = [
  'motorway', 'trunk', 'primary', 'secondary', 'tertiary',
  'unclassified', 'residential', 'living_street', 'service', 'road'
];
const DENIED_ACCESS = new Set(['no', 'private']);

export function haversineKm(a, b) {
  const earthRadiusKm = 6371.0088;
  const toRadians = (degrees) => degrees * Math.PI / 180;
  const lat1 = toRadians(a.latitude);
  const lat2 = toRadians(b.latitude);
  const deltaLat = lat2 - lat1;
  const deltaLon = toRadians(b.longitude - a.longitude);
  const sinLat = Math.sin(deltaLat / 2);
  const sinLon = Math.sin(deltaLon / 2);
  const h = sinLat * sinLat + Math.cos(lat1) * Math.cos(lat2) * sinLon * sinLon;
  return 2 * earthRadiusKm * Math.asin(Math.min(1, Math.sqrt(h)));
}

function localXY(point, referenceLatitude) {
  const metresPerDegreeLatitude = 111320;
  const metresPerDegreeLongitude = 111320 * Math.cos(referenceLatitude * Math.PI / 180);
  return {
    x: point.longitude * metresPerDegreeLongitude,
    y: point.latitude * metresPerDegreeLatitude
  };
}

export function closestPointOnSegment(point, start, end) {
  const referenceLatitude = (point.latitude + start.latitude + end.latitude) / 3;
  const p = localXY(point, referenceLatitude);
  const a = localXY(start, referenceLatitude);
  const b = localXY(end, referenceLatitude);
  const dx = b.x - a.x;
  const dy = b.y - a.y;
  const lengthSquared = dx * dx + dy * dy;
  const rawT = lengthSquared === 0 ? 0 : ((p.x - a.x) * dx + (p.y - a.y) * dy) / lengthSquared;
  const t = Math.max(0, Math.min(1, rawT));
  const projected = {
    latitude: start.latitude + (end.latitude - start.latitude) * t,
    longitude: start.longitude + (end.longitude - start.longitude) * t
  };
  return { ...projected, fraction: t, distanceMeters: haversineKm(point, projected) * 1000 };
}

export function buildOverpassQuery(bounds) {
  const { south, west, north, east } = bounds;
  const bbox = [south, west, north, east].map((v) => Number(v).toFixed(6)).join(',');
  const classes = ROAD_CLASSES.join('|');
  return `[out:json][timeout:90];way["highway"~"^(${classes})$"](${bbox});out body;>;out skel qt;`;
}

function parseSpeedKmh(value) {
  if (!value || typeof value !== 'string') return null;
  const match = value.trim().match(/^(\d+(?:\.\d+)?)\s*(mph|km\/h|kmh)?$/i);
  if (!match) return null;
  const speed = Number(match[1]);
  if (!Number.isFinite(speed) || speed <= 0) return null;
  return /^mph$/i.test(match[2] || '') ? speed * 1.609344 : speed;
}

function deniedByAccess(tags) {
  // Prefer the most specific motor-vehicle access tag over the general access tag.
  for (const key of ['motor_vehicle', 'motorcar', 'vehicle', 'access']) {
    if (tags[key] === undefined) continue;
    return DENIED_ACCESS.has(String(tags[key]).toLowerCase());
  }
  return false;
}

function oneWayDirection(tags) {
  const value = String(tags.oneway || '').toLowerCase();
  if (value === '-1') return 'reverse';
  if (value === 'no' || value === '0' || value === 'false') return 'both';
  if (['yes', '1', 'true'].includes(value) ||
      (!value && String(tags.junction || '').toLowerCase() === 'roundabout')) {
    return 'forward';
  }
  return 'both';
}

function deriveBounds(locations, paddingDegrees = 0.008) {
  const points = locations.filter((item) =>
    Number.isFinite(item.latitude) && Number.isFinite(item.longitude));
  if (!points.length) throw new Error('map.json has no locations with valid coordinates.');
  return {
    south: Math.min(...points.map((p) => p.latitude)) - paddingDegrees,
    west: Math.min(...points.map((p) => p.longitude)) - paddingDegrees,
    north: Math.max(...points.map((p) => p.latitude)) + paddingDegrees,
    east: Math.max(...points.map((p) => p.longitude)) + paddingDegrees
  };
}

function classifySnap(distanceMeters, suggestedLimitMeters) {
  if (distanceMeters <= 30) return 'very_close_review_required';
  if (distanceMeters <= 100) return 'plausible_review_required';
  if (distanceMeters <= suggestedLimitMeters) return 'manual_review_required';
  return 'outside_suggested_limit';
}

function weakComponentCount(nodeIds, segments) {
  const neighbours = new Map(nodeIds.map((id) => [id, []]));
  for (const edge of segments) {
    if (!neighbours.has(edge.from) || !neighbours.has(edge.to)) continue;
    neighbours.get(edge.from).push(edge.to);
    neighbours.get(edge.to).push(edge.from);
  }
  const visited = new Set();
  let components = 0;
  for (const id of nodeIds) {
    if (visited.has(id)) continue;
    components += 1;
    const queue = [id];
    visited.add(id);
    for (let cursor = 0; cursor < queue.length; cursor += 1) {
      for (const next of neighbours.get(queue[cursor]) || []) {
        if (!visited.has(next)) {
          visited.add(next);
          queue.push(next);
        }
      }
    }
  }
  return components;
}

export function buildCandidateNetwork(osm, map, options = {}) {
  if (!osm || !Array.isArray(osm.elements)) throw new Error('OSM response must contain an elements array.');
  if (!map || !Array.isArray(map.locations)) throw new Error('map.json must contain a locations array.');

  const maxSnapMeters = Number(options.maxSnapMeters ?? 250);
  if (!Number.isFinite(maxSnapMeters) || maxSnapMeters <= 0) {
    throw new Error('--max-snap-meters must be a positive number.');
  }

  const osmNodes = new Map();
  const ways = [];
  for (const element of osm.elements) {
    if (element.type === 'node' && Number.isFinite(element.lat) && Number.isFinite(element.lon)) {
      osmNodes.set(String(element.id), { latitude: element.lat, longitude: element.lon });
    } else if (element.type === 'way' && Array.isArray(element.nodes)) {
      ways.push(element);
    }
  }

  const usedNodeIds = new Set();
  const segments = [];
  for (const way of ways) {
    const tags = way.tags || {};
    const highway = String(tags.highway || '').toLowerCase();
    if (!ROAD_CLASSES.includes(highway) || deniedByAccess(tags)) continue;
    const direction = oneWayDirection(tags);
    const wayNodes = way.nodes.map(String);
    for (let i = 0; i + 1 < wayNodes.length; i += 1) {
      const fromNode = osmNodes.get(wayNodes[i]);
      const toNode = osmNodes.get(wayNodes[i + 1]);
      if (!fromNode || !toNode) continue;
      const distanceKm = haversineKm(fromNode, toNode);
      if (!Number.isFinite(distanceKm) || distanceKm <= 0) continue;
      usedNodeIds.add(wayNodes[i]);
      usedNodeIds.add(wayNodes[i + 1]);
      segments.push({
        id: `osmway:${way.id}:${i}`,
        osmWayId: String(way.id),
        from: `osm:${wayNodes[i]}`,
        to: `osm:${wayNodes[i + 1]}`,
        direction,
        distanceKm: Number(distanceKm.toFixed(6)),
        roadName: String(tags.name || tags.ref || `${highway} road`),
        highway,
        maxSpeedKmh: parseSpeedKmh(tags.maxspeed),
        surface: tags.surface || null,
        service: tags.service || null,
        geometry: [
          [fromNode.latitude, fromNode.longitude],
          [toNode.latitude, toNode.longitude]
        ]
      });
    }
  }

  const nodes = [...usedNodeIds].map((osmNodeId) => {
    const coordinate = osmNodes.get(osmNodeId);
    return {
      id: `osm:${osmNodeId}`,
      osmNodeId,
      latitude: coordinate.latitude,
      longitude: coordinate.longitude,
      nodeType: 'OSM road node'
    };
  });

  const anchorSnaps = [];
  for (const location of map.locations) {
    if (!Number.isFinite(location.latitude) || !Number.isFinite(location.longitude)) {
      anchorSnaps.push({
        locationId: location.id,
        locationName: location.name,
        status: 'missing_coordinates',
        distanceMeters: null
      });
      continue;
    }
    const point = { latitude: location.latitude, longitude: location.longitude };
    let nearest = null;
    for (const segment of segments) {
      const start = osmNodes.get(segment.from.slice(4));
      const end = osmNodes.get(segment.to.slice(4));
      const projection = closestPointOnSegment(point, start, end);
      if (!nearest || projection.distanceMeters < nearest.distanceMeters) {
        nearest = {
          segmentId: segment.id,
          osmWayId: segment.osmWayId,
          roadName: segment.roadName,
          highway: segment.highway,
          direction: segment.direction,
          projectedLatitude: Number(projection.latitude.toFixed(7)),
          projectedLongitude: Number(projection.longitude.toFixed(7)),
          segmentFraction: Number(projection.fraction.toFixed(6)),
          distanceMeters: Number(projection.distanceMeters.toFixed(1))
        };
      }
    }
    if (!nearest) {
      anchorSnaps.push({
        locationId: location.id,
        locationName: location.name,
        status: 'no_mapped_road_found',
        distanceMeters: null
      });
    } else {
      anchorSnaps.push({
        locationId: location.id,
        locationName: location.name,
        originalCoordinates: { latitude: location.latitude, longitude: location.longitude },
        status: classifySnap(nearest.distanceMeters, maxSnapMeters),
        verified: false,
        ...nearest
      });
    }
  }

  const bounds = deriveBounds(map.locations);
  return {
    schemaVersion: 1,
    datasetType: 'RESQ_OSM_ROAD_NETWORK_CANDIDATE',
    generatedAtUtc: new Date().toISOString(),
    source: 'OpenStreetMap via Overpass API',
    license: 'Open Database License (ODbL) 1.0',
    attribution: '© OpenStreetMap contributors',
    importantNotice: 'CANDIDATE DATA ONLY. Do not use for dispatch until anchor coordinates, road access, connectivity and route geometry have been reviewed. No location has been marked verified and no anchor has been connected automatically.',
    queryBounds: bounds,
    suggestedSnapLimitMeters: maxSnapMeters,
    originalLocations: map.locations.map((location) => ({
      id: location.id,
      name: location.name,
      type: location.type,
      latitude: location.latitude,
      longitude: location.longitude,
      previouslyVerified: location.verified === true
    })),
    nodes,
    roadSegments: segments,
    anchorSnaps,
    summary: {
      osmWaysReturned: ways.length,
      routableWaysUsed: new Set(segments.map((segment) => segment.osmWayId)).size,
      routingNodes: nodes.length,
      roadSegments: segments.length,
      weaklyConnectedComponents: weakComponentCount(nodes.map((node) => node.id), segments),
      anchorLocations: map.locations.length,
      anchorsWithRoadMatch: anchorSnaps.filter((item) => item.segmentId).length,
      anchorsWithinSuggestedSnapLimit: anchorSnaps.filter((item) =>
        Number.isFinite(item.distanceMeters) && item.distanceMeters <= maxSnapMeters).length,
      anchorsStillRequireManualVerification: anchorSnaps.length
    }
  };
}

function parseArgs(argv) {
  const args = {
    map: DEFAULT_MAP,
    out: DEFAULT_OUTPUT,
    report: DEFAULT_REPORT,
    osmFile: null,
    endpoint: process.env.OVERPASS_ENDPOINT || null,
    maxSnapMeters: 250
  };
  for (let i = 0; i < argv.length; i += 1) {
    const key = argv[i];
    if (key === '--map') args.map = path.resolve(argv[++i] || '');
    else if (key === '--out') args.out = path.resolve(argv[++i] || '');
    else if (key === '--report') args.report = path.resolve(argv[++i] || '');
    else if (key === '--osm-file') args.osmFile = path.resolve(argv[++i] || '');
    else if (key === '--endpoint') args.endpoint = argv[++i] || args.endpoint;
    else if (key === '--max-snap-meters') args.maxSnapMeters = Number(argv[++i]);
    else if (key === '--help' || key === '-h') args.help = true;
    else throw new Error(`Unknown argument: ${key}`);
  }
  return args;
}

function makeReport(candidate) {
  const rows = candidate.anchorSnaps.map((item) => {
    const distance = Number.isFinite(item.distanceMeters) ? `${item.distanceMeters.toFixed(1)} m` : 'No match';
    return `| ${item.locationId} | ${item.locationName.replaceAll('|', '\\|')} | ${item.roadName || '—'} | ${distance} | ${item.status} |`;
  });
  return [
    '# ResQ OpenStreetMap road import report',
    '',
    `Generated: ${candidate.generatedAtUtc}`,
    '',
    '> **Candidate only.** No coordinates were verified and no anchor was automatically connected to the road graph. Review every location match before integrating this network into ResQ.',
    '',
    '## Network summary',
    '',
    `- OSM ways returned: ${candidate.summary.osmWaysReturned}`,
    `- Routable ways used: ${candidate.summary.routableWaysUsed}`,
    `- Routing nodes: ${candidate.summary.routingNodes}`,
    `- Road segments: ${candidate.summary.roadSegments}`,
    `- Weakly connected components: ${candidate.summary.weaklyConnectedComponents}`,
    `- Anchors with a nearest-road match: ${candidate.summary.anchorsWithRoadMatch}/${candidate.summary.anchorLocations}`,
    `- Anchors within the suggested ${candidate.suggestedSnapLimitMeters} m limit: ${candidate.summary.anchorsWithinSuggestedSnapLimit}/${candidate.summary.anchorLocations}`,
    '',
    '## Location-to-road matches',
    '',
    '| ID | ResQ location | Nearest OSM road | Distance | Review status |',
    '|---|---|---|---:|---|',
    ...rows,
    '',
    '## Review checklist',
    '',
    '- [ ] Verify the real-world position of every ResQ hospital, base and pickup landmark.',
    '- [ ] Check each suggested road match against a current map or local knowledge.',
    '- [ ] Check one-way directions, private access, road closures and vehicle restrictions.',
    '- [ ] Confirm every dispatch location connects to the road graph.',
    '- [ ] Review network gaps and route geometry before replacing `data/map.json`.',
    '',
    '## Source and attribution',
    '',
    '- Source: OpenStreetMap contributors, retrieved through the Overpass API.',
    '- License: Open Database License (ODbL) 1.0. Attribution: © OpenStreetMap contributors.',
    '- This report is a connectivity and proximity aid, not a survey of legal road access or real ambulance travel times.',
    ''
  ].join('\n');
}

function endpointList(preferredEndpoint = null) {
  const endpoints = preferredEndpoint
    ? [preferredEndpoint, ...DEFAULT_ENDPOINTS.filter((item) => item !== preferredEndpoint)]
    : [...DEFAULT_ENDPOINTS];
  return [...new Set(endpoints)];
}

function sleep(milliseconds) {
  return new Promise((resolve) => setTimeout(resolve, milliseconds));
}

function retryAfterMilliseconds(response) {
  const value = response.headers?.get?.('retry-after');
  if (!value) return null;
  const seconds = Number(value);
  if (Number.isFinite(seconds) && seconds >= 0) return seconds * 1000;
  const date = Date.parse(value);
  return Number.isFinite(date) ? Math.max(0, date - Date.now()) : null;
}

/**
 * Fetch one bounded OSM extract. Fail over to another listed public instance
 * only for transient server/network failures. Do not retry rate limits (429)
 * or invalid requests (4xx): those need user action, not more requests.
 * options is injectable so fallback behaviour can be unit tested offline.
 */
export async function fetchOsm(bounds, preferredEndpoint = null, options = {}) {
  const query = buildOverpassQuery(bounds);
  const fetchImpl = options.fetchImpl || fetch;
  const wait = options.wait || sleep;
  const timeoutMs = options.timeoutMs || 150000;
  const endpoints = Array.isArray(preferredEndpoint)
    ? [...new Set(preferredEndpoint)]
    : endpointList(preferredEndpoint);
  const failures = [];

  for (let index = 0; index < endpoints.length; index += 1) {
    const endpoint = endpoints[index];
    try {
      const response = await fetchImpl(endpoint, {
        method: 'POST',
        headers: {
          'content-type': 'application/x-www-form-urlencoded; charset=UTF-8',
          'user-agent': USER_AGENT,
          'accept': 'application/json'
        },
        body: new URLSearchParams({ data: query }),
        signal: AbortSignal.timeout(timeoutMs)
      });

      if (response.ok) {
        const data = await response.json();
        if (!data || !Array.isArray(data.elements)) {
          throw new Error(`Endpoint ${endpoint} returned HTTP 200 but not valid Overpass JSON.`);
        }
        return data;
      }

      const body = (await response.text()).slice(0, 500);
      if (response.status === 429) {
        const retryMs = retryAfterMilliseconds(response);
        const waitMessage = retryMs === null
          ? ' Wait at least 30 seconds before trying again.'
          : ` Retry-After requests a wait of ${Math.ceil(retryMs / 1000)} seconds.`;
        throw new Error(`Overpass endpoint ${endpoint} returned HTTP 429 (rate limited).${waitMessage} Do not immediately retry or switch endpoints to bypass the limit. ${body}`);
      }
      if (response.status >= 400 && response.status < 500) {
        throw new Error(`Overpass endpoint ${endpoint} returned HTTP ${response.status}; this is not treated as a temporary capacity failure. Check the query or endpoint. ${body}`);
      }
      failures.push(`${endpoint}: HTTP ${response.status} ${body}`);
    } catch (error) {
      // Explicit HTTP errors that need user action must stop here.
      if (/returned HTTP 429|returned HTTP 4\d\d/.test(error.message)) throw error;
      failures.push(`${endpoint}: ${error.message}`);
    }

    if (index + 1 < endpoints.length) {
      process.stdout.write(`Overpass endpoint unavailable; trying the next public instance (${index + 2}/${endpoints.length})...\n`);
      // Brief pause between mirrors avoids issuing several requests at once.
      await wait(3000);
    }
  }

  throw new Error([
    'All configured Overpass endpoints failed. No candidate files were written.',
    ...failures.map((item) => `- ${item}`),
    'Wait a while and run the importer once more. Avoid repeated rapid retries.'
  ].join('\n'));
}

function printHelp() {
  process.stdout.write([
    'ResQ OpenStreetMap road-network candidate importer',
    '',
    'Usage: node tools/import_osm_roads.mjs [options]',
    '',
    'Options:',
    '  --map PATH               Input ResQ map.json',
    '  --out PATH               Candidate JSON output path',
    '  --report PATH            Markdown review report path',
    '  --osm-file PATH          Use a previously downloaded Overpass JSON response',
    '  --endpoint URL           Preferred Overpass endpoint; other public instances are fallbacks',
    '  --max-snap-meters N      Review threshold only; default 250 metres',
    '  --help                   Show this help',
    ''
  ].join('\n'));
}

async function main() {
  const args = parseArgs(process.argv.slice(2));
  if (args.help) return printHelp();
  const map = JSON.parse(await fs.readFile(args.map, 'utf8'));
  if (!Array.isArray(map.locations)) throw new Error('Input map.json has no locations array.');
  const bounds = deriveBounds(map.locations);
  const osm = args.osmFile
    ? JSON.parse(await fs.readFile(args.osmFile, 'utf8'))
    : await fetchOsm(bounds, args.endpoint);
  const candidate = buildCandidateNetwork(osm, map, { maxSnapMeters: args.maxSnapMeters });
  await fs.mkdir(path.dirname(args.out), { recursive: true });
  await fs.mkdir(path.dirname(args.report), { recursive: true });
  await fs.writeFile(args.out, `${JSON.stringify(candidate, null, 2)}\n`, 'utf8');
  await fs.writeFile(args.report, makeReport(candidate), 'utf8');
  process.stdout.write(`OSM candidate created.\n`);
  process.stdout.write(`Road segments: ${candidate.summary.roadSegments}\n`);
  process.stdout.write(`Routing nodes: ${candidate.summary.routingNodes}\n`);
  process.stdout.write(`Location matches: ${candidate.summary.anchorsWithRoadMatch}/${candidate.summary.anchorLocations}\n`);
  process.stdout.write(`Within ${candidate.suggestedSnapLimitMeters} m: ${candidate.summary.anchorsWithinSuggestedSnapLimit}/${candidate.summary.anchorLocations}\n`);
  process.stdout.write(`Network components: ${candidate.summary.weaklyConnectedComponents}\n`);
  process.stdout.write(`Candidate: ${args.out}\nReport: ${args.report}\n`);
  process.stdout.write('Reminder: candidate only; verify all location matches before routing integration.\n');
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  main().catch((error) => {
    process.stderr.write(`OSM import failed: ${error.message}\n`);
    process.exitCode = 1;
  });
}
