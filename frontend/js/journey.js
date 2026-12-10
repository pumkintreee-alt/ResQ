// journey.js - small PURE helpers for the ambulance journey (no DOM, unit-tested with `node --test`).
//
// The C++ server decides where the ambulance is (GET /api/simulation, field trip.position). This file only
// turns that answer into words and into x/y coordinates on the diagram. Nothing here calculates a route
// and nothing here keeps its own clock.

// Stage names the server uses in trip.phase -> text shown to the dispatcher.
export const PHASE_LABEL = {
  NotStarted: 'Ambulance assigned — trip not started',
  ToIncident: 'En route to emergency',
  AtIncident: 'Emergency reached — patient picked up',
  ToHospital: 'En route to hospital',
  Completed: 'Patient delivered — journey completed'
};

// Which of the two Dijkstra routes is the ambulance on? (stage 1 = base -> emergency, stage 2 = emergency -> hospital)
export function legForPhase(phase) {
  return phase === 'AtIncident' || phase === 'ToHospital' || phase === 'Completed' ? 'hospital' : 'ambulance';
}

// x/y of the ambulance. `positions` is a Map id -> {x, y} (the diagram layout). `position` is trip.position.
// Moves along the straight line between the two nodes of the current road, by `fraction`.
export function markerPoint(positions, position) {
  if (!position || !positions) return null;
  const at = position.atLocation && positions.get(position.atLocation.id);
  if (at) return { x: at.x, y: at.y };
  const from = position.from && positions.get(position.from.id);
  const to = position.to && positions.get(position.to.id);
  if (!from || !to) return null;
  const f = Math.max(0, Math.min(1, Number(position.fraction) || 0));
  return { x: from.x + (to.x - from.x) * f, y: from.y + (to.y - from.y) * f };
}

// Words for the journey bar. `names` = { ambulanceBase, pickup, hospital } (display names).
export function journeyText(emergency, trip, names) {
  const none = { label: 'No ambulance dispatched yet', where: 'Assign an ambulance to see its journey on the diagram.', going: '', percent: 0, active: false, stage: 0 };
  if (!emergency || emergency.status === 'Pending' || !trip || !trip.phase) return none;
  const phase = trip.phase;
  const label = PHASE_LABEL[phase] || phase;
  const ambulance = emergency.assignedAmbulanceId || 'Ambulance';
  const p = trip.position || {};
  let where;
  if (p.atLocation) where = `${ambulance} is at ${p.atLocation.name}`;
  else if (p.from && p.to) where = `${ambulance} is between ${p.from.name} and ${p.to.name} (${Math.round((p.fraction || 0) * 100)}% of this road)`;
  else where = ambulance;
  const going = phase === 'ToIncident' || phase === 'NotStarted' ? `Going to the emergency at ${names.pickup}`
    : phase === 'AtIncident' ? `Loading the patient at ${names.pickup}, then going to ${names.hospital || 'the hospital'}`
    : phase === 'ToHospital' ? `Going to ${names.hospital || 'the hospital'}`
    : `Delivered to ${names.hospital || 'the hospital'}`;
  const left = Number(trip.remainingMinutes) > 0 && phase !== 'Completed' ? ` · about ${Number(Number(trip.remainingMinutes).toFixed(1))} min left (simulated)` : '';
  const stage = phase === 'NotStarted' ? 0 : phase === 'ToIncident' ? 1 : phase === 'AtIncident' ? 1.5 : phase === 'ToHospital' ? 2 : 3;
  return { label, where, going: going + left, percent: Math.max(0, Math.min(100, Number(trip.percent) || 0)), active: phase !== 'Completed', stage };
}

// "Simulation running 10x" / "Simulation paused" for the chip next to the controls.
export function clockText(sim) {
  if (!sim) return '';
  return sim.paused ? 'Simulation paused' : `Simulation running · ${sim.timeScale}× speed`;
}
