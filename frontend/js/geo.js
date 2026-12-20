// geo.js - coordinate and display rules for the geographic dispatch map.
// A coordinate can be drawn even when it is not field-verified; callers must
// keep the unverified status visible rather than hiding a useful review point.
export function isMappable(location) {
  return !!location &&
    typeof location.latitude === 'number' && Number.isFinite(location.latitude) &&
    typeof location.longitude === 'number' && Number.isFinite(location.longitude) &&
    location.latitude >= -90 && location.latitude <= 90 &&
    location.longitude >= -180 && location.longitude <= 180;
}

export function isVerified(location) { return isMappable(location) && location.verified === true; }

export function splitLocations(locations) {
  const mappable = [];
  const unmapped = [];
  for (const location of locations || []) (isMappable(location) ? mappable : unmapped).push(location);
  return { mappable, unmapped };
}

// Kept for legacy callers. Geographic routing itself uses complete coordinate
// arrays returned by the C++ backend, including the intermediate OSM junctions.
export function routeDrawable(locationIds, byId) {
  return Array.isArray(locationIds) && locationIds.length > 0 && locationIds.every((id) => isMappable(byId.get(id)));
}

export function groupAmbulancesByBase(ambulances) {
  const groups = new Map();
  for (const ambulance of ambulances || []) {
    if (!groups.has(ambulance.baseLocationId)) groups.set(ambulance.baseLocationId, { available: [], busy: [] });
    groups.get(ambulance.baseLocationId)[ambulance.status === 'Available' ? 'available' : 'busy'].push(ambulance);
  }
  return groups;
}

export function emergencyPins(emergencies) { return (emergencies || []).filter((e) => e.status !== 'Completed'); }

export const ROUTE_STYLES = {
  preview: { color: '#f5b84b', dash: '9 8', name: 'Recommended route (preview)' },
  ambulance: { color: '#22d3ee', dash: null, name: 'Ambulance route to the incident' },
  hospital: { color: '#34d399', dash: null, name: 'Route to the hospital' }
};
export const LOCATION_COLORS = { Hospital: '#16a085', AmbulanceBase: '#3b82f6', Landmark: '#8b5cf6', PickupArea: '#ef4444', Junction: '#64748b' };
export const NON_PICKUP_TYPES = ['Hospital', 'AmbulanceBase'];
export function pickupLocations(locations) { return (locations || []).filter((l) => !NON_PICKUP_TYPES.includes(l.type)); }
export function locationColor(type) { return LOCATION_COLORS[type] || '#64748b'; }
export function typeLabel(type) { return String(type || 'Location').replace(/([a-z])([A-Z])/g, '$1 $2').replace(/^(.)(.*)$/, (m, a, b) => a + b.toLowerCase()); }
