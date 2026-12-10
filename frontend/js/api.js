// api.js - the ONLY place that talks to the C++ backend.
// Every dispatch decision and every shortest-path calculation is made by C++;
// this module just sends requests and returns what the server answered.

const REQUEST_TIMEOUT_MS = 12000;

export class ApiError extends Error {
  constructor({ status, code, message, network = false }) {
    super(message);
    this.name = 'ApiError';
    this.status = status;     // HTTP status, 0 when the server could not be reached
    this.code = code;         // e.g. "AMBULANCE_BUSY", "NETWORK", "TIMEOUT"
    this.network = network;   // true when there was no answer at all
  }
}

async function request(method, path, body) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), REQUEST_TIMEOUT_MS);
  const headers = { Accept: 'application/json' };
  if (body !== undefined) headers['Content-Type'] = 'application/json';

  let response;
  try {
    // globalThis.fetch is looked up at call time so tests can replace it.
    response = await globalThis.fetch(path, {
      method,
      headers,
      body: body === undefined ? undefined : JSON.stringify(body),
      signal: controller.signal,
      cache: 'no-store'
    });
  } catch (error) {
    const timedOut = error && error.name === 'AbortError';
    throw new ApiError({
      status: 0,
      code: timedOut ? 'TIMEOUT' : 'NETWORK',
      network: true,
      message: timedOut
        ? 'The server took too long to answer.'
        : 'Cannot reach the ResQ server. Check that resq_server is running.'
    });
  } finally {
    clearTimeout(timer);
  }

  let data = null;
  const text = await response.text();
  if (text) {
    try { data = JSON.parse(text); } catch (_) { data = null; }
  }

  if (!response.ok) {
    const problem = data && data.error ? data.error : {};
    throw new ApiError({
      status: response.status,
      code: problem.code || `HTTP_${response.status}`,
      message: problem.message || `The server answered with status ${response.status}.`
    });
  }
  if (data === null) {
    throw new ApiError({ status: response.status, code: 'BAD_RESPONSE', message: 'The server sent an unreadable response.' });
  }
  return data;
}

const enc = encodeURIComponent;

export const api = {
  health: () => request('GET', '/api/health'),
  dashboard: () => request('GET', '/api/dashboard'),
  map: () => request('GET', '/api/map'),
  ambulances: () => request('GET', '/api/ambulances'),
  hospitals: (emergencyId) => request('GET', emergencyId ? `/api/hospitals?emergencyId=${enc(emergencyId)}` : '/api/hospitals'),
  emergencies: (status) => request('GET', status ? `/api/emergencies?status=${enc(status)}` : '/api/emergencies'),
  nextEmergency: () => request('GET', '/api/emergencies/next'),
  emergency: (id) => request('GET', `/api/emergencies/${enc(id)}`),
  createEmergency: (payload) => request('POST', '/api/emergencies', payload),
  recommend: (emergencyId) => request('POST', '/api/dispatch/recommend', emergencyId ? { emergencyId } : {}),
  confirm: (emergencyId, ambulanceId) => request('POST', '/api/dispatch/confirm', { emergencyId, ambulanceId }),
  selectHospital: (emergencyId, hospitalId) => request('PUT', `/api/emergencies/${enc(emergencyId)}/hospital`, { hospitalId }),
  updateStatus: (emergencyId, status) => request('PATCH', `/api/emergencies/${enc(emergencyId)}/status`, { status }),
  route: (from, to) => request('GET', `/api/routes?from=${enc(from)}&to=${enc(to)}`),
  emergencyRoutes: (emergencyId) => request('GET', `/api/routes?emergencyId=${enc(emergencyId)}`),
  reset: () => request('POST', '/api/admin/reset', { confirm: true }),
  traffic: () => request('GET', '/api/traffic'),
  setTraffic: (roadId, level) => request('PUT', '/api/traffic', { roadId, level }),
  trafficPreset: (preset) => request('POST', '/api/traffic/preset', { preset }),
  trafficReset: () => request('POST', '/api/traffic/reset', {}),
  trace: (from, to) => request('GET', `/api/dijkstra/trace?from=${enc(from)}&to=${enc(to)}`),
  simulation: () => request('GET', '/api/simulation'),
  pauseSimulation: () => request('POST', '/api/simulation/pause', {}),
  resumeSimulation: () => request('POST', '/api/simulation/resume', {}),
  settings: () => request('GET', '/api/settings'),
  setSettings: (timeScale) => request('PUT', '/api/settings', { timeScale })
};
