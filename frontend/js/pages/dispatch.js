// dispatch.js - the live dispatch console. The page only DISPLAYS what the C++ backend decides:
//   * the queue order           -> GET  /api/emergencies (queuePosition)
//   * the ambulance advice      -> POST /api/dispatch/recommend  (Dijkstra, in C++)
//   * the assignment            -> POST /api/dispatch/confirm
//   * hospital distances        -> GET  /api/hospitals?emergencyId=  (Dijkstra, in C++)
//   * destination / trip status -> PUT  /api/emergencies/{id}/hospital, PATCH .../status
// Routes drawn on the map are the lists of locations returned by those calls.
import { api } from '../api.js';
import { h, replaceChildren, skeleton, emptyState, errorState, banner, priorityBadge, statusBadge, formatKm, formatMinutes, runOnce, routeSteps, toast } from '../ui.js';
import { icon } from '../icons.js';
import { createMapView } from '../mapview.js';
import { createWebView, stageTheme } from '../web.js';
import { journeyText, legForPhase, clockText, PHASE_LABEL } from '../journey.js';
import { splitLocations, ROUTE_STYLES } from '../geo.js';
import { assignAmbulance, chooseHospital, startTrip, completeTrip, resetSimulation } from '../actions.js';
import { confirmDialog } from '../ui.js';

const MODE_KEY = 'resq.mapMode';
const STEPS = ['Pending', 'Assigned', 'En Route', 'Completed'];
const EXCLUDED = { BUSY: ['Busy', 'Already assigned to another emergency'], UNREACHABLE: ['No road route', 'No road route to this location'], BLOCKED_BY_TRAFFIC: ['Blocked by traffic', 'Every route to this location uses a blocked road'] };
const PHASES = PHASE_LABEL;   // same wording as the journey bar
const trafficChip = (level) => h('span', { class: `tl tl-${String(level).toLowerCase()}` }, `${level} traffic`);

