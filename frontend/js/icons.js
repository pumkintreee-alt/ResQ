// icons.js - a small set of original line icons (24x24, stroke based). No external assets.
const SVG_NS = 'http://www.w3.org/2000/svg';
const circle = (cx, cy, r) => `M${cx - r} ${cy}a${r} ${r} 0 1 0 ${2 * r} 0a${r} ${r} 0 1 0 ${-2 * r} 0`;

const PATHS = {
  dashboard: ['M4 4h7v7H4z', 'M13 4h7v7h-7z', 'M4 13h7v7H4z', 'M13 13h7v7h-7z'],
  dispatch: [circle(12, 12, 2), circle(12, 12, 6.5), 'M12 2.5v3', 'M12 18.5v3', 'M2.5 12h3', 'M18.5 12h3'],
  plus: [circle(12, 12, 9), 'M12 8v8', 'M8 12h8'],
  records: ['M9 4h6a1 1 0 0 1 1 1v1H8V5a1 1 0 0 1 1-1z', 'M8 6H6a1 1 0 0 0-1 1v13a1 1 0 0 0 1 1h12a1 1 0 0 0 1-1V7a1 1 0 0 0-1-1h-2', 'M9 12h6', 'M9 16h4'],
  ambulance: ['M2.5 16V6.5h10.5V16', 'M13 9.5h4.2l3.3 3.3V16H13', circle(7, 17.5, 1.8), circle(17, 17.5, 1.8), 'M7.7 9.2v4', 'M5.7 11.2h4'],
  hospital: ['M4 21V5.5A1.5 1.5 0 0 1 5.5 4h13A1.5 1.5 0 0 1 20 5.5V21', 'M2 21h20', 'M12 8v6', 'M9 11h6', 'M10 21v-4h4v4'],
  settings: ['M4 7h9', 'M17 7h3', circle(15, 7, 2), 'M4 17h3', 'M11 17h9', circle(9, 17, 2)],
  refresh: ['M20 11a8 8 0 1 0-2.4 5.7', 'M20 4.5V11h-6.5'],
  menu: ['M4 7h16', 'M4 12h16', 'M4 17h16'],
  check: ['M5 12.5l4.5 4.5L19 7.5'],
  checkCircle: [circle(12, 12, 9), 'M8 12.5l3 3 5-6'],
  x: ['M6 6l12 12', 'M18 6L6 18'],
  alert: ['M12 3.5l9.5 16.5h-19z', 'M12 10v4.5', 'M12 17.5h.01'],
  info: [circle(12, 12, 9), 'M12 11v5', 'M12 7.8h.01'],
  pin: ['M12 21s7-6.2 7-11a7 7 0 1 0-14 0c0 4.8 7 11 7 11z', circle(12, 10, 2.4)],
  clock: [circle(12, 12, 9), 'M12 7v5l3 2'],
  route: [circle(6, 18, 2), circle(18, 6, 2), 'M8 18h5a4 4 0 0 0 0-8h-2a4 4 0 0 1 0-4h5'],
  flag: ['M5 21V4', 'M5 4h12l-2 4 2 4H5'],
  network: [circle(6, 7, 2), circle(18, 6, 2), circle(12, 18, 2), 'M7.7 8.2l3 8', 'M16.5 7.7l-3.5 8.6', 'M8 7h8'],
  map: ['M9 4L3 6v14l6-2 6 2 6-2V4l-6 2z', 'M9 4v14', 'M15 6v14'],
  play: ['M8 5.5l11 6.5-11 6.5z'],
  pause: ['M7 5h3.5v14H7z', 'M13.5 5H17v14h-3.5z'],
  list: ['M9 6h11', 'M9 12h11', 'M9 18h11', 'M4.5 6h.01', 'M4.5 12h.01', 'M4.5 18h.01'],
  trash: ['M4 7h16', 'M9 7V4h6v3', 'M6.5 7l1 13h9l1-13', 'M10 11v6', 'M14 11v6'],
  search: [circle(11, 11, 6.5), 'M16 16l4.5 4.5'],
  external: ['M14 4h6v6', 'M20 4l-9 9', 'M18 14v5a1 1 0 0 1-1 1H5a1 1 0 0 1-1-1V7a1 1 0 0 1 1-1h5'],
  shield: ['M12 3l8 3v6c0 4.5-3.2 7.6-8 9-4.8-1.4-8-4.5-8-9V6z', 'M9 12l2.2 2.2L15.5 10']
};

export function iconNames() { return Object.keys(PATHS); }

export function icon(name, className = '') {
  const svg = document.createElementNS(SVG_NS, 'svg');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('aria-hidden', 'true');
  svg.setAttribute('focusable', 'false');
  svg.setAttribute('class', ('icon ' + className).trim());
  for (const d of PATHS[name] || PATHS.info) {
    const path = document.createElementNS(SVG_NS, 'path');
    path.setAttribute('d', d);
    svg.appendChild(path);
  }
  return svg;
}
