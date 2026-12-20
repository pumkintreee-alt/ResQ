// validate.js - form validation (pure functions, no DOM). The server validates again;
// this only gives instant feedback and avoids pointless requests.

export const PRIORITIES = ['High', 'Medium', 'Low'];
export const EMERGENCY_TYPES = ['General', 'Cardiac', 'Respiratory'];

// values: {locationId, description, priority, emergencyType}
// rules:  {locationIds: string[] | undefined, maxLength: number | undefined}
export function validateEmergencyForm(values, rules = {}) {
  const errors = {};

  const locationId = String(values.locationId || '').trim();
  if (!locationId) {
    errors.locationId = 'Choose where the emergency is.';
  } else if (Array.isArray(rules.locationIds) && !rules.locationIds.includes(locationId)) {
    errors.locationId = 'This location is not part of the project map.';
  }

  const description = String(values.description || '').trim();
  if (!description) {
    errors.description = 'Write a short description of the emergency.';
  } else if (rules.maxLength && description.length > rules.maxLength) {
    errors.description = `Use at most ${rules.maxLength} characters (currently ${description.length}).`;
  }

  if (!PRIORITIES.includes(values.priority)) {
    errors.priority = 'Select a priority level.';
  }

  const allowedTypes = Array.isArray(rules.emergencyTypes) ? rules.emergencyTypes : EMERGENCY_TYPES;
  if (!allowedTypes.includes(values.emergencyType)) {
    errors.emergencyType = 'Select an emergency type.';
  }

  return {
    valid: Object.keys(errors).length === 0,
    errors,
    clean: { locationId, description, priority: values.priority, emergencyType: values.emergencyType }
  };
}
