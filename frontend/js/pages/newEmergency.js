// newEmergency.js - register an emergency. Validation here is only for instant feedback;
// the C++ server validates again and remains the authority.
import { api, ApiError } from '../api.js';
import { validateEmergencyForm, PRIORITIES, EMERGENCY_TYPES } from '../validate.js';
import { h, replaceChildren, runOnce, toast, banner, emptyState, priorityBadge } from '../ui.js';
import { icon } from '../icons.js';
import { typeLabel, pickupLocations } from '../geo.js';

const PRIORITY_HELP = {
  High: 'Served first.',
  Medium: 'Served after High.',
  Low: 'Served after Medium.'
};
const TYPE_ORDER = ['Landmark', 'PickupArea', 'Junction'];

export default {
  title: 'New Emergency',
  mount(root, { store, navigate }) {
    const touched = new Set();
    let attempted = false;

    // ---- form controls ----
    const location = h('select', { class: 'select', id: 'f-location', name: 'locationId', 'aria-describedby': 'e-location', 'data-testid': 'field-location', required: true });
    const emergencyType = h('select', { class: 'select', id: 'f-emergency-type', name: 'emergencyType', 'aria-describedby': 'e-emergency-type', 'data-testid': 'field-emergency-type', required: true }, h('option', { value: '' }, 'Select emergency type…'), EMERGENCY_TYPES.map((type) => h('option', { value: type }, type)));
    const description = h('textarea', { class: 'textarea', id: 'f-description', name: 'description', 'aria-describedby': 'e-description', placeholder: 'e.g. Simulated road accident, two vehicles', 'data-testid': 'field-description' });
    const counter = h('div', { class: 'counter', 'aria-live': 'polite', 'data-testid': 'counter' });
    const errors = { locationId: h('div', { class: 'field-error', id: 'e-location', 'data-testid': 'error-location' }), emergencyType: h('div', { class: 'field-error', id: 'e-emergency-type', 'data-testid': 'error-emergency-type' }), description: h('div', { class: 'field-error', id: 'e-description', 'data-testid': 'error-description' }), priority: h('div', { class: 'field-error', id: 'e-priority', 'data-testid': 'error-priority' }) };
    const radios = PRIORITIES.map((p) => {
      const input = h('input', { type: 'radio', name: 'priority', value: p, 'data-testid': `priority-${p}` });
      return { input, node: h('label', { class: `radio-card rc-${p.toLowerCase()}` }, input, h('span', { class: 'face' }, h('strong', null, icon('flag'), p), h('small', null, PRIORITY_HELP[p]))) };
    });
    const submit = h('button', { class: 'btn btn-primary', type: 'submit', 'data-testid': 'submit' }, icon('plus'), 'Register emergency');
    const clearButton = h('button', { class: 'btn btn-ghost', type: 'button', 'data-testid': 'clear' }, 'Clear form');
    const result = h('div', { 'data-testid': 'result' });
    const form = h('form', { class: 'stack', novalidate: true, 'data-testid': 'emergency-form', 'aria-label': 'Register an emergency' },
      h('div', { class: 'field' }, h('label', { for: 'f-location' }, 'Pickup area ', h('span', { class: 'req', 'aria-hidden': 'true' }, '*')), location, h('div', { class: 'hint' }, 'Only pickup areas are listed. Hospitals are destinations and ambulance bases are starting points, so they cannot be an emergency location.'), errors.locationId),
      h('div', { class: 'field' }, h('label', { for: 'f-emergency-type' }, 'Emergency type ', h('span', { class: 'req', 'aria-hidden': 'true' }, '*')), emergencyType, h('div', { class: 'hint' }, 'The selected type determines which hospitals are suitable destinations.'), errors.emergencyType),
      h('div', { class: 'field' }, h('label', { for: 'f-description' }, 'Description ', h('span', { class: 'req', 'aria-hidden': 'true' }, '*')), description, counter, errors.description),
      h('fieldset', { class: 'field', style: 'border:0;padding:0;margin:0', 'aria-describedby': 'e-priority' }, h('legend', { class: 'label-text', style: 'padding:0;margin-bottom:6px' }, 'Priority ', h('span', { class: 'req', 'aria-hidden': 'true' }, '*')), h('div', { class: 'radio-cards' }, radios.map((r) => r.node)), errors.priority),
      h('div', { class: 'row' }, submit, clearButton));
    const queueHost = h('div', { 'data-testid': 'queue-preview' });

    root.append(h('div', { class: 'grid', style: 'grid-template-columns:minmax(0,1.3fr) minmax(0,1fr);align-items:start' },
      h('div', { class: 'stack' }, result, h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('plus'), h('h2', null, 'Register an emergency')), h('div', { class: 'card-body' }, form))),
      h('div', { class: 'stack' },
        h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('flag'), h('h2', null, 'Waiting queue')), queueHost),
        h('section', { class: 'card' }, h('div', { class: 'card-head' }, icon('info'), h('h2', null, 'How priorities work')),
          h('div', { class: 'card-body stack-sm' },
            h('p', null, 'Higher priority is dispatched first. Emergencies with the same priority are dispatched in the order they were registered (first in, first out).'),
            h('p', { class: 'hint' }, 'Priority levels are demonstration labels for this simulation, not a medical triage standard.'))))));
    root.querySelector('.grid').classList.add('responsive-two');

    // ---- helpers ----
    const selectedPriority = () => radios.find((r) => r.input.checked)?.input.value || '';
    const values = () => ({ locationId: location.value, description: description.value, priority: selectedPriority(), emergencyType: emergencyType.value });
    const rules = () => ({ locationIds: pickupLocations(store.state.map?.locations).map((l) => l.id), maxLength: store.state.dashboard?.limits?.descriptionMaxLength, emergencyTypes: EMERGENCY_TYPES });

    function showErrors(errorMap, onlyTouched) {
      for (const field of ['locationId', 'emergencyType', 'description', 'priority']) {
        const message = errorMap[field] && (!onlyTouched || touched.has(field) || attempted) ? errorMap[field] : '';
        errors[field].textContent = message;
        const control = field === 'locationId' ? location : field === 'emergencyType' ? emergencyType : field === 'description' ? description : null;
        if (control) { if (message) control.setAttribute('aria-invalid', 'true'); else control.removeAttribute('aria-invalid'); }
      }
    }
    const revalidate = () => showErrors(validateEmergencyForm(values(), rules()).errors, true);
    function updateCounter() {
      const max = rules().maxLength;
      const used = description.value.trim().length;
      counter.textContent = max ? `${used} / ${max}` : `${used}`;
      counter.classList.toggle('over', !!max && used > max);
    }

    function fillLocations() {
      const locations = store.state.map ? pickupLocations(store.state.map.locations) : null;
      if (!locations) { replaceChildren(location, h('option', { value: '' }, 'Loading locations…')); location.disabled = true; return; }
      const previous = location.value;
      const options = [h('option', { value: '' }, 'Select a pickup area…')];
      const types = [...new Set([...TYPE_ORDER, ...locations.map((l) => l.type)])];
      for (const type of types) {
        const group = locations.filter((l) => l.type === type);
        if (group.length) options.push(h('optgroup', { label: typeLabel(type) + (group.length > 1 ? 's' : '') }, group.map((l) => h('option', { value: l.id }, `${l.name} (${l.id})`))));
      }
      replaceChildren(location, ...options);
      location.disabled = false;
      location.value = locations.some((l) => l.id === previous) ? previous : '';
    }

    function renderQueue() {
      const queue = store.waitingQueue();
      if (!store.state.emergencies) { replaceChildren(queueHost, h('div', { class: 'card-body' }, 'Loading…')); return; }
      replaceChildren(queueHost, queue.length
        ? h('div', { class: 'list' }, queue.map((e) => h('div', { class: 'list-item' }, h('span', { class: `rank${e.queuePosition === 1 ? ' head' : ''}` }, String(e.queuePosition)),
            h('div', null, h('div', { class: 'title' }, h('span', { class: 'mono' }, e.id), priorityBadge(e.priority)), h('div', { class: 'meta' }, `${e.locationName} · ${e.description}`)), null)))
        : emptyState('checkCircle', 'The queue is empty', 'Registered emergencies wait here until an ambulance is assigned.'));
    }

    // ---- events ----
    location.addEventListener('blur', () => { touched.add('locationId'); revalidate(); });
    location.addEventListener('change', () => { touched.add('locationId'); revalidate(); });
    emergencyType.addEventListener('change', () => { touched.add('emergencyType'); revalidate(); });
    emergencyType.addEventListener('blur', () => { touched.add('emergencyType'); revalidate(); });
    description.addEventListener('blur', () => { touched.add('description'); revalidate(); });
    description.addEventListener('input', () => { updateCounter(); if (touched.has('description') || attempted) revalidate(); });
    radios.forEach((r) => r.input.addEventListener('change', () => { touched.add('priority'); revalidate(); }));

    function resetForm() {
      form.reset(); touched.clear(); attempted = false; showErrors({}, false); updateCounter();
    }
    clearButton.addEventListener('click', () => { resetForm(); replaceChildren(result); location.focus(); });

    form.addEventListener('submit', (event) => {
      event.preventDefault();
      runOnce(submit, async () => {
        attempted = true;
        replaceChildren(result);
        const check = validateEmergencyForm(values(), rules());
        showErrors(check.errors, false);
        if (!check.valid) {
          const first = ['locationId', 'emergencyType', 'description', 'priority'].find((f) => check.errors[f]);
          (first === 'locationId' ? location : first === 'emergencyType' ? emergencyType : first === 'description' ? description : radios[0].input).focus();
          return;
        }
        try {
          const created = await api.createEmergency(check.clean);
          toast('success', 'Emergency registered', `${created.id} is waiting in position ${created.queuePosition}.`);
          replaceChildren(result, banner('ok', `${created.id} registered`, `${created.emergencyType} emergency · ${created.priority} priority at ${created.locationName}. Queue position: ${created.queuePosition}.`,
            [h('button', { class: 'btn btn-sm btn-primary', type: 'button', 'data-testid': 'go-dispatch', onClick: () => navigate('dispatch', { e: created.id }) }, icon('dispatch'), 'Open in Live Dispatch'),
             h('button', { class: 'btn btn-sm', type: 'button', onClick: () => replaceChildren(result) }, 'Dismiss')]));
          resetForm();
          await store.refresh();
        } catch (error) {
          const apiError = error instanceof ApiError ? error : new ApiError({ status: 0, code: 'UNEXPECTED', message: 'Unexpected error.' });
          const map = { UNKNOWN_LOCATION: 'locationId', INVALID_PRIORITY: 'priority', INVALID_PICKUP_LOCATION: 'locationId' };
          const field = map[apiError.code] || (apiError.code === 'INVALID_FIELD' && apiError.message.toLowerCase().includes('emergency type') ? 'emergencyType' : apiError.code === 'INVALID_FIELD' ? 'description' : null);
          if (field) showErrors({ [field]: apiError.message }, false);
          replaceChildren(result, banner('error', 'The emergency was not registered', apiError.message));
          toast('error', 'Not registered', apiError.message);
        }
      });
    });

    const render = () => { fillLocations(); renderQueue(); updateCounter(); };
    const unsubscribe = store.subscribe(render);
    render();
    return unsubscribe;
  }
};
