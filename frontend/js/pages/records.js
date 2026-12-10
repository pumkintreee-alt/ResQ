// records.js - every emergency with filters. The status filter is applied BY THE C++ API
// (GET /api/emergencies?status=...); priority, search and sorting are applied here to the list the API returned.
import { api } from '../api.js';
import { h, replaceChildren, skeleton, emptyState, errorState, priorityBadge, statusBadge, formatKm, formatMinutes, runOnce, openPanel, closeDialog, routeSteps } from '../ui.js';
import { icon } from '../icons.js';
import { startTrip, completeTrip } from '../actions.js';

const STATUSES = ['Pending', 'Assigned', 'En Route', 'Completed'];
const fmtTime = (seconds) => (seconds ? new Date(seconds * 1000).toLocaleString() : '—');
const PRIORITY_RANK = { High: 0, Medium: 1, Low: 2 };
const SORTS = {
  newest: ['Newest first', (a, b) => b.sequence - a.sequence],
  oldest: ['Oldest first', (a, b) => a.sequence - b.sequence],
  priority: ['Priority (highest first)', (a, b) => PRIORITY_RANK[a.priority] - PRIORITY_RANK[b.priority] || a.sequence - b.sequence],
  queue: ['Queue order (waiting first)', (a, b) => (a.queuePosition ?? 1e9) - (b.queuePosition ?? 1e9) || a.sequence - b.sequence]
};

