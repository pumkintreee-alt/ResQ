// dashboard.js - overview. Every number comes from GET /api/dashboard and /api/emergencies.
import { h, replaceChildren, skeleton, errorState, emptyState, priorityBadge, statusBadge, formatKm } from '../ui.js';
import { icon } from '../icons.js';

function statCard({ label, value, sub, color, iconName, href, testid }) {
  return h('a', { class: 'card stat', href, style: `--stat-c:${color}; text-decoration:none; color:inherit`, 'data-testid': testid },
    h('div', { class: 'label' }, icon(iconName), label), h('div', { class: 'value' }, String(value)), h('div', { class: 'sub' }, sub));
}

function distributionBar(segments, total, emptyText) {
  if (!total) return h('p', { class: 'hint' }, emptyText);
  const bar = h('div', { class: 'bar', role: 'img', 'aria-label': segments.map((s) => `${s.label}: ${s.value}`).join(', ') });
  for (const segment of segments) if (segment.value > 0) bar.append(h('span', { style: `width:${(segment.value / total) * 100}%;background:${segment.color}`, title: `${segment.label}: ${segment.value}` }));
  const legend = h('div', { class: 'legend-row' }, segments.map((s) => h('span', null, h('i', { style: `background:${s.color}` }), `${s.label} ${s.value}`)));
  return h('div', null, bar, legend);
}

function activityLine(emergency) {
  if (emergency.status === 'Pending') return `Waiting in the queue (position ${emergency.queuePosition})`;
  const parts = [`Ambulance ${emergency.assignedAmbulanceId}`];
  if (emergency.ambulanceRoute) parts.push(`${formatKm(emergency.ambulanceRoute.distanceKm)}, ETA ${Number(emergency.ambulanceRoute.estimatedMinutes.toFixed(1))} min`);
  if (emergency.status === 'En Route' && emergency.trip) parts.push(`${emergency.trip.percent}% of the trip`);
  if (emergency.hospitalName) parts.push(`to ${emergency.hospitalName}`);
  return parts.join(' · ');
}

