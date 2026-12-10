// store.js - one place that holds the data fetched from the C++ API, with polling.
// Pages read from here and re-render when it changes. Nothing is invented: every value
// comes from the server, and while the server cannot be reached the old values stay visible
// with an "offline" indication.
import { api, ApiError } from './api.js';

const SETTINGS_KEY = 'resq.settings';
const DEFAULT_SETTINGS = { autoRefresh: true, intervalMs: 5000 };

const state = {
  connection: 'connecting',   // connecting | online | offline
  lastUpdated: null,
  lastError: null,
  dashboard: null,
  map: null,
  ambulances: null,
  hospitals: null,
  emergencies: null,
  traffic: null
};

const listeners = new Set();
let timer = null;
let inflight = null;

function loadSettings() {
  try {
    const saved = JSON.parse(localStorage.getItem(SETTINGS_KEY) || 'null');
    if (saved && typeof saved === 'object') {
      return {
        autoRefresh: saved.autoRefresh !== false,
        intervalMs: [3000, 5000, 10000, 30000].includes(saved.intervalMs) ? saved.intervalMs : DEFAULT_SETTINGS.intervalMs
      };
    }
  } catch (_) { /* storage unavailable: use defaults */ }
  return { ...DEFAULT_SETTINGS };
}
let settings = loadSettings();

function notify() { for (const listener of listeners) { try { listener(state); } catch (e) { console.error(e); } } }

export const store = {
  state,
  subscribe(listener) { listeners.add(listener); return () => listeners.delete(listener); },

  get settings() { return settings; },
  saveSettings(next) {
    settings = { ...settings, ...next };
    try { localStorage.setItem(SETTINGS_KEY, JSON.stringify(settings)); } catch (_) { /* ignore */ }
    this.restartPolling();
  },

  // Fetches the live data. Concurrent calls share one request.
  refresh({ includeStatic = false } = {}) {
    if (inflight) return inflight;
    inflight = (async () => {
      try {
        const needStatic = includeStatic || !state.map || !state.hospitals;
        const jobs = [api.dashboard(), api.ambulances(), api.emergencies(), api.traffic()];
        if (needStatic) jobs.push(api.map(), api.hospitals());
        const [dashboard, ambulances, emergencies, traffic, map, hospitals] = await Promise.all(jobs);
        state.dashboard = dashboard;
        state.ambulances = ambulances.ambulances;
        state.emergencies = emergencies.emergencies;
        state.traffic = traffic;
        if (needStatic) { state.map = map; state.hospitals = hospitals.hospitals; }
        state.connection = 'online';
        state.lastError = null;
        state.lastUpdated = Date.now();
      } catch (error) {
        const apiError = error instanceof ApiError ? error : new ApiError({ status: 0, code: 'UNEXPECTED', message: 'Unexpected error while loading data.' });
        state.connection = apiError.network ? 'offline' : 'online';
        state.lastError = apiError;
      } finally {
        inflight = null;
        notify();
      }
      return state;
    })();
    return inflight;
  },

  // Polls the server. While a simulated trip is En Route it polls faster (every 1.5 s at most)
  // so the progress bar moves and the trip completes on screen.
  startPolling() {
    this.stopPolling();
    if (!settings.autoRefresh) return;
    const delay = () => ((state.emergencies || []).some((e) => e.status === 'En Route') ? Math.min(settings.intervalMs, 1500) : settings.intervalMs);
    const loop = () => {
      timer = setTimeout(async () => {
        if (!document.hidden) await this.refresh();
        if (timer !== null) loop();
      }, delay());
    };
    loop();
  },
  stopPolling() { if (timer) { clearTimeout(timer); timer = null; } },
  restartPolling() { this.stopPolling(); this.startPolling(); },

  // ---- lookups (all from server data) ----
  location(id) { return (state.map?.locations || []).find((l) => l.id === id) || null; },
  locationName(id) { return this.location(id)?.name || id || '—'; },
  emergency(id) { return (state.emergencies || []).find((e) => e.id === id) || null; },
  ambulance(id) { return (state.ambulances || []).find((a) => a.id === id) || null; },
  trafficLevels() { return new Map((state.traffic?.roads || []).map((r) => [r.roadId, r.level])); },
  hospital(id) { return (state.hospitals || []).find((x) => x.id === id) || null; },
  waitingQueue() { return (state.emergencies || []).filter((e) => e.status === 'Pending').sort((a, b) => a.queuePosition - b.queuePosition); },
  activeEmergencies() { return (state.emergencies || []).filter((e) => e.status === 'Assigned' || e.status === 'En Route'); }
};