export default {
  title: 'Emergency Records',
  mount(root, { store, navigate, params }) {
    const filters = { status: STATUSES.includes(params.get('status')) ? params.get('status') : '', priority: '', q: '', sort: 'newest' };
    let items = null, loadError = null, token = 0, openedFromLink = false;

    const select = (label, name, options, value, testid) => {
      const el = h('select', { class: 'select', id: `r-${name}`, 'data-testid': testid }, options.map(([v, text]) => h('option', { value: v, selected: v === value }, text)));
      el.addEventListener('change', () => { filters[name] = el.value; load(); });
      return h('div', { class: 'field' }, h('label', { for: `r-${name}` }, label), el);
    };
    const search = h('input', { class: 'input', id: 'r-q', type: 'search', placeholder: 'ID, location, description, ambulance, hospital…', 'data-testid': 'filter-search' });
    search.addEventListener('input', () => { filters.q = search.value; render(); });
    const count = h('div', { class: 'hint', 'data-testid': 'result-count', 'aria-live': 'polite' });
    const body = h('div', { 'data-testid': 'records' });

    root.append(h('section', { class: 'card' },
      h('div', { class: 'toolbar' },
        h('div', { class: 'field grow' }, h('label', { for: 'r-q' }, 'Search'), search),
        select('Status', 'status', [['', 'All statuses'], ...STATUSES.map((s) => [s, s])], filters.status, 'filter-status'),
        select('Priority', 'priority', [['', 'All priorities'], ['High', 'High'], ['Medium', 'Medium'], ['Low', 'Low']], filters.priority, 'filter-priority'),
        select('Sort by', 'sort', Object.entries(SORTS).map(([k, v]) => [k, v[0]]), filters.sort, 'filter-sort'),
        h('button', { class: 'btn btn-ghost btn-sm', type: 'button', 'data-testid': 'filter-clear', onClick: () => { filters.status = filters.priority = filters.q = ''; filters.sort = 'newest'; search.value = ''; root.querySelectorAll('select').forEach((s) => { s.value = s.id === 'r-sort' ? 'newest' : ''; }); load(); } }, 'Clear filters')),
      h('div', { style: 'padding:8px 18px 0' }, count), body));

    async function load() {
      const mine = ++token;
      if (!filters.status) { items = store.state.emergencies; loadError = null; render(); return; }
      try {
        const data = await api.emergencies(filters.status);
        if (mine !== token) return;
        items = data.emergencies; loadError = null;
      } catch (error) { if (mine !== token) return; loadError = error; }
      render();
    }

    function matches(e) {
      if (filters.priority && e.priority !== filters.priority) return false;
      const q = filters.q.trim().toLowerCase();
      if (!q) return true;
      return [e.id, e.locationName, e.locationId, e.description, e.assignedAmbulanceId, e.hospitalName].some((v) => v && String(v).toLowerCase().includes(q));
    }

    function render() {
      if (loadError) { replaceChildren(body, errorState(loadError.message, load)); count.textContent = ''; return; }
      if (!items) { replaceChildren(body, h('div', { class: 'card-body' }, skeleton(5, 22))); count.textContent = ''; return; }
      const rows = items.filter(matches).sort(SORTS[filters.sort][1]);
      count.textContent = `${rows.length} of ${items.length} emergenc${items.length === 1 ? 'y' : 'ies'}`;
      if (!rows.length) {
        const filtered = items.length > 0;
        replaceChildren(body, emptyState('records', filtered ? 'No emergencies match these filters' : 'No emergencies registered yet', filtered ? 'Try clearing a filter or changing the search.' : 'Registered emergencies are listed here with their status, ambulance and hospital.',
          h('button', { class: 'btn btn-sm btn-primary', type: 'button', onClick: () => navigate('new') }, icon('plus'), 'New emergency')));
        return;
      }
      replaceChildren(body, h('div', { class: 'table-wrap' }, h('table', { class: 'table stack' },
        h('thead', null, h('tr', null, ['ID', 'Location', 'Priority', 'Status', 'Ambulance', 'Hospital', 'Queue / trip', ''].map((t) => h('th', null, t)))),
        h('tbody', null, rows.map((e) => h('tr', { 'data-testid': 'record-row', dataset: { id: e.id } },
          h('td', { 'data-label': 'ID' }, h('span', { class: 'mono', style: 'font-weight:700' }, e.id)),
          h('td', { 'data-label': 'Location' }, h('div', null, e.locationName), h('div', { class: 'hint' }, e.description)),
          h('td', { 'data-label': 'Priority' }, priorityBadge(e.priority)),
          h('td', { 'data-label': 'Status' }, statusBadge(e.status)),
          h('td', { 'data-label': 'Ambulance' }, e.assignedAmbulanceId ? h('span', { class: 'mono' }, e.assignedAmbulanceId) : h('span', { class: 'faint' }, '—')),
          h('td', { 'data-label': 'Hospital' }, e.hospitalName || h('span', { class: 'faint' }, '—')),
          h('td', { 'data-label': 'Queue / trip' }, e.queuePosition ? `#${e.queuePosition}` : e.trip && e.status !== 'Assigned' ? `${e.trip.percent}%` : h('span', { class: 'faint' }, '—')),
          h('td', { class: 'actions' }, h('button', { class: 'btn btn-sm', type: 'button', 'data-testid': 'row-details', onClick: () => openDetail(e.id) }, 'Details')))))))); 
      if (!openedFromLink && params.get('open')) { openedFromLink = true; if (items.some((e) => e.id === params.get('open'))) openDetail(params.get('open')); }
    }

    function openDetail(id) {
      const e = store.emergency(id) || (items || []).find((x) => x.id === id);
      if (!e) return;
      const act = (fn) => async (event) => { const result = await runOnce(event.currentTarget, () => fn(e)); if (result && result.ok) closeDialog(); else if (result && result.cancelled) openDetail(id); };
      const buttons = [];
      if (e.status === 'Pending' || e.status === 'Assigned') buttons.push(h('button', { class: 'btn btn-primary', type: 'button', 'data-testid': 'detail-open-dispatch', onClick: () => { closeDialog(); navigate('dispatch', { e: e.id }); } }, icon('dispatch'), 'Open in Live Dispatch'));
      if (e.status === 'Assigned' && e.hospitalId) buttons.push(h('button', { class: 'btn', type: 'button', 'data-testid': 'detail-start', onClick: act(startTrip) }, icon('play'), 'Start trip'));
      if (e.status === 'En Route') buttons.push(h('button', { class: 'btn btn-success', type: 'button', 'data-testid': 'detail-complete', onClick: act(completeTrip) }, icon('checkCircle'), 'Complete now'));
      const route = (title, r) => r ? h('div', { class: 'stack-sm' }, h('div', { class: 'section-title' }, title), h('div', { class: 'row' }, h('span', { class: 'chip' }, formatKm(r.distanceKm)), h('span', { class: 'chip' }, `${formatMinutes(r.estimatedMinutes)} (simulated, traffic-adjusted)`)), routeSteps(r.locations)) : null;
      const detail = h('div', { class: 'stack', 'data-testid': 'detail-panel' },
        h('div', { class: 'row' }, priorityBadge(e.priority), statusBadge(e.status)),
        h('dl', { class: 'kv' },
          h('dt', null, 'Description'), h('dd', null, e.description),
          h('dt', null, 'Location'), h('dd', null, `${e.locationName} (${e.locationId})`),
          h('dt', null, 'Queue position'), h('dd', null, e.queuePosition ? `#${e.queuePosition}` : '—'),
          h('dt', null, 'Ambulance'), h('dd', null, e.assignedAmbulanceId || 'Not assigned yet'),
          h('dt', null, 'Hospital'), h('dd', null, e.hospitalName || 'Not chosen yet'),
          h('dt', null, 'Registered'), h('dd', null, fmtTime(e.createdAt)),
          h('dt', null, 'Dispatched'), h('dd', null, fmtTime(e.dispatchedAt)),
          h('dt', null, 'Trip started'), h('dd', null, fmtTime(e.tripStartedAt)),
          h('dt', null, 'Completed'), h('dd', null, fmtTime(e.completedAt)),
          e.trip ? [h('dt', null, 'Simulated trip'), h('dd', null, `${e.trip.phase} · ${e.trip.percent}% of ${formatMinutes(e.trip.totalMinutes)} (simulated time)`)] : null),
        route('Ambulance route', e.ambulanceRoute), route('Hospital route', e.hospitalRoute),
        buttons.length ? h('div', { class: 'row' }, buttons) : null);
      openPanel(`Emergency ${e.id}`, detail);
    }

    const unsubscribe = store.subscribe(() => load());
    load();
    return () => { token++; unsubscribe(); };
  }
};
