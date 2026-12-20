// hospitals.js - the hospitals from data/hospitals.json. Road distances come from the C++ API
// (GET /api/hospitals?emergencyId=...). ResQ knows nothing about capacity or clinical suitability.
import { api } from '../api.js';
import { h, replaceChildren, skeleton, emptyState, errorState, banner, formatKm, formatMinutes, routeSteps, priorityBadge } from '../ui.js';
import { icon } from '../icons.js';
import { pickupLocations } from '../geo.js';

export default {
  title: 'Hospitals',
  mount(root, { store }) {
    let emergencyId = '';
    let distances = null, distanceError = null, loading = false, token = 0;
    const picker = h('select', { class: 'select', id: 'h-emergency', 'data-testid': 'hospital-emergency-select' });
    picker.addEventListener('change', () => { emergencyId = picker.value; loadDistances(); });
    const grid = h('div', { class: 'grid stats', style: 'grid-template-columns:repeat(auto-fill,minmax(300px,1fr))', 'data-testid': 'hospital-list' });
    const hint = h('div');
    const pickupHost = h('div', { class: 'card-body stack-sm', 'data-testid': 'pickup-list' });

    root.append(h('div', { class: 'stack' },
      h('div', { class: 'banner info' }, icon('info'), h('div', null, h('strong', null, 'Hospital capabilities'), h('span', null, 'ResQ filters destinations using the emergency category and the specialties recorded for each hospital. It does not track live bed capacity.'))),
      h('section', { class: 'card' }, h('div', { class: 'card-body stack-sm' },
        h('div', { class: 'field', style: 'max-width:520px' }, h('label', { for: 'h-emergency' }, 'Show road distances from an emergency'), picker), hint)),
      grid,
      h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('pin'), h('h2', null, 'Pickup areas (not hospitals)')), pickupHost)));

    async function loadDistances() {
      const mine = ++token;
      distances = null; distanceError = null;
      if (!emergencyId) { render(); return; }
      loading = true; render();
      try { const data = await api.hospitals(emergencyId); if (mine !== token) return; distances = data.hospitals; }
      catch (error) { if (mine !== token) return; distanceError = error; }
      loading = false; render();
    }

    function fillPicker() {
      const list = [...(store.state.emergencies || [])].sort((a, b) => b.sequence - a.sequence);
      const signature = list.map((e) => e.id).join(',');
      if (picker.dataset.sig === signature) return;
      picker.dataset.sig = signature;
      replaceChildren(picker, h('option', { value: '' }, 'No emergency selected'), list.map((e) => h('option', { value: e.id, selected: e.id === emergencyId }, `${e.id} · ${e.priority} · ${e.locationName} (${e.status})`)));
      picker.value = list.some((e) => e.id === emergencyId) ? emergencyId : '';
      if (picker.value !== emergencyId) { emergencyId = picker.value; distances = null; }
    }

    function render() {
      fillPicker();
      const hospitals = store.state.hospitals;
      if (!hospitals) { replaceChildren(grid, skeleton(3, 80)); return; }
      const noSuitable = emergencyId && distances && !distances.some((d) => d.eligible && d.reachable);
      replaceChildren(hint, loading ? h('span', { class: 'hint' }, 'Calculating road distances on the server…')
        : distanceError ? errorState(distanceError.message, loadDistances)
        : noSuitable ? banner('warn', 'No suitable hospital found', 'No reachable hospital in the current dataset supports this emergency category.')
        : emergencyId && distances ? h('span', { class: 'hint' }, 'Eligible hospitals are filtered by the emergency type. Routes and fare estimates are calculated by the C++ server from the emergency pickup.') : h('span', { class: 'hint' }, 'Pick an emergency to compare road distances to each hospital.'));
      if (!hospitals.length) { replaceChildren(grid, emptyState('hospital', 'No hospitals defined', 'Hospitals are read from data/hospitals.json.')); return; }
      const byId = new Map((distances || []).map((d) => [d.id, d]));
      const nearest = (distances || []).find((d) => d.reachable && d.eligible);
      // when distances are known, use the server's order (nearest first)
      const ordered = distances ? distances.map((d) => hospitals.find((x) => x.id === d.id)).filter(Boolean) : hospitals;
      replaceChildren(grid, ordered.map((hospital) => {
        const d = byId.get(hospital.id);
        return h('article', { class: 'card card-pad stack-sm', 'data-testid': 'hospital-card', dataset: { id: hospital.id } },
          h('div', { class: 'row between' }, h('div', { class: 'row' }, icon('hospital', 'lg'), h('strong', null, hospital.name)), h('span', { class: 'chip mono' }, hospital.id)),
          h('div', { class: 'muted row' }, icon('pin'), hospital.locationName),
          h('div', { class: 'row wrap' }, (hospital.specialties || []).map((specialty) => h('span', { class: 'chip' }, specialty))),
          d ? (!d.eligible
            ? h('span', { class: 'chip', 'data-testid': 'hospital-unsuitable' }, d.suitabilityReason || 'Not suitable for this emergency')
            : d.reachable
              ? h('div', { class: 'stack-sm' }, h('div', { class: 'row wrap' }, h('span', { class: 'chip', 'data-testid': 'hospital-km' }, formatKm(d.distanceKm)), h('span', { class: 'chip' }, `${formatMinutes(d.estimatedMinutes)} estimated`), h('span', { class: 'chip' }, `PKR ${Math.round(d.fare?.total || 0)}`), nearest && nearest.id === d.id ? h('span', { class: 'chip', style: 'color:var(--ok)' }, 'Lowest ETA') : null), routeSteps(d.route))
              : h('span', { class: 'chip', 'data-testid': 'hospital-unreachable' }, 'No road route from this emergency')) : null);
      }));
    }
    function renderPickups() {
      const areas = pickupLocations(store.state.map?.locations);
      replaceChildren(pickupHost, h('p', { class: 'hint' }, 'Emergencies are registered at these simulated pickup areas. Hospitals above are only destinations; they can never be an emergency location.'),
        h('div', { class: 'row' }, areas.map((l) => h('span', { class: 'chip' }, `${l.name} (${l.id})`))));
    }
    const unsubscribe = store.subscribe(() => { render(); renderPickups(); });
    render(); renderPickups();
    return () => { token++; unsubscribe(); };
  }
};
