import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile, writeFile, mkdtemp, rm } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';
import { buildCandidateNetwork, buildOverpassQuery, closestPointOnSegment, fetchOsm, haversineKm } from '../../tools/import_osm_roads.mjs';

const mapFixture = {
  locations: [
    { id: 'N01', name: 'Test Hospital', type: 'Hospital', latitude: 30.0, longitude: 67.0, verified: false },
    { id: 'N02', name: 'Test Pickup', type: 'PickupArea', latitude: 30.001, longitude: 67.001, verified: false }
  ]
};

const osmFixture = {
  elements: [
    { type: 'node', id: 1, lat: 30.0, lon: 67.0 },
    { type: 'node', id: 2, lat: 30.001, lon: 67.0 },
    { type: 'node', id: 3, lat: 30.002, lon: 67.0 },
    { type: 'node', id: 4, lat: 30.0, lon: 67.001 },
    { type: 'way', id: 100, nodes: [1, 2, 3], tags: { highway: 'primary', name: 'Example Road', oneway: 'yes', maxspeed: '50' } },
    { type: 'way', id: 101, nodes: [1, 4], tags: { highway: 'service', name: 'Private Access', access: 'private' } },
    { type: 'way', id: 102, nodes: [3, 4], tags: { highway: 'footway', name: 'Footpath' } }
  ]
};

test('haversine distance is positive and plausible for a short road segment', () => {
  const distance = haversineKm({ latitude: 30, longitude: 67 }, { latitude: 30.001, longitude: 67 });
  assert.ok(distance > 0.10 && distance < 0.12);
});

test('nearest point projection stays on the segment', () => {
  const projected = closestPointOnSegment(
    { latitude: 30.0005, longitude: 67.0001 },
    { latitude: 30, longitude: 67 },
    { latitude: 30.001, longitude: 67 }
  );
  assert.ok(projected.fraction > 0.45 && projected.fraction < 0.55);
  assert.ok(projected.distanceMeters > 9 && projected.distanceMeters < 12);
});

test('Overpass query requests only the selected routable road classes in a bounded area', () => {
  const query = buildOverpassQuery({ south: 30, west: 67, north: 30.01, east: 67.02 });
  assert.match(query, /30\.000000,67\.000000,30\.010000,67\.020000/);
  assert.match(query, /"highway"/);
  assert.match(query, /out body;>;out skel qt;/);
});

test('candidate preserves OSM road direction, names and speed while excluding private/foot ways', () => {
  const candidate = buildCandidateNetwork(osmFixture, mapFixture);
  assert.equal(candidate.summary.roadSegments, 2);
  assert.equal(candidate.summary.routableWaysUsed, 1);
  assert.equal(candidate.roadSegments[0].roadName, 'Example Road');
  assert.equal(candidate.roadSegments[0].direction, 'forward');
  assert.equal(candidate.roadSegments[0].maxSpeedKmh, 50);
  assert.equal(candidate.anchorSnaps.length, 2);
  assert.equal(candidate.anchorSnaps[0].verified, false);
  assert.equal(candidate.originalLocations[0].previouslyVerified, false);
  assert.match(candidate.importantNotice, /CANDIDATE DATA ONLY/);
});

test('reverse one-way and roundabout direction are interpreted correctly', () => {
  const reversed = { elements: [
    { type: 'node', id: 1, lat: 30, lon: 67 },
    { type: 'node', id: 2, lat: 30.001, lon: 67 },
    { type: 'way', id: 200, nodes: [1, 2], tags: { highway: 'secondary', oneway: '-1' } },
    { type: 'way', id: 201, nodes: [2, 1], tags: { highway: 'tertiary', junction: 'roundabout' } },
    { type: 'way', id: 202, nodes: [1, 2], tags: { highway: 'tertiary', junction: 'roundabout', oneway: 'no' } }
  ] };
  const candidate = buildCandidateNetwork(reversed, { locations: [
    { id: 'N01', name: 'Test point', latitude: 30, longitude: 67, verified: false }
  ] });
  assert.deepEqual(candidate.roadSegments.map((segment) => segment.direction), ['reverse', 'forward', 'both']);
});


test('CLI creates candidate JSON and a review report from a saved Overpass response', async () => {
  const temp = await mkdtemp(path.join(os.tmpdir(), 'resq-osm-test-'));
  try {
    const fixturePath = path.join(temp, 'osm.json');
    const mapPath = path.join(temp, 'map.json');
    const outputPath = path.join(temp, 'candidate.json');
    const reportPath = path.join(temp, 'report.md');
    await writeFile(fixturePath, JSON.stringify(osmFixture));
    await writeFile(mapPath, JSON.stringify(mapFixture));
    const scriptPath = fileURLToPath(new URL('../../tools/import_osm_roads.mjs', import.meta.url));
    const result = spawnSync(process.execPath, [scriptPath, '--map', mapPath, '--osm-file', fixturePath,
      '--out', outputPath, '--report', reportPath], { encoding: 'utf8' });
    assert.equal(result.status, 0, result.stderr);
    const candidate = JSON.parse(await readFile(outputPath, 'utf8'));
    const report = await readFile(reportPath, 'utf8');
    assert.equal(candidate.summary.roadSegments, 2);
    assert.match(report, /Location-to-road matches/);
    assert.match(report, /Candidate only/);
  } finally {
    await rm(temp, { recursive: true, force: true });
  }
});


test('fetchOsm fails over to the next endpoint after a temporary HTTP 502', async () => {
  const calls = [];
  const result = await fetchOsm(
    { south: 30, west: 67, north: 30.01, east: 67.01 },
    ['https://overpass-one.example/api/interpreter', 'https://overpass-two.example/api/interpreter'],
    {
      fetchImpl: async (url) => {
        calls.push(url);
        if (calls.length === 1) {
          return { ok: false, status: 502, text: async () => 'gateway busy' };
        }
        return { ok: true, json: async () => osmFixture };
      },
      wait: async () => {},
      timeoutMs: 1000
    }
  );
  assert.deepEqual(calls, [
    'https://overpass-one.example/api/interpreter',
    'https://overpass-two.example/api/interpreter'
  ]);
  assert.equal(result.elements.length, osmFixture.elements.length);
});

test('fetchOsm does not retry or bypass HTTP 429 rate limits', async () => {
  const calls = [];
  await assert.rejects(
    fetchOsm(
      { south: 30, west: 67, north: 30.01, east: 67.01 },
      ['https://overpass-one.example/api/interpreter', 'https://overpass-two.example/api/interpreter'],
      {
        fetchImpl: async (url) => {
          calls.push(url);
          return {
            ok: false,
            status: 429,
            headers: { get: () => '30' },
            text: async () => 'rate limited'
          };
        },
        wait: async () => {},
        timeoutMs: 1000
      }
    ),
    /HTTP 429.*Do not immediately retry or switch endpoints/
  );
  assert.equal(calls.length, 1);
});
