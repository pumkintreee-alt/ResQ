// about.js - settings, data status, connection check and the (confirmed) reset.
import { api } from '../api.js';
import { h, replaceChildren, runOnce, toast, banner, typedConfirmDialog } from '../ui.js';
import { icon } from '../icons.js';
import { isVerified } from '../geo.js';
import { resetSimulation } from '../actions.js';

export default {
  title: 'Settings / About',
  mount(root, { store }) {
    const connection = h('div', { class: 'stack-sm', 'data-testid': 'connection-panel' });
    const data = h('div', { 'data-testid': 'data-panel' });
    const mapSupport = h('div', { class: 'stack-sm', 'data-testid': 'map-support-panel' });
    const settingsBody = h('div', { class: 'stack-sm' });

    const kv = (rows) => h('dl', { class: 'kv' }, rows.map(([k, v]) => [h('dt', null, k), h('dd', null, v)]));
    const card = (iconName, title, ...children) => h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon(iconName), h('h2', null, title)), h('div', { class: 'card-body stack-sm' }, children));

    // ---- connection check ----
    let health = null;
    async function checkConnection(button) {
      await runOnce(button, async () => {
        const start = performance.now();
        try { const r = await api.health(); health = { ok: true, ms: Math.round(performance.now() - start), simulation: r.simulation }; }
        catch (error) { health = { ok: false, message: error.message }; }
        renderConnection();
      });
    }
    const checkButton = h('button', { class: 'btn btn-sm', type: 'button', 'data-testid': 'check-connection', onClick: (e) => checkConnection(e.currentTarget) }, icon('refresh'), 'Check connection');
    function renderConnection() {
      replaceChildren(connection, kv([
        ['Server', store.state.connection === 'online' ? 'Connected to the C++ backend' : store.state.connection === 'offline' ? 'Not reachable' : 'Connecting…'],
        ['Health check', health ? (health.ok ? `OK, answered in ${health.ms} ms (simulation mode: ${health.simulation ? 'yes' : 'no'})` : `Failed: ${health.message}`) : 'Not checked yet'],
        ['Data refresh', store.settings.autoRefresh ? `automatic, every ${store.settings.intervalMs / 1000} s` : 'manual only']]), checkButton);
    }

    // ---- data status ----
    function renderData() {
      const { dashboard, map } = store.state;
      if (!dashboard || !map) { replaceChildren(data, h('p', { class: 'hint' }, 'Loading…')); return; }
      replaceChildren(data, h('div', { class: 'stack-sm' },
        kv([['Locations', String(dashboard.counts.locations)], ['Roads', String(dashboard.counts.roads)], ['Hospitals', String(dashboard.counts.hospitals)],
          ['Ambulances (simulated)', String(dashboard.counts.ambulancesAvailable + dashboard.counts.ambulancesBusy)],
          ['Locations with field-verified coordinates', `${map.locations.filter(isVerified).length} of ${map.locations.length}`],
          ['Assumed average speed (ETAs)', `${dashboard.assumedAverageSpeedKmh} km/h`],
          ['Longest description', `${dashboard.limits.descriptionMaxLength} characters`]])));
    }

    // ---- map support ----
    let mapMessage = 'Not checked yet.';
    const mapButton = h('button', { class: 'btn btn-sm', type: 'button', 'data-testid': 'check-map', onClick: (e) => runOnce(e.currentTarget, async () => {
      const canvas = document.createElement('canvas');
      const supported = typeof canvas.getContext === 'function' && !!canvas.getContext('2d');
      mapMessage = supported
        ? 'Canvas map renderer is available. Live Dispatch draws the bounded OSM vector road network and C++ Dijkstra overlays in the same map panel.'
        : 'This browser does not provide the 2D canvas required by the ResQ vector map.';
      renderMapSupport();
    }) }, icon('map'), 'Check map support');
    function renderMapSupport() {
      replaceChildren(mapSupport, h('p', { 'data-testid': 'map-message' }, mapMessage),
        h('p', { class: 'hint' }, 'Live Dispatch renders the downloaded OpenStreetMap road geometry locally on a compact canvas limited to the ResQ service area. Named OSM roads and the 16 ResQ places are labelled on the map; C++ Dijkstra exploration and the final selected path are drawn on that same map. No external map tiles or separate browser tab are required. Original ResQ anchor coordinates and road access remain unverified until checked against local knowledge. An internet connection is needed for the ResQ application itself, but not for the vector road drawing once its data is loaded.'), mapButton);
    }

    // ---- refresh settings ----
    function renderSettings() {
      const auto = h('input', { type: 'checkbox', checked: store.settings.autoRefresh, 'data-testid': 'setting-auto' });
      auto.addEventListener('change', () => { store.saveSettings({ autoRefresh: auto.checked }); renderConnection(); });
      const interval = h('select', { class: 'select', 'aria-label': 'Refresh interval', 'data-testid': 'setting-interval', style: 'max-width:200px' }, [3, 5, 10, 30].map((s) => h('option', { value: String(s * 1000), selected: store.settings.intervalMs === s * 1000 }, `every ${s} seconds`)));
      interval.addEventListener('change', () => { store.saveSettings({ intervalMs: Number(interval.value) }); renderConnection(); });
      replaceChildren(settingsBody, h('label', { class: 'switch' }, auto, 'Refresh data automatically'), h('div', { class: 'field' }, h('label', null, 'Refresh interval'), interval),
        h('p', { class: 'hint' }, 'These preferences are stored in this browser only.'));
    }

    // ---- simulation speed (a REAL server setting: how fast simulated trips run) ----
    const speedBody = h('div', { class: 'stack-sm', 'data-testid': 'speed-panel' });
    async function renderSpeed() {
      let current = null;
      try { current = (await api.settings()).timeScale; } catch (error) { replaceChildren(speedBody, h('p', { class: 'hint' }, error.message)); return; }
      const options = [1, 5, 10, 30, 60, 120];
      if (!options.includes(current)) options.push(current);
      const select = h('select', { class: 'select', 'aria-label': 'Trip simulation speed', 'data-testid': 'setting-timescale', style: 'max-width:240px' },
        options.sort((a, b) => a - b).map((v) => h('option', { value: String(v), selected: v === current }, v === 1 ? 'Real time (1×)' : `${v}× faster than real time`)));
      select.addEventListener('change', () => runOnce(select, async () => {
        try { await api.setSettings(Number(select.value)); toast('success', 'Simulation speed saved', `Trips now run ${select.value}× faster than real time.`); }
        catch (error) { toast('error', 'Not saved', error.message); }
        renderSpeed();
      }));
      replaceChildren(speedBody, h('div', { class: 'field' }, h('label', null, 'Simulated trip speed'), select),
        h('p', { class: 'hint' }, 'A trip lasts (ambulance ETA + hospital ETA) simulated minutes. At 10× a 6-minute trip takes 36 real seconds. The setting is saved by the C++ server.'));
    }
    renderSpeed();

    const reset = h('button', { class: 'btn btn-danger', type: 'button', 'data-testid': 'reset-simulation' }, icon('trash'), 'Reset simulation…');
    reset.addEventListener('click', () => runOnce(reset, async () => {
      const sure = await typedConfirmDialog({ title: 'Reset the simulation?', message: 'This permanently deletes ALL emergencies and makes every ambulance available again. The road data and fleet definitions are not changed.', phrase: 'RESET', confirmLabel: 'Delete all emergencies' });
      if (sure) await resetSimulation();
    }));

    root.append(h('div', { class: 'grid two', style: 'align-items:start' },
      h('div', { class: 'stack' }, card('network', 'Connection', connection)),
      h('div', { class: 'stack' }, card('settings', 'Preferences', settingsBody), card('clock', 'Simulation speed', speedBody),
        card('info', 'About ResQ',
          h('p', null, 'ResQ is an educational data-structures-and-algorithms project that simulates ambulance dispatch for selected locations in Quetta.'),
          h('ul', { class: 'stack-sm', style: 'margin:0;padding-left:18px;color:var(--text-2)' },
            h('li', null, 'All dispatch decisions and all shortest-path calculations are made by the C++ backend (custom priority queue, weighted graph and Dijkstra). This page only displays them.'),
            h('li', null, 'Ambulances, availability, traffic and ETAs are simulated. There is no GPS, live traffic, real fleet or hospital integration.'),
            h('li', null, 'Ambulance choice: lowest traffic-adjusted ETA, then shortest route distance, then lowest ambulance id. Dijkstra, the traffic costs and the step trace are all computed in C++.'),
            h('li', null, 'Priority levels are demonstration labels, not a medical triage standard.'),
            h('li', null, 'In a real emergency, contact the official emergency services.'))),
        card('alert', 'Danger zone', h('p', { class: 'hint' }, 'Starts a fresh simulation by deleting every emergency record and clearing all traffic.'), reset))));

    const render = () => { renderConnection(); renderData(); };
    renderMapSupport(); renderSettings();
    const unsubscribe = store.subscribe(render);
    render();
    return unsubscribe;
  }
};