export default {
  title: 'Dashboard',
  mount(root, { store, navigate }) {
    const stats = h('div', { class: 'grid stats', 'data-testid': 'stats' });
    const next = h('div', { 'data-testid': 'next-card' });
    const statusCard = h('div', { class: 'card-body' });
    const fleetCard = h('div', { class: 'card-body' });
    const recent = h('div', { 'data-testid': 'recent-activity' });
    const notice = h('div', { class: 'card-body stack-sm' });

    root.append(
      h('div', { class: 'stack' }, stats,
        h('div', { class: 'grid dash' },
          h('div', { class: 'stack' },
            h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('clock'), h('h2', null, 'Recent emergency activity'), h('div', { class: 'right' }, h('a', { href: '#/records' }, 'All records'))), recent),
            h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('records'), h('h2', null, 'Emergencies by status')), statusCard)),
          h('div', { class: 'stack' },
            h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('flag'), h('h2', null, 'Next in the priority queue')), next),
            h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('ambulance'), h('h2', null, 'Ambulance fleet (simulated)')), fleetCard),
            h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('info'), h('h2', null, 'About this data')), notice)))));

    function render() {
      const { dashboard, emergencies, lastError } = store.state;
      if (!dashboard) {
        const loading = lastError ? errorState(lastError.message, () => store.refresh({ includeStatic: true })) : skeleton(4, 20);
        replaceChildren(stats, loading); [next, statusCard, fleetCard, recent, notice].forEach((n) => replaceChildren(n, skeleton(2)));
        return;
      }
      const c = dashboard.counts;
      replaceChildren(stats,
        statCard({ label: 'Total emergencies', value: c.totalEmergencies, sub: 'since the simulation started', color: 'var(--accent)', iconName: 'records', href: '#/records', testid: 'stat-total' }),
        statCard({ label: 'Pending', value: c.pending, sub: 'waiting for an ambulance', color: 'var(--pending)', iconName: 'clock', href: '#/dispatch', testid: 'stat-pending' }),
        statCard({ label: 'Assigned', value: c.assigned, sub: c.enRoute ? `plus ${c.enRoute} en route` : 'none en route', color: 'var(--assigned)', iconName: 'route', href: '#/records?status=Assigned', testid: 'stat-assigned' }),
        statCard({ label: 'Completed', value: c.completed, sub: 'finished emergencies', color: 'var(--completed)', iconName: 'checkCircle', href: '#/records?status=Completed', testid: 'stat-completed' }),
        statCard({ label: 'Available', value: c.ambulancesAvailable, sub: `ambulances ready · ${c.ambulancesAvailable + c.ambulancesBusy} in the fleet`, color: 'var(--ok)', iconName: 'ambulance', href: '#/fleet?status=Available', testid: 'stat-available' }),
        statCard({ label: 'Active trips', value: c.activeTrips, sub: `${c.enRoute} en route (simulated)`, color: 'var(--enroute)', iconName: 'dispatch', href: '#/dispatch', testid: 'stat-active' }),
        statCard({ label: 'Road traffic', value: c.roadsHeavy + c.roadsBlocked, sub: `heavy or blocked of ${c.roads} roads (simulated)`, color: c.roadsBlocked ? 'var(--danger)' : 'var(--warn)', iconName: 'network', href: '#/dispatch', testid: 'stat-traffic' }),
        statCard({ label: 'Busy', value: c.ambulancesBusy, sub: 'ambulances on an emergency', color: 'var(--warn)', iconName: 'ambulance', href: '#/fleet?status=Busy', testid: 'stat-busy' }));

      // next emergency
      const n = dashboard.nextEmergency;
      replaceChildren(next, n
        ? h('div', { class: 'card-body stack-sm' },
            h('div', { class: 'row' }, h('strong', { class: 'mono', 'data-testid': 'next-id' }, n.id), priorityBadge(n.priority), statusBadge(n.status)),
            h('div', null, n.description), h('div', { class: 'muted row' }, icon('pin'), n.locationName),
            h('button', { class: 'btn btn-primary btn-block', type: 'button', 'data-testid': 'open-dispatch', onClick: () => navigate('dispatch', { e: n.id }) }, icon('dispatch'), 'Open in Live Dispatch'))
        : emptyState('checkCircle', 'No emergencies are waiting', 'New emergencies appear here in priority order.',
            h('button', { class: 'btn btn-sm', type: 'button', onClick: () => navigate('new') }, icon('plus'), 'Register an emergency')));

      // distribution bars
      replaceChildren(statusCard, distributionBar([
        { label: 'Pending', value: c.pending, color: 'var(--pending)' }, { label: 'Assigned', value: c.assigned, color: 'var(--assigned)' },
        { label: 'En Route', value: c.enRoute, color: 'var(--enroute)' }, { label: 'Completed', value: c.completed, color: 'var(--completed)' }], c.totalEmergencies, 'No emergencies have been registered yet.'));
      replaceChildren(fleetCard, distributionBar([
        { label: 'Available', value: c.ambulancesAvailable, color: 'var(--ok)' }, { label: 'Busy', value: c.ambulancesBusy, color: 'var(--warn)' }],
        c.ambulancesAvailable + c.ambulancesBusy, 'No ambulances are defined in the data files.'));

      // recent activity (latest registrations; the API has no timestamps, so order = arrival number)
      const latest = [...(emergencies || [])].sort((a, b) => b.sequence - a.sequence).slice(0, 8);
      replaceChildren(recent, latest.length
        ? h('div', { class: 'list' }, latest.map((e) => h('button', { class: 'list-item', type: 'button', 'data-testid': 'activity-item', onClick: () => navigate('records', { open: e.id }) },
            statusBadge(e.status),
            h('div', null, h('div', { class: 'title' }, h('span', { class: 'mono' }, e.id), priorityBadge(e.priority)), h('div', { class: 'meta' }, `${e.locationName} · ${activityLine(e)}`)),
            icon('route'))))
        : emptyState('records', 'No emergency activity yet', 'Registered emergencies will be listed here.', h('button', { class: 'btn btn-primary btn-sm', type: 'button', onClick: () => navigate('new') }, icon('plus'), 'New emergency')));

      replaceChildren(notice,
        h('p', null, dashboard.notice),
        h('p', { class: 'hint' }, `ETAs are simulated: assumed average speed ${dashboard.assumedAverageSpeedKmh} km/h multiplied by simulated traffic levels. There is no live traffic or GPS. Trips run ${dashboard.timeScale}× faster than real time.`),
        h('p', { class: 'hint' }, `${c.locations} locations · ${c.roads} roads · ${c.hospitals} hospitals loaded from the local data files.`));
    }

    const unsubscribe = store.subscribe(render);
    render();
    return unsubscribe;
  }
};
