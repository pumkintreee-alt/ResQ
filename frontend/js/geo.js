// geo.js - pure rules about what may be drawn where (no DOM, unit-tested).

// A location may appear on the real map ONLY if its coordinates are verified:
// "verified" is true in the dataset AND latitude/longitude are real numbers in range.
export function isMappable(location) {
  return !!location &&
    location.verified === true &&
    typeof location.latitude === 'number' && Number.isFinite(location.latitude) &&
    typeof location.longitude === 'number' && Number.isFinite(location.longitude) &&
    location.latitude >= -90 && location.latitude <= 90 &&
    location.longitude >= -180 && location.longitude <= 180;
}

export function splitLocations(locations) {
  const mappable = [];
  const unmapped = [];
  for (const location of locations || []) (isMappable(location) ? mappable : unmapped).push(location);
  return { mappable, unmapped };
}

// A route can be drawn on the real map only if EVERY location on it has verified coordinates.
export function routeDrawable(locationIds, byId) {
  return Array.isArray(locationIds) && locationIds.length > 0 && locationIds.every((id) => isMappable(byId.get(id)));
}

// baseId -> {available: [ambulance...], busy: [ambulance...]}  (positions are SIMULATED: always the base)
export function groupAmbulancesByBase(ambulances) {
  const groups = new Map();
  for (const ambulance of ambulances || []) {
    if (!groups.has(ambulance.baseLocationId)) groups.set(ambulance.baseLocationId, { available: [], busy: [] });
    groups.get(ambulance.baseLocationId)[ambulance.status === 'Available' ? 'available' : 'busy'].push(ambulance);
  }
  return groups;
}

// Emergencies that should be shown as pins (finished ones are not).
export function emergencyPins(emergencies) {
  return (emergencies || []).filter((e) => e.status !== 'Completed');
}

// How each kind of route is drawn.
export const ROUTE_STYLES = {
  preview:   { color: '#f5b84b', dash: '9 8', name: 'Recommended route (preview)' },
  ambulance: { color: '#22d3ee', dash: null,  name: 'Ambulance route to the incident' },
  hospital:  { color: '#34d399', dash: null,  name: 'Route to the hospital' }
};

export const LOCATION_COLORS = { Hospital: '#16a085', AmbulanceBase: '#3b82f6', Landmark: '#8b5cf6', PickupArea: '#ef4444', Junction: '#64748b' };

// Hospitals are destinations and ambulance bases are starting points: neither can be an emergency pickup.
export const NON_PICKUP_TYPES = ['Hospital', 'AmbulanceBase'];
export function pickupLocations(locations) { return (locations || []).filter((l) => !NON_PICKUP_TYPES.includes(l.type)); }
export function locationColor(type) { return LOCATION_COLORS[type] || '#64748b'; }

// "Hospital" -> "Hospital", "AmbulanceBase" -> "Ambulance base"
export function typeLabel(type) { return String(type || 'Location').replace(/([a-z])([A-Z])/g, '$1 $2').replace(/^(.)(.*)$/, (m, a, b) => a + b.toLowerCase()); }