export default {
  title: 'Live Dispatch',
  mount(root, { store, navigate, params }) {
    let selectedId = params.get('e') || null;
    let rec = { key: '', status: 'idle', data: null, error: null };
    let hosp = { key: '', status: 'idle', data: null, error: null };
    let candidateChoice = null;
    let hospitalChoice = null;
    let view = null, webView = null, viewMode = null, webKey = '', webToken = 0, webLeg = 'ambulance', webLegOverride = null, sim = null, simTimer = null, lastMarker = null, webInfo = null, selectedRoad = null, view_unused = null, mapToken = 0, showLabels = false, skippedRoutes = 0, tileNotice = '';
    const sigs = { queue: '', active: '', console: '', traffic: '' };
    const traceCache = new Map();
    const lastPhase = new Map(), lastAuto = new Map(), lastHospital = new Map();   // per emergency: to notice when the journey changes stage / a hospital is chosen

    // ------------------------------------------------------------ DOM skeleton
    const queueBody = h('div', { 'data-testid': 'queue-list' });
    const queueCount = h('span', { class: 'chip col-title-count', 'data-testid': 'queue-count' });
    const activeBody = h('div', { 'data-testid': 'active-list' });
    const consoleBody = h('div', { 'data-testid': 'console' });
    const mapHost = h('div', { class: 'mapview-host', style: 'position:absolute;inset:0' });
    const legendBody = h('div', { class: 'legend-body' });
    const legend = h('details', { class: 'map-legend', 'data-testid': 'map-legend' }, h('summary', null, icon('list'), 'Legend'), legendBody);
    const notices = h('div', { class: 'map-footer', 'data-testid': 'map-notices' });
    const controls = h('div', { class: 'map-controls' },
      h('button', { type: 'button', 'aria-label': 'Zoom in', 'data-testid': 'zoom-in', onClick: () => view && view.zoom(1) }, '+'),
      h('button', { type: 'button', 'aria-label': 'Zoom out', 'data-testid': 'zoom-out', onClick: () => view && view.zoom(-1) }, '−'),
      h('button', { type: 'button', 'aria-label': 'Reset view', 'data-testid': 'zoom-fit', onClick: () => view && view.fit() }, '⤢'));
    // ---- journey bar: where is the ambulance, where is it going, what is the simulation clock doing ----
    const journeyStatus = h('div', { class: 'journey-status', 'data-testid': 'journey-status', 'aria-live': 'polite' });
    const journeyWhere = h('div', { class: 'journey-where', 'data-testid': 'journey-where' });
    const journeyGoing = h('div', { class: 'hint', 'data-testid': 'journey-going' });
    const journeyFill = h('span', { style: 'width:0%' });
    const journeyProgress = h('div', { class: 'progress', role: 'progressbar', 'aria-label': 'Journey progress', 'aria-valuemin': '0', 'aria-valuemax': '100', 'data-testid': 'journey-progress' }, journeyFill);
    const simToggle = h('button', { class: 'btn btn-sm', type: 'button', 'data-testid': 'sim-toggle' });
    const simSpeed = h('select', { class: 'select', 'aria-label': 'Simulation speed', 'data-testid': 'sim-speed', style: 'max-width:150px;padding:4px 8px' },
      [1, 5, 10, 30, 60, 120].map((v) => h('option', { value: String(v) }, v === 1 ? 'Real time (1×)' : `${v}× faster`)));
    const simChip = h('span', { class: 'chip', 'data-testid': 'sim-state' });
    const journeyBar = h('div', { class: 'journey-bar', 'data-testid': 'journey-bar' }, journeyStatus, journeyWhere, journeyGoing, journeyProgress,
      h('div', { class: 'row' }, simToggle, simSpeed, simChip));
    simToggle.addEventListener('click', () => runOnce(simToggle, async () => {
      try { applySim(sim && sim.paused ? await api.resumeSimulation() : await api.pauseSimulation()); }
      catch (error) { toast('error', 'Simulation clock', error.message); }
    }));
    simSpeed.addEventListener('change', () => runOnce(simSpeed, async () => {
      try { await api.setSettings(Number(simSpeed.value)); await pollSim(); }
      catch (error) { toast('error', 'Speed not changed', error.message); }
    }));
    const modeWeb = h('button', { type: 'button', 'data-testid': 'mode-web', onClick: () => switchMode('web') }, icon('route'), ' Dijkstra web');
    const modeDiagram = h('button', { type: 'button', 'data-testid': 'mode-diagram', onClick: () => switchMode('diagram') }, icon('network'), ' Diagram');
    const labelsToggle = h('input', { type: 'checkbox', 'data-testid': 'toggle-labels' });
    labelsToggle.addEventListener('change', () => { showLabels = labelsToggle.checked; renderMap(); });
    const segmented = h('div', { class: 'segmented', role: 'group', 'aria-label': 'Network display' }, modeWeb, modeDiagram);
    const trafficBody = h('div', { class: 'card-body stack-sm', 'data-testid': 'traffic-panel' });
    const labelsSwitch = h('label', { class: 'switch hint' }, labelsToggle, 'km');
    // web playback bar
    const webNarration = h('div', { class: 'web-narration', 'data-testid': 'web-narration', 'aria-live': 'polite' });
    const webSummary = h('div', { class: 'web-summary', 'data-testid': 'web-summary' });
    const webLegBar = h('div', { class: 'row' });
    const btnPlay = h('button', { class: 'btn btn-sm btn-primary', type: 'button', 'data-testid': 'web-play' }, icon('play'), 'Play');
    const btnStep = h('button', { class: 'btn btn-sm', type: 'button', 'data-testid': 'web-step' }, 'Step ›');
    const btnBack = h('button', { class: 'btn btn-sm', type: 'button', 'data-testid': 'web-back' }, '‹ Back');
    const btnReplay = h('button', { class: 'btn btn-sm', type: 'button', 'data-testid': 'web-replay' }, icon('refresh'), 'Replay');
    const speed = h('select', { class: 'select', 'aria-label': 'Animation speed', 'data-testid': 'web-speed', style: 'max-width:110px;padding:4px 8px' }, h('option', { value: '900' }, 'Slow'), h('option', { value: '450', selected: true }, 'Normal'), h('option', { value: '150' }, 'Fast'));
    const webStepText = h('span', { class: 'hint', 'data-testid': 'web-stepcount' }, '');
    const webLegend = h('div', { class: 'web-legend', 'data-testid': 'web-legend' });
    // The legend follows the stage that is on screen (stage 1 and stage 2 use different colours).
    function renderWebLegend(stage) {
      const me = stageTheme(stage), other = stageTheme(stage === 'hospital' ? 'ambulance' : 'hospital');
      const items = [[me.explore, 'Dijkstra exploring'], [me.route, 'Selected route (this stage)'], [other.route, 'Other stage (dashed)'], ['#F5B942', 'Moderate traffic'], ['#FF414D', 'Heavy / blocked'], ['#3a4a63', 'Unexplored']];
      replaceChildren(webLegend, items.map(([c, t]) => h('span', null, h('i', { style: `background:${c}` }), t)));
    }
    renderWebLegend('ambulance');
    const webBar = h('div', { class: 'web-bar', 'data-testid': 'web-bar', hidden: true }, webLegBar, h('div', { class: 'row' }, btnPlay, btnStep, btnBack, btnReplay, speed, webStepText), webNarration, webSummary, webLegend);
    btnPlay.addEventListener('click', () => { if (!webView) return; if (webView.playing) webView.pause(); else webView.play(); });
    btnStep.addEventListener('click', () => webView && webView.step());
    btnBack.addEventListener('click', () => webView && webView.back());
    btnReplay.addEventListener('click', () => webView && webView.replay());
    speed.addEventListener('change', () => webView && webView.setSpeed(Number(speed.value)));

    root.append(h('div', { class: 'dispatch' },
      h('div', { class: 'col queue' },
        h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('flag'), h('h2', null, 'Waiting queue', queueCount)), queueBody),
        h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('route'), h('h2', null, 'Active dispatches')), activeBody)),
      h('div', { class: 'col map-col' },
        h('section', { class: 'card map-card' },
          h('div', { class: 'card-head' }, icon('network'), h('h2', { 'data-testid': 'map-title' }, 'Network view'),
            h('div', { class: 'right' }, labelsSwitch, segmented)),
          journeyBar, h('div', { class: 'map-wrap' }, mapHost, legend, controls), webBar, notices)),
      h('div', { class: 'col console' },
        h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('network'), h('h2', null, 'Traffic simulation')), trafficBody),
        h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('dispatch'), h('h2', null, 'Dispatch console')), consoleBody))));

    // ------------------------------------------------------------ data helpers
    const emergencies = () => store.state.emergencies || [];
    const selected = () => emergencies().find((e) => e.id === selectedId) || null;
    function ensureSelection() {
      if (!store.state.emergencies) return;   // data not loaded yet: keep the id from the link
      if (selected()) return;
      selectedId = store.waitingQueue()[0]?.id || store.activeEmergencies()[0]?.id || null;
    }
    const isNext = (e) => e && e.status === 'Pending' && e.queuePosition === 1;
    const trafficSig = () => (store.state.traffic?.roads || []).map((r) => r.level[0]).join('');
    const recKeyFor = (e) => `${e.id}|${trafficSig()}|${(store.state.ambulances || []).map((a) => `${a.id}:${a.status}`).join(',')}`;
    const hospKeyFor = (e) => `${e.id}|${e.status}|${e.hospitalId || ''}|${trafficSig()}`;

    function select(id) { selectedId = id; hospitalChoice = null; candidateChoice = null; rec = { key: '', status: 'idle', data: null, error: null }; hosp = { key: '', status: 'idle', data: null, error: null }; refreshAll(true); }

    async function loadRecommendation(force) {
      const e = selected();
      if (!isNext(e)) { rec = { key: '', status: 'idle', data: null, error: null }; return; }
      const key = recKeyFor(e);
      if (!force && rec.key === key && rec.status !== 'error') return;
      rec = { key, status: 'loading', data: null, error: null };
      renderConsole(true);
      try {
        const data = await api.recommend(e.id);
        if (rec.key !== key) return;
        rec = { key, status: 'ready', data, error: null };
        // A NEW recommendation (traffic or fleet changed) always starts on the server's choice, so a
        // choice made for an older situation can never be assigned by accident.
        candidateChoice = data.recommended ? data.recommended.ambulanceId : null;
      } catch (error) {
        if (rec.key !== key) return;
        rec = { key, status: 'error', data: null, error };
      }
      renderConsole(true); renderMap();
    }

    async function loadHospitals(force) {
      const e = selected();
      if (!e || e.status !== 'Assigned') { hosp = { key: '', status: 'idle', data: null, error: null }; return; }
      const key = hospKeyFor(e);
      if (!force && hosp.key === key && hosp.status !== 'error') return;
      hosp = { key, status: 'loading', data: null, error: null };
      renderConsole(true);
      try {
        const data = await api.hospitals(e.id);
        if (hosp.key !== key) return;
        hosp = { key, status: 'ready', data, error: null };
        if (e.hospitalId) hospitalChoice = e.hospitalId;
      } catch (error) {
        if (hosp.key !== key) return;
        hosp = { key, status: 'error', data: null, error };
      }
      renderConsole(true); renderMap();
    }

    // ------------------------------------------------------------ left column
    function renderQueue() {
      const queue = store.waitingQueue();
      const sig = JSON.stringify([selectedId, store.state.emergencies === null, queue.map((e) => [e.id, e.queuePosition])]);
      if (sig === sigs.queue) return; sigs.queue = sig;
      queueCount.textContent = String(queue.length);
      if (!store.state.emergencies) { replaceChildren(queueBody, h('div', { class: 'card-body' }, skeleton(3, 18))); return; }
      replaceChildren(queueBody, queue.length
        ? h('div', { class: 'list' }, queue.map((e) => h('button', { class: 'list-item', type: 'button', 'aria-pressed': String(e.id === selectedId), 'data-testid': 'queue-item', dataset: { id: e.id }, onClick: () => select(e.id) },
            h('span', { class: `rank${e.queuePosition === 1 ? ' head' : ''}` }, String(e.queuePosition)),
            h('div', null, h('div', { class: 'title' }, h('span', { class: 'mono' }, e.id), priorityBadge(e.priority), e.queuePosition === 1 ? h('span', { class: 'chip' }, 'Next to dispatch') : null), h('div', { class: 'meta' }, `${e.locationName} · ${e.description}`)), null)))
        : emptyState('checkCircle', 'No emergencies are waiting', 'Register one on the New Emergency page.', h('button', { class: 'btn btn-sm btn-primary', type: 'button', onClick: () => navigate('new') }, icon('plus'), 'New emergency')));
    }

    function renderActive() {
      const active = store.activeEmergencies();
      const sig = JSON.stringify([selectedId, active.map((e) => [e.id, e.status, e.hospitalId])]);
      if (sig === sigs.active) return; sigs.active = sig;
      replaceChildren(activeBody, active.length
        ? h('div', { class: 'list' }, active.map((e) => h('button', { class: 'list-item', type: 'button', 'aria-pressed': String(e.id === selectedId), 'data-testid': 'active-item', dataset: { id: e.id }, onClick: () => select(e.id) },
            statusBadge(e.status), h('div', null, h('div', { class: 'title' }, h('span', { class: 'mono' }, e.id), priorityBadge(e.priority)), h('div', { class: 'meta' }, `${e.assignedAmbulanceId} → ${e.hospitalName || 'destination not chosen'}`)), null)))
        : emptyState('route', 'No active dispatches', 'Assigned and en-route emergencies appear here.'));
    }

    // ------------------------------------------------------------ console
    function stepTrack(status) {
      const index = STEPS.indexOf(status);
      return h('div', { class: 'step-track', role: 'img', 'aria-label': `Progress: ${status}` }, STEPS.map((s, i) => h('span', { class: i < index ? 'done' : i === index ? 'now' : '' })));
    }

    function summary(e) {
      return h('div', { class: 'stack-sm' },
        h('div', { class: 'row' }, h('strong', { class: 'mono', 'data-testid': 'console-id' }, e.id), priorityBadge(e.priority), statusBadge(e.status)),
        h('div', null, e.description), h('div', { class: 'muted row' }, icon('pin'), e.locationName), stepTrack(e.status));
    }

    function routeBlock(title, route, color) {
      if (!route) return null;
      return h('div', { class: 'stack-sm' }, h('div', { class: 'section-title', style: `color:${color}` }, title),
        h('div', { class: 'metrics' }, h('div', { class: 'metric' }, h('small', null, 'Road distance'), h('b', null, formatKm(route.distanceKm))), h('div', { class: 'metric' }, h('small', null, 'Simulated ETA'), h('b', null, formatMinutes(route.estimatedMinutes)))),
        routeSteps(route.locations));
    }

    function recommendationSection(e) {
      if (rec.status === 'idle' || rec.status === 'loading') return skeleton(4, 22);
      if (rec.status === 'error') return errorState(rec.error.message, () => loadRecommendation(true));
      const data = rec.data;
      const excluded = data.excluded.length ? h('div', { class: 'stack-sm', 'data-testid': 'excluded' }, h('div', { class: 'section-title' }, 'Not eligible'),
        h('div', { class: 'row' }, data.excluded.map((x) => h('span', { class: 'chip', title: EXCLUDED[x.reason]?.[1] || 'Not eligible' }, `${x.ambulanceId} · ${EXCLUDED[x.reason]?.[0] || x.reason}`)))) : null;
      if (!data.recommendationFound) {
        return h('div', { class: 'stack', 'data-testid': 'no-recommendation' }, banner('warn', 'No ambulance can be recommended', data.message), excluded,
          h('button', { class: 'btn btn-sm', type: 'button', onClick: (ev) => runOnce(ev.currentTarget, () => loadRecommendation(true)) }, icon('refresh'), 'Check again'));
      }
      const best = data.recommended;
      const choice = data.candidates.find((c) => c.ambulanceId === candidateChoice) || best;
      const confirm = h('button', { class: 'btn btn-primary btn-block', type: 'button', 'data-testid': 'confirm-assignment' }, icon('check'), `Assign ${choice.ambulanceId}`);
      confirm.addEventListener('click', () => runOnce(confirm, () => assignAmbulance(e, choice)));
      return h('div', { class: 'stack' },
        h('div', { class: 'rec-card', 'data-testid': 'recommendation' },
          h('div', { class: 'row between' }, h('span', { class: 'section-title', style: 'margin:0' }, 'Recommended ambulance'), h('span', { class: 'chip' }, 'Lowest traffic-adjusted ETA')),
          h('div', { class: 'big', 'data-testid': 'recommended-id' }, best.ambulanceId), h('div', { class: 'muted' }, `Based at ${best.baseLocationName}`),
          h('div', { class: 'metrics' }, h('div', { class: 'metric' }, h('small', null, 'Route distance'), h('b', { 'data-testid': 'recommended-km' }, formatKm(best.distanceKm))), h('div', { class: 'metric' }, h('small', null, 'Simulated ETA'), h('b', { 'data-testid': 'recommended-eta' }, formatMinutes(best.estimatedMinutes)))),
          h('div', { class: 'row' }, trafficChip(best.worstTraffic), best.estimatedMinutes > best.freeFlowMinutes + 0.05 ? h('span', { class: 'hint' }, `+${Number((best.estimatedMinutes - best.freeFlowMinutes).toFixed(1))} min because of traffic`) : null),
          h('p', { class: 'why', 'data-testid': 'explanation' }, data.explanation),
          routeSteps(best.route)),
        h('div', { class: 'stack-sm' }, h('div', { class: 'section-title' }, `Available ambulances (${data.candidates.length})`),
          data.candidates.map((c, i) => {
            const input = h('input', { type: 'radio', name: 'candidate', value: c.ambulanceId, checked: c.ambulanceId === choice.ambulanceId, 'data-testid': `candidate-${c.ambulanceId}` });
            input.addEventListener('change', () => { candidateChoice = c.ambulanceId; renderConsole(true); renderMap(); });
            return h('label', { class: `choice${c.ambulanceId === choice.ambulanceId ? ' checked' : ''}` }, input,
              h('div', null, h('strong', null, c.ambulanceId, i === 0 ? h('span', { class: 'chip', style: 'margin-left:8px' }, 'Recommended') : null), h('div', { class: 'hint' }, c.baseLocationName)),
              h('div', { style: 'text-align:right' }, h('b', null, formatMinutes(c.estimatedMinutes)), h('div', { class: 'hint' }, `${formatKm(c.distanceKm)} · ${c.worstTraffic} traffic`)));
          })),
        excluded, confirm,
        h('p', { class: 'hint' }, 'Rule used by the C++ server: 1) lowest traffic-adjusted ETA, 2) shortest route distance, 3) lowest ambulance id. You may choose another ambulance; the server re-checks it when you confirm. Traffic and ETAs are simulated.'));
    }

    function hospitalSection(e) {
      if (hosp.status === 'idle' || hosp.status === 'loading') return skeleton(3, 22);
      if (hosp.status === 'error') return errorState(hosp.error.message, () => loadHospitals(true));
      const options = hosp.data.hospitals;
      const changed = hospitalChoice && hospitalChoice !== e.hospitalId;
      const save = h('button', { class: 'btn', type: 'button', disabled: !changed, 'data-testid': 'save-hospital' }, icon('hospital'), e.hospitalId ? 'Change destination' : 'Save destination');
      save.addEventListener('click', () => runOnce(save, async () => { const hospital = store.hospital(hospitalChoice); if (hospital) await chooseHospital(e, hospital); }));
      const start = h('button', { class: 'btn btn-primary', type: 'button', disabled: !e.hospitalId || changed, 'data-testid': 'start-trip' }, icon('play'), 'Start trip');
      start.addEventListener('click', () => runOnce(start, () => startTrip(e)));
      return h('div', { class: 'stack' },
        h('div', { class: 'stack-sm' }, h('div', { class: 'section-title' }, 'Destination hospital'),
          options.map((o) => {
            const input = h('input', { type: 'radio', name: 'hospital', value: o.id, checked: o.id === hospitalChoice, disabled: !o.reachable, 'data-testid': `hospital-${o.id}` });
            input.addEventListener('change', () => {
            hospitalChoice = o.id;
            webLegOverride = 'hospital';
            webKey = '';

            const hospital = store.hospital(o.id);
            if (hospital) {
              traceCache.delete(
                `${trafficSig()}|${e.locationId}|${hospital.locationId}`
              );
            }
          
            renderConsole(true);
            renderMap();
            });
            return h('label', { class: `choice${o.id === hospitalChoice ? ' checked' : ''}${o.reachable ? '' : ' disabled'}` }, input,
              h('div', null, h('strong', null, o.name), h('div', { class: 'hint' }, o.reachable ? o.locationName : 'No road route from this emergency')),
              o.reachable ? h('div', { style: 'text-align:right' }, h('b', null, formatKm(o.distanceKm)), h('div', { class: 'hint' }, formatMinutes(o.estimatedMinutes))) : null);
          }),
          h('p', { class: 'hint' }, 'Distances are road distances from the emergency. ResQ has no information about hospital capacity or suitability.')),
        h('div', { class: 'row' }, save, start),
        e.hospitalId ? null : h('p', { class: 'hint' }, 'Choose and save a destination to enable "Start trip".'));
    }

    function renderConsoleNow() {
      const e = selected();
      if (!store.state.emergencies) { replaceChildren(consoleBody, h('div', { class: 'card-body' }, skeleton(5, 20))); return; }
      if (!e) {
        replaceChildren(consoleBody, emptyState('dispatch', 'Nothing selected', 'Select an emergency from the queue or the active dispatches. New emergencies are listed in priority order.'));
        return;
      }
      const parts = [summary(e)];
      if (e.status === 'Pending') {
        if (isNext(e)) parts.push(recommendationSection(e));
        else {
          const head = store.waitingQueue()[0];
          parts.push(banner('info', `Waiting in the queue (position ${e.queuePosition})`, `Only the next emergency can be dispatched. ${head ? head.id : 'Another emergency'} has priority.`),
            head ? h('button', { class: 'btn btn-sm', type: 'button', 'data-testid': 'select-next', onClick: () => select(head.id) }, icon('flag'), `Select ${head.id}`) : null);
        }
      } else {
        parts.push(h('div', { class: 'stack-sm' }, h('div', { class: 'section-title' }, 'Assigned ambulance'), h('div', { class: 'row' }, icon('ambulance'), h('strong', { 'data-testid': 'assigned-ambulance' }, e.assignedAmbulanceId),
          store.ambulance(e.assignedAmbulanceId) ? h('span', { class: 'muted' }, `based at ${store.ambulance(e.assignedAmbulanceId).baseLocationName}`) : null)), routeBlock('Ambulance route to the incident', e.ambulanceRoute, ROUTE_STYLES.ambulance.color));
        if (e.status === 'Assigned') parts.push(hospitalSection(e));
        if (e.status === 'En Route' || e.status === 'Completed') {
          parts.push(h('div', { class: 'stack-sm' }, h('div', { class: 'section-title' }, 'Destination hospital'), h('div', { class: 'row' }, icon('hospital'), h('strong', { 'data-testid': 'destination' }, e.hospitalName || '—'))), routeBlock('Route to the hospital', e.hospitalRoute, ROUTE_STYLES.hospital.color));
        }
        if (e.status === 'En Route' && e.trip) {
          parts.push(h('div', { class: 'stack-sm', 'data-testid': 'trip-progress' }, h('div', { class: 'section-title' }, 'Simulated trip'),
            h('div', { class: 'progress', role: 'progressbar', 'aria-valuenow': String(e.trip.percent), 'aria-valuemin': '0', 'aria-valuemax': '100' }, h('span', { style: `width:${e.trip.percent}%` })),
            h('div', { class: 'hint' }, `${PHASES[e.trip.phase] || e.trip.phase} · ${e.trip.percent}% · about ${formatMinutes(e.trip.remainingMinutes)} left (simulated time, ${e.trip.timeScale}× speed). The trip completes automatically.`)));
        }
        if (e.status === 'En Route') {
          const done = h('button', { class: 'btn btn-success btn-block', type: 'button', 'data-testid': 'complete-trip' }, icon('checkCircle'), 'Complete now (skip simulation)');
          done.addEventListener('click', () => runOnce(done, () => completeTrip(e)));
          parts.push(done);
        }
        if (e.status === 'Completed') parts.push(banner('ok', 'Completed', `${e.assignedAmbulanceId} was released and is available again.`));
      }
      replaceChildren(consoleBody, h('div', { class: 'card-body stack' }, parts));
    }

    function renderConsole(force) {
      const sig = JSON.stringify([selected(), rec.status, rec.key, candidateChoice, hosp.status, hosp.key, hospitalChoice, store.state.emergencies === null, selected() ? store.waitingQueue()[0]?.id : null]);
      if (!force && sig === sigs.console) return;
      sigs.console = sig;
      renderConsoleNow();
    }

    // ------------------------------------------------------------ map
    function buildRoutes() {
      const routes = [];
      const e = selected();
      if (rec.status === 'ready' && rec.data.recommendationFound && isNext(e)) {
        const c = rec.data.candidates.find((x) => x.ambulanceId === candidateChoice) || rec.data.recommended;
        routes.push({ kind: 'preview', locationIds: c.route.map((s) => s.id), label: `${c.ambulanceId}: ${formatKm(c.distanceKm)} (preview)` });
      }
      if (e && e.ambulanceRoute) routes.push({ kind: 'ambulance', locationIds: e.ambulanceRoute.locations.map((s) => s.id), label: `${e.assignedAmbulanceId}: ${formatKm(e.ambulanceRoute.distanceKm)}` });
      if (e && e.status === 'Assigned' && hosp.status === 'ready' && hospitalChoice && hospitalChoice !== e.hospitalId) {
        const o = hosp.data.hospitals.find((x) => x.id === hospitalChoice);
        if (o && o.reachable) routes.push({ kind: 'hospital', locationIds: o.route.map((s) => s.id), label: `${o.name}: ${formatKm(o.distanceKm)} (preview)` });
      } else if (e && e.hospitalRoute) routes.push({ kind: 'hospital', locationIds: e.hospitalRoute.locations.map((s) => s.id), label: `${e.hospitalName}: ${formatKm(e.hospitalRoute.distanceKm)}` });
      return routes;
    }

    function renderLegend() {
      legend.hidden = viewMode === 'web';
      const item = (swatch, label) => h('div', null, swatch, label);
      const dot = (c) => h('span', { class: 'sw', style: `background:${c};border-radius:50%` });
      const line = (c, dash) => h('span', { class: 'sw line', style: dash ? `background:repeating-linear-gradient(90deg,${c} 0 6px,transparent 6px 10px)` : `background:${c}` });
      replaceChildren(legendBody, item(dot('#16a085'), 'Hospital'), item(dot('#3b82f6'), 'Ambulance base (number = available, simulated)'), item(dot('#ef4444'), 'Emergency'), item(dot('#64748b'), 'Junction / landmark'),
        item(line(ROUTE_STYLES.preview.color, true), 'Recommended route (preview)'), item(line(ROUTE_STYLES.ambulance.color), 'Ambulance route'), item(line(ROUTE_STYLES.hospital.color), 'Hospital route'));
    }

    function renderNotices() {
      const map = store.state.map;
      const chips = [h('span', { class: 'chip' }, icon('info'), 'Ambulances are shown at their base: simulated positions, not real-time tracking.')];
      if (viewMode === 'web') chips.push(h('span', { class: 'chip', 'data-testid': 'web-notice' }, icon('network'), 'Schematic layout of the simulated road network (not geographic). Colours come from the C++ Dijkstra trace and the simulated traffic.'));
      if (viewMode === 'diagram') chips.push(h('span', { class: 'chip', 'data-testid': 'diagram-notice' }, icon('network'), 'Schematic diagram: the layout is not geographic. Distances come from the road dataset.'));
      if (map) {
        const { mappable, unmapped } = splitLocations(map.locations);
        if (!mappable.length) chips.push(h('span', { class: 'chip', 'data-testid': 'no-coords-notice' }, icon('alert'), 'No verified coordinates yet, so the real map is unavailable.'));
        else if (viewMode === 'map' && unmapped.length) chips.push(h('span', { class: 'chip' }, icon('alert'), `${unmapped.length} location(s) without verified coordinates are not shown.`));
      }
      if (viewMode === 'map' && skippedRoutes) chips.push(h('span', { class: 'chip', 'data-testid': 'route-skipped-notice' }, icon('alert'), 'A route is not drawn because some of its locations have no verified coordinates. Use the diagram.'));
      if (tileNotice) chips.push(h('span', { class: 'chip' }, icon('alert'), tileNotice));
      replaceChildren(notices, chips);
    }

    function renderModeButtons() {
      const map = store.state.map;
      const hasCoords = !!map && splitLocations(map.locations).mappable.length > 0;
      modeWeb.setAttribute('aria-pressed', String(viewMode === 'web'));
      webBar.hidden = viewMode !== 'web';
      labelsSwitch.hidden = viewMode === 'web';
      modeDiagram.setAttribute('aria-pressed', String(viewMode === 'diagram'));
      controls.hidden = viewMode === 'web';   // Leaflet draws its own zoom buttons
    }

    // ---------------- Dijkstra web (spider-web view) ----------------
    async function fetchTrace(from, to) {
      const key = `${trafficSig()}|${from}|${to}`;
      if (traceCache.has(key)) return traceCache.get(key);
      const data = await api.trace(from, to);
      traceCache.set(key, data);
      if (traceCache.size > 40) traceCache.delete(traceCache.keys().next().value);
      return data;
    }

    // Which route should the web show? (the picture only replays what the C++ backend returns)
    function legPlan() {
      const e = selected();
      if (!e) return null;
      if (e.status === 'Pending') {
        if (!isNext(e) || rec.status !== 'ready' || !rec.data.recommendationFound) return null;
        const c = rec.data.candidates.find((x) => x.ambulanceId === candidateChoice) || rec.data.recommended;
        const best = c.ambulanceId === rec.data.recommended.ambulanceId;
        return { stage: 'ambulance', from: c.baseLocationId, to: e.locationId, baseId: c.baseLocationId, pickupId: e.locationId, hospitalId: null, ambulanceId: c.ambulanceId, journey: null,
          prefetched: best ? { trace: rec.data.trace, route: c.route, segments: c.segments, distanceKm: c.distanceKm, estimatedMinutes: c.estimatedMinutes } : null };
      }
      // Assigned / En Route / Completed: the web follows the journey. Stage 1 shows base -> emergency,
      // stage 2 (from the pickup on) shows emergency -> hospital. A click on the leg buttons overrides it.
      const trip = journeyTrip(e);
      const phase = trip ? trip.phase : 'NotStarted';
      const autoLeg = trip ? legForPhase(trip.phase) : 'ambulance';
      // When the journey moves to its next stage, the screen follows it (a manual choice is forgotten).
      if (lastAuto.get(e.id) !== phase) { lastAuto.set(e.id, phase); webLegOverride = null; }
      // The moment a hospital is chosen, show the second Dijkstra search (emergency -> hospital) once.
      if (!lastHospital.has(e.id)) lastHospital.set(e.id, e.hospitalId || '');
      if (e.hospitalId && lastHospital.get(e.id) !== e.hospitalId) {
        lastHospital.set(e.id, e.hospitalId);
        if (e.status === 'Assigned') webLegOverride = 'hospital';
      }
      webLeg = webLegOverride || autoLeg;
      const ambulance = store.ambulance(e.assignedAmbulanceId);
      const hospital = store.hospital(hospitalChoice || e.hospitalId);
      const ids = (route) => (route ? route.locations.map((l) => l.id) : []);
      const stage1 = ids(e.ambulanceRoute), stage2 = ids(e.hospitalRoute);
      const journey = { active: true, otherLegs: [webLeg === 'hospital' ? stage1 : stage2].filter((l) => l.length > 1) };
      const baseId = ambulance ? ambulance.baseLocationId : null;
      if (webLeg === 'hospital' && hospital) return { stage: 'hospital', from: e.locationId, to: hospital.locationId, baseId, pickupId: e.locationId, hospitalId: hospital.locationId, ambulanceId: e.assignedAmbulanceId, prefetched: null, journey };
      if (!ambulance) return null;
      return { stage: 'ambulance', from: ambulance.baseLocationId, to: e.locationId, baseId, pickupId: e.locationId, hospitalId: hospital ? hospital.locationId : null, ambulanceId: e.assignedAmbulanceId, prefetched: null, journey };
    }

    // ---------------- Journey: the simulated clock and the ambulance marker ----------------
    // The trip of the selected emergency. The freshest answer comes from /api/simulation (polled below);
    // before the first poll (or for a finished trip) the emergency record from the normal refresh is used.
    function journeyTrip(e) {
      if (!e) return null;
      const live = sim && sim.trips.find((t) => t.emergencyId === e.id);
      return live ? live.trip : e.trip;
    }

    function currentMarker() {
      const e = selected();
      const trip = journeyTrip(e);
      if (!e || !trip || !trip.position || !trip.position.leg) return null;
      const id = e.assignedAmbulanceId;
      const label = trip.phase === 'AtIncident' ? `${id} · patient picked up` : trip.phase === 'Completed' ? `${id} · delivered` : id;
      return { position: trip.position, label, arrived: trip.phase === 'AtIncident' || trip.phase === 'Completed' };
    }

    function renderJourney() {
      const e = selected();
      const trip = journeyTrip(e);
      const names = { pickup: e ? e.locationName : '', hospital: e && (e.hospitalName || store.hospital(hospitalChoice)?.name) };
      const text = journeyText(e, trip, names);
      journeyStatus.textContent = text.label;
      journeyStatus.dataset.phase = trip ? trip.phase : '';
      journeyWhere.textContent = text.where;
      journeyGoing.textContent = text.going;
      journeyProgress.hidden = !trip || !trip.phase;
      journeyFill.style.width = `${text.percent}%`;
      journeyProgress.setAttribute('aria-valuenow', String(Math.round(text.percent)));
      const paused = !!(sim && sim.paused);
      simToggle.replaceChildren(icon(paused ? 'play' : 'pause'), paused ? 'Resume simulation' : 'Pause simulation');
      simToggle.classList.toggle('btn-primary', paused);
      if (sim && document.activeElement !== simSpeed) simSpeed.value = String(sim.timeScale);
      simChip.textContent = clockText(sim);
      const marker = currentMarker();
      if (webView) webView.setMarker(marker);
      if (view && view.setMarker) view.setMarker(marker);
      lastMarker = marker;
    }

    // Ask the C++ server for the simulation clock and the position of every active trip.
    async function pollSim() {
      try {
        const data = await api.simulation();
        applySim(data);
      } catch (_) { /* the normal refresh shows connection problems */ }
    }

    function applySim(data) {
      const before = sim;
      sim = data;
      // When a trip changes stage or finishes, reload the normal data too (status, ambulance, routes).
      let changed = false;
      for (const t of data.trips) {
        if (lastPhase.get(t.emergencyId) !== t.trip.phase) { changed = changed || lastPhase.has(t.emergencyId); lastPhase.set(t.emergencyId, t.trip.phase); }
      }
      if (before) for (const t of before.trips) if (!data.trips.some((x) => x.emergencyId === t.emergencyId)) changed = true;   // a trip just finished
      renderJourney();
      if (changed) store.refresh();
    }

    // Sampling the server clock a few times a second. This is NOT an animation timer of its own: it only asks
    // "where is the ambulance now?". When the simulation is paused the answer stops changing.
    function scheduleSimPoll() {
      const busy = sim && sim.trips.length > 0 && !sim.paused;
      simTimer = setTimeout(async () => { if (!document.hidden) await pollSim(); if (simTimer !== null) scheduleSimPoll(); }, busy ? 300 : 1500);
    }

    function renderWebBar(info) {
      const e = selected();
      const hospital = e && e.status !== 'Pending' ? store.hospital(e.hospitalId || hospitalChoice) : null;
      replaceChildren(webLegBar, hospital ? [
        h('button', { class: 'btn btn-sm', type: 'button', 'aria-pressed': String(webLeg === 'ambulance'), 'data-testid': 'leg-ambulance', onClick: () => { webLegOverride = 'ambulance'; webKey = ''; renderWeb(); } }, 'Ambulance → pickup'),
        h('button', { class: 'btn btn-sm', type: 'button', 'aria-pressed': String(webLeg === 'hospital'), 'data-testid': 'leg-hospital', onClick: () => { webLegOverride = 'hospital'; webKey = ''; renderWeb(); } }, 'Pickup → hospital')] : []);
      replaceChildren(webSummary, info ? [
        h('span', { class: 'chip', 'data-testid': 'web-stage', style: `color:${stageTheme(info.stage).route};border-color:${stageTheme(info.stage).route}` }, stageTheme(info.stage).name),
        info.ambulanceId ? h('span', { class: 'chip blue' }, icon('ambulance'), info.ambulanceId) : null,
        h('span', { class: 'chip', 'data-testid': 'web-distance' }, `Route distance ${formatKm(info.distanceKm)}`),
        h('span', { class: 'chip', 'data-testid': 'web-eta' }, `Simulated ETA ${formatMinutes(info.estimatedMinutes)}`),
        h('span', { class: 'chip' }, info.reachable ? 'Route found' : 'No usable route')] : []);
    }

    async function renderWeb() {
      if (!webView || !store.state.map) return;
      const token = ++webToken;
      const map = store.state.map;
      const plan = legPlan();
      const base = { locations: map.locations, roads: map.roads, traffic: store.trafficLevels() };
      if (!plan) {
        const key = `none|${trafficSig()}`;
        if (key !== webKey) { webKey = key; webInfo = null; webView.setScenario({ ...base, trace: null, route: null }); renderWebBar(null); webNarration.textContent = 'Select the next emergency to see Dijkstra search for the best ambulance route.'; webStepText.textContent = ''; }
        return;
      }
      let data = plan.prefetched;
      if (!data) { try { data = await fetchTrace(plan.from, plan.to); } catch (error) { webNarration.textContent = error.message; return; } }
      if (token !== webToken) return;
      // The key must also say whether a journey is under way: after Assign the route is the same but the
      // picture must be rebuilt (route always visible, other stage drawn faintly, marker on).
      const key = [plan.from, plan.to, trafficSig(), data.trace.events.length, plan.ambulanceId, plan.journey ? 'journey' : 'choice'].join('|');
      if (key === webKey) { webView.repaint(); return; }
      webKey = key;
      webInfo = { stage: plan.stage, ambulanceId: plan.ambulanceId, distanceKm: data.distanceKm, estimatedMinutes: data.estimatedMinutes, reachable: data.route.length > 0 };
      webView.setScenario({ ...base, trace: data.trace, route: { locations: data.route, segments: data.segments }, baseId: plan.baseId, pickupId: plan.pickupId, hospitalId: plan.hospitalId, journey: plan.journey, stage: plan.stage }, { autoplay: true });
      renderWebLegend(plan.stage);
      webView.setMarker(currentMarker());
      renderWebBar(webInfo);
    }

    function onWebStep(info) {
      const text = info.text;
      webNarration.textContent = text;
      webStepText.textContent = info.total ? `step ${info.steps} / ${info.total}` : '';
      btnPlay.replaceChildren(icon(info.playing ? 'pause' : 'play'), info.playing ? 'Pause' : (info.finished ? 'Play again' : 'Play'));
    }

    // ---------------- Traffic panel ----------------
    async function trafficAction(work, message) {
      try {
        await work();
        traceCache.clear(); webKey = '';
        await store.refresh();
        rec = { key: '', status: 'idle', data: null, error: null };
        await loadRecommendation(true);
        await loadHospitals(true);
        renderMap(); renderTrafficPanel(true);
        if (message) toast('success', 'Traffic updated', message);
      } catch (error) { toast('error', 'Traffic change not applied', error.message); }
    }

    function renderTrafficPanel(force) {
      const t = store.state.traffic;
      const sig = JSON.stringify([t && t.summary, selectedRoad, t && selectedRoad !== null ? t.roads[selectedRoad]?.level : null]);
      if (!force && sig === sigs.traffic) return; sigs.traffic = sig;
      if (!t) { replaceChildren(trafficBody, skeleton(3, 18)); return; }
      const s = t.summary;
      const road = selectedRoad !== null ? t.roads[selectedRoad] : null;
      const preset = (name, label) => h('button', { class: 'btn btn-sm', type: 'button', 'data-testid': `preset-${name}`, onClick: (ev) => runOnce(ev.currentTarget, () => trafficAction(() => api.trafficPreset(name), `${label} applied.`)) }, label);
      replaceChildren(trafficBody,
        h('div', { class: 'row' }, h('span', { class: 'chip' }, icon('info'), 'Simulated traffic, not live data')),
        h('div', { class: 'row', 'data-testid': 'traffic-summary' }, ['Clear', 'Moderate', 'Heavy', 'Blocked'].map((n) => h('span', { class: `tl tl-${n.toLowerCase()}` }, `${s[n.toLowerCase()]} ${n}`))),
        h('div', { class: 'section-title' }, 'Scenario'),
        h('div', { class: 'row' }, preset('clear', 'Clear'), preset('moderate', 'Moderate'), preset('rush_hour', 'Rush hour'), preset('heavy', 'Heavy')),
        h('div', { class: 'section-title' }, 'Single road'),
        road ? h('div', { class: 'stack-sm', 'data-testid': 'road-editor' },
          h('div', null, h('strong', null, `${road.from.id} – ${road.to.id}`), h('span', { class: 'muted' }, ` · ${road.distanceKm} km`)),
          h('div', { class: 'traffic-grid' }, ['Clear', 'Moderate', 'Heavy', 'Blocked'].map((lv) => h('button', { class: `btn-seg lv-${lv.toLowerCase()}`, type: 'button', 'aria-pressed': String(road.level === lv), 'data-testid': `road-${lv}`, onClick: (ev) => runOnce(ev.currentTarget, () => trafficAction(() => api.setTraffic(road.roadId, lv), `${road.from.id} – ${road.to.id} is now ${lv}.`)) }, lv))))
          : h('p', { class: 'hint' }, 'Click a road in the Dijkstra web to change its traffic.'),
        h('div', { class: 'row' },
          h('button', { class: 'btn btn-sm btn-primary', type: 'button', 'data-testid': 'recalculate', onClick: (ev) => runOnce(ev.currentTarget, async () => { traceCache.clear(); webKey = ''; await store.refresh(); await loadRecommendation(true); renderMap(); toast('info', 'Dispatch recalculated', 'The C++ server ran Dijkstra again with the current traffic.'); }) }, icon('refresh'), 'Recalculate dispatch'),
          h('button', { class: 'btn btn-sm', type: 'button', 'data-testid': 'reset-traffic', onClick: (ev) => runOnce(ev.currentTarget, () => trafficAction(() => api.trafficReset(), 'All roads are Clear.')) }, 'Reset traffic'),
          h('button', { class: 'btn btn-sm btn-danger', type: 'button', 'data-testid': 'reset-demo', onClick: (ev) => runOnce(ev.currentTarget, resetDemo) }, 'Reset demo…')));
    }

    async function resetDemo() {
      const sure = await confirmDialog({ title: 'Reset the demonstration?', message: 'All emergencies are deleted, every ambulance is available again and all roads become Clear.', confirmLabel: 'Reset demo' });
      if (!sure) return;
      const result = await resetSimulation();
      if (result.ok) { selectedId = null; selectedRoad = null; traceCache.clear(); webKey = ''; sim = null; lastPhase.clear(); lastAuto.clear(); webLegOverride = null; pollSim(); rec = { key: '', status: 'idle', data: null, error: null }; refreshAll(true); renderTrafficPanel(true); }
    }

    function renderMap() {
      if (viewMode === 'web') { renderWeb(); return; }
      const map = store.state.map;
      if (!view || !map) return;
      try {
        view.update({ locations: map.locations, roads: map.roads, ambulances: store.state.ambulances || [], emergencies: emergencies(), selectedEmergencyId: selectedId, routes: buildRoutes(), showRoadLabels: showLabels });
        if (view.setMarker) view.setMarker(currentMarker());
        const skipped = (view.skipped || []).length;
        if (skipped !== skippedRoutes) { skippedRoutes = skipped; renderNotices(); }
      } catch (error) { console.error(error); }
    }

    async function switchMode(mode, { remember = true } = {}) {
      const token = ++mapToken;
      if (view) { view.destroy(); view = null; }
      if (webView) { webView.destroy(); webView = null; }
      if (mode === 'web') {
        webView = createWebView(mapHost, { onRoadClick: (id) => { selectedRoad = id; webView.selectRoad(id); renderTrafficPanel(true); }, onStep: onWebStep });
        viewMode = 'web'; webKey = ''; tileNotice = '';
        if (remember) { try { localStorage.setItem(MODE_KEY, mode); } catch (_) { /* ignore */ } }
        root.querySelector('[data-testid=map-title]').textContent = 'Dijkstra web';
        renderModeButtons(); renderLegend(); renderNotices(); renderWeb();
        return;
      }
      let created = null;
      try {
        created = await createMapView(mapHost, { mode, onLocationClick: () => {} });
      } catch (error) {
        if (mode === 'map') { toast('info', 'Real map unavailable', `${error.message} Showing the network diagram instead.`); return switchMode('diagram', { remember: false }); }
        throw error;
      }
      if (token !== mapToken) { created.destroy(); return; }
      view = created; viewMode = mode; tileNotice = ''; skippedRoutes = 0;
      view.onNotice = (message) => { tileNotice = message; renderNotices(); };
      if (remember) { try { localStorage.setItem(MODE_KEY, mode); } catch (_) { /* ignore */ } }
      root.querySelector('[data-testid=map-title]').textContent = mode === 'map' ? 'Live map (OpenStreetMap)' : 'Network diagram';
      renderModeButtons(); renderLegend(); renderNotices(); renderMap();
    }

    async function chooseInitialMode() {
      let preferred = 'web';
      try { preferred = localStorage.getItem(MODE_KEY) || 'web'; } catch (_) { /* ignore */ }
      const hasCoords = splitLocations(store.state.map.locations).mappable.length > 0;
      await switchMode(preferred === 'diagram' ? 'diagram' : 'web', { remember: false });
    }

    // ------------------------------------------------------------ orchestration
    let started = false;
    function refreshAll(force = false) {
      ensureSelection();
      renderQueue(); renderActive(); renderConsole(force); renderTrafficPanel(force);
      loadRecommendation(false); loadHospitals(false);
      if (view || webView) { renderModeButtons(); renderMap(); }
      renderJourney();
      if (!started && store.state.map) { started = true; chooseInitialMode().catch((e) => console.error(e)); }
    }
    const unsubscribe = store.subscribe(() => refreshAll(false));
    renderLegend(); renderModeButtons();
    refreshAll(true);
    pollSim().then(scheduleSimPoll);
    return () => { unsubscribe(); if (simTimer) { clearTimeout(simTimer); simTimer = null; } mapToken++; webToken++; if (view) { view.destroy(); view = null; } if (webView) { webView.destroy(); webView = null; } };
  }
};
