// actions.js - the operations a dispatcher can perform. Each one: confirm (when important),
// call the C++ API, report the result, refresh the data. Duplicate clicks are ignored while
// a request for the same operation is running.
import { api, ApiError } from './api.js';
import { store } from './store.js';
import { confirmDialog, formatKm, formatMinutes, toast } from './ui.js';

const running = new Set();

async function perform(key, work) {
  if (running.has(key)) return { ok: false, duplicate: true };
  running.add(key);
  try {
    const data = await work();
    await store.refresh();
    return { ok: true, data };
  } catch (error) {
    const apiError = error instanceof ApiError ? error : new ApiError({ status: 0, code: 'UNEXPECTED', message: 'Unexpected error.' });
    toast('error', 'Action not completed', apiError.message);
    if (!apiError.network) await store.refresh();   // a conflict usually means our view is out of date
    return { ok: false, error: apiError };
  } finally {
    running.delete(key);
  }
}

// candidate: an object from the recommendation (ambulanceId, distanceKm, estimatedMinutes ...)
export async function assignAmbulance(emergency, candidate) {
  const sure = await confirmDialog({
    title: 'Confirm ambulance assignment',
    message: 'The ambulance will become Busy and the emergency leaves the waiting queue.',
    details: [
      ['Emergency', `${emergency.id} · ${emergency.priority}`],
      ['Location', emergency.locationName],
      ['Ambulance', `${candidate.ambulanceId} (from ${candidate.baseLocationName})`],
      ['Road distance', formatKm(candidate.distanceKm)],
      ['Simulated ETA', formatMinutes(candidate.estimatedMinutes)]
    ],
    confirmLabel: 'Assign ambulance'
  });
  if (!sure) return { ok: false, cancelled: true };
  const result = await perform(`assign:${emergency.id}`, () => api.confirm(emergency.id, candidate.ambulanceId));
  if (result.ok) toast('success', 'Ambulance assigned', `${candidate.ambulanceId} is now handling ${emergency.id}.`);
  return result;
}

export async function chooseHospital(emergency, hospital) {
  const result = await perform(`hospital:${emergency.id}`, () => api.selectHospital(emergency.id, hospital.id));
  if (result.ok) toast('success', 'Destination saved', `${hospital.name} selected for ${emergency.id}.`);
  return result;
}

export async function startTrip(emergency) {
  const sure = await confirmDialog({
    title: 'Start the simulated trip?',
    message: 'The emergency will change to En Route. This is a simulation; nobody is dispatched.',
    details: [['Emergency', emergency.id], ['Ambulance', emergency.assignedAmbulanceId || '—'], ['Hospital', emergency.hospitalName || '—']],
    confirmLabel: 'Start trip'
  });
  if (!sure) return { ok: false, cancelled: true };
  const result = await perform(`status:${emergency.id}`, () => api.updateStatus(emergency.id, 'EnRoute'));
  if (result.ok) toast('success', 'Trip started', `${emergency.id} is now En Route.`);
  return result;
}

export async function completeTrip(emergency) {
  const sure = await confirmDialog({
    title: 'Complete this emergency?',
    message: 'The emergency will be marked Completed and the ambulance becomes Available again.',
    details: [['Emergency', emergency.id], ['Ambulance', emergency.assignedAmbulanceId || '—']],
    confirmLabel: 'Mark completed'
  });
  if (!sure) return { ok: false, cancelled: true };
  const result = await perform(`status:${emergency.id}`, () => api.updateStatus(emergency.id, 'Completed'));
  if (result.ok) toast('success', 'Emergency completed', `${emergency.assignedAmbulanceId || 'The ambulance'} is available again.`);
  return result;
}

export async function resetSimulation() {
  const result = await perform('reset', () => api.reset());
  if (result.ok) toast('success', 'Simulation reset', 'All emergencies were deleted and every ambulance is available.');
  return result;
}
