// fleet.js - the simulated ambulances. Availability changes only through dispatch actions in C++.
import { h, replaceChildren, skeleton, emptyState, ambulanceBadge } from '../ui.js';
import { icon } from '../icons.js';

function tripText(e) {
  if (!e || !e.trip) return h('span', { class: 'faint' }, '—');
  if (e.status === 'Assigned') return 'Dispatched, trip not started';
  return `${e.trip.percent}% · ${Number(e.trip.remainingMinutes.toFixed(1))} min left (simulated)`;
}

export default {
  title: 'Ambulance Fleet',
  mount(root, { store, navigate, params }) {
    let filter = ['Available', 'Busy'].includes(params.get('status')) ? params.get('status') : 'All';
    const summary = h('div', { class: 'row', 'data-testid': 'fleet-summary' });
    const body = h('div', { 'data-testid': 'fleet-list' });
    const buttons = ['All', 'Available', 'Busy'].map((name) => h('button', { type: 'button', 'data-testid': `fleet-filter-${name}`, onClick: () => { filter = name; render(); } }, name));
    root.append(h('div', { class: 'stack' },
      h('div', { class: 'banner info' }, icon('info'), h('div', null, h('strong', null, 'Simulated fleet'), h('span', null, 'These ambulances and their status are simulated. Positions are always the base location. There is no GPS or real-time tracking. Status changes only when a dispatch is confirmed or completed.'))),
      h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('ambulance'), h('h2', null, 'Ambulances'), h('div', { class: 'right' }, summary, h('div', { class: 'segmented', role: 'group', 'aria-label': 'Filter by status' }, buttons))), body)));

    function render() {
      buttons.forEach((b, i) => b.setAttribute('aria-pressed', String(['All', 'Available', 'Busy'][i] === filter)));
      const fleet = store.state.ambulances;
      if (!fleet) { replaceChildren(body, h('div', { class: 'card-body' }, skeleton(4, 22))); return; }
      const available = fleet.filter((a) => a.status === 'Available').length;
      replaceChildren(summary, h('span', { class: 'chip' }, `${fleet.length} total`), h('span', { class: 'chip' }, `${available} available`), h('span', { class: 'chip' }, `${fleet.length - available} busy`));
      const rows = fleet.filter((a) => filter === 'All' || a.status === filter);
      if (!rows.length) { replaceChildren(body, emptyState('ambulance', fleet.length ? `No ${filter.toLowerCase()} ambulances` : 'No ambulances defined', fleet.length ? 'Try another filter.' : 'Ambulances are read from data/ambulances.json.')); return; }
      replaceChildren(body, h('div', { class: 'table-wrap' }, h('table', { class: 'table stack' },
        h('thead', null, h('tr', null, ['Ambulance', 'Base location', 'Status', 'Current emergency', 'Simulated trip'].map((t) => h('th', null, t)))),
        h('tbody', null, rows.map((a) => h('tr', { 'data-testid': 'fleet-row', dataset: { id: a.id } },
          h('td', { 'data-label': 'Ambulance' }, h('span', { class: 'mono', style: 'font-weight:700' }, a.id), h('div', { class: 'hint' }, a.name)),
          h('td', { 'data-label': 'Base location' }, a.baseLocationName, h('div', { class: 'hint mono' }, a.baseLocationId)),
          h('td', { 'data-label': 'Status' }, ambulanceBadge(a.status)),
          h('td', { 'data-label': 'Current emergency' }, a.currentEmergencyId ? h('a', { href: `#/records?open=${encodeURIComponent(a.currentEmergencyId)}`, class: 'mono' }, a.currentEmergencyId) : h('span', { class: 'faint' }, '—')),
          h('td', { 'data-label': 'Simulated trip' }, tripText(store.emergency(a.currentEmergencyId)))))))));
    }
    const unsubscribe = store.subscribe(render);
    render();
    return unsubscribe;
  }
};
