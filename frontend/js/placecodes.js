// placecodes.js - short map codes for the ResQ places (the full names are listed beside the map).
// Hospitals H1, H2 ...; ambulance bases BA, BB ...; pickup areas use the initials of their name.
const SKIP = new Set(['of', 'and', 'the', 'near']);

function initials(name) {
  const words = String(name || '').replace(/\(.*?\)/g, ' ').split(/[^A-Za-z]+/).filter((w) => w.length > 1 && !SKIP.has(w.toLowerCase()));
  return words.map((w) => w[0].toUpperCase()).join('').slice(0, 4) || '?';
}

export function placeCodes(locations) {
  const list = Array.isArray(locations) ? locations : [];
  const codes = new Map(), used = new Set();
  let hospitals = 0, bases = 0;
  const sorted = [...list].sort((a, b) => String(a.id).localeCompare(String(b.id)));
  for (const place of sorted) {
    let code;
    if (place.type === 'Hospital') code = `H${++hospitals}`;
    else if (place.type === 'AmbulanceBase') { const m = /base\s+([A-Za-z])\b/i.exec(place.name || ''); bases += 1; code = `B${m ? m[1].toUpperCase() : bases}`; }
    else code = initials(place.name);
    let unique = code, n = 2;
    while (used.has(unique)) unique = `${code}${n++}`;
    used.add(unique);
    codes.set(place.id, unique);
  }
  return codes;
}
