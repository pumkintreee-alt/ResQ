// app.js - application shell: navigation, routing, connection status, global banners.
import { store } from './store.js';
import { h, clear, banner, runOnce, toast } from './ui.js';
import { icon } from './icons.js';
import dashboard from './pages/dashboard.js';
import dispatch from './pages/dispatch.js';
import newEmergency from './pages/newEmergency.js';
import records from './pages/records.js';
import fleet from './pages/fleet.js';
import hospitals from './pages/hospitals.js';
import about from './pages/about.js';

const ROUTES = [
  { path: 'dashboard', label: 'Dashboard', icon: 'dashboard', page: dashboard },
  { path: 'dispatch', label: 'Live Dispatch', icon: 'dispatch', page: dispatch, badge: true },
  { path: 'new', label: 'New Emergency', icon: 'plus', page: newEmergency },
  { path: 'records', label: 'Emergency Records', icon: 'records', page: records },
  { path: 'fleet', label: 'Ambulance Fleet', icon: 'ambulance', page: fleet },
  { path: 'hospitals', label: 'Hospitals', icon: 'hospital', page: hospitals },
  { path: 'about', label: 'Settings / About', icon: 'settings', page: about }
];

const els = {
  nav: document.getElementById('nav'),
  main: document.getElementById('main'),
  title: document.getElementById('page-title'),
  banners: document.getElementById('banners'),
  sidebar: document.getElementById('sidebar'),
  scrim: document.getElementById('scrim'),
  menuBtn: document.getElementById('menu-btn'),
  refreshBtn: document.getElementById('refresh-btn'),
  updated: document.getElementById('updated'),
  conn: document.getElementById('sidebar-conn')
};

let cleanup = null;
let currentPath = null;

// ---------- routing ----------
function parseHash() {
  const raw = location.hash.replace(/^#\/?/, '');
  const [path, query = ''] = raw.split('?');
  const route = ROUTES.find((r) => r.path === path) || ROUTES[0];
  return { route, params: new URLSearchParams(query) };
}

export function navigate(path, params) {
  const query = params && [...Object.entries(params)].filter(([, v]) => v !== undefined && v !== null && v !== '').length
    ? '?' + new URLSearchParams(Object.fromEntries(Object.entries(params).filter(([, v]) => v !== undefined && v !== null && v !== ''))).toString() : '';
  location.hash = `#/${path}${query}`;
}

function mount() {
  const { route, params } = parseHash();
  const changed = route.path !== currentPath;
  if (cleanup) { try { cleanup(); } catch (e) { console.error(e); } cleanup = null; }
  clear(els.main);
  currentPath = route.path;
  els.title.textContent = route.page.title;
  document.title = `${route.page.title} · ResQ`;
  for (const link of els.nav.querySelectorAll('a')) {
    if (link.dataset.path === route.path) link.setAttribute('aria-current', 'page'); else link.removeAttribute('aria-current');
  }
  closeMenu();
  els.main.style.animation = 'none'; void els.main.offsetWidth; els.main.style.animation = '';
  cleanup = route.page.mount(els.main, { store, navigate, params }) || null;
  if (changed) els.main.focus({ preventScroll: true });
  window.scrollTo({ top: 0 });
}

// ---------- navigation ----------
function buildNav() {
  for (const route of ROUTES) {
    const link = h('a', { href: `#/${route.path}`, 'data-path': route.path, 'data-testid': `nav-${route.path}` }, icon(route.icon, 'lg'), h('span', { class: 'label' }, route.label),
      route.badge ? h('span', { class: 'nav-badge', hidden: true, 'data-testid': 'nav-pending-badge', 'aria-label': 'waiting emergencies' }) : null);
    els.nav.append(link);
  }
  els.menuBtn.append(icon('menu', 'lg'));
  els.refreshBtn.querySelector('.btn-icon').replaceWith(icon('refresh'));
}

function openMenu() { els.sidebar.classList.add('open'); els.scrim.hidden = false; els.menuBtn.setAttribute('aria-expanded', 'true'); }
function closeMenu() { els.sidebar.classList.remove('open'); els.scrim.hidden = true; els.menuBtn.setAttribute('aria-expanded', 'false'); }

// ---------- global status ----------
function renderStatus(state) {
  els.conn.dataset.state = state.connection;
  els.conn.querySelector('.conn-text').textContent = { online: 'Connected to C++ server', offline: 'Server offline', connecting: 'Connecting…' }[state.connection];
  els.updated.textContent = state.lastUpdated ? `Updated ${new Date(state.lastUpdated).toLocaleTimeString()}` : '';

  const pending = state.dashboard?.counts?.pending ?? 0;
  const badge = els.nav.querySelector('[data-testid="nav-pending-badge"]');
  if (badge) { badge.textContent = String(pending); badge.hidden = pending === 0; }

  clear(els.banners);
  if (state.connection === 'offline') {
    els.banners.append(banner('error', 'Cannot reach the ResQ server', state.dashboard ? 'Showing the last data received. It will refresh automatically when the server is back.' : 'Start resq_server and refresh this page.',
      h('button', { class: 'btn btn-sm', type: 'button', onClick: (e) => runOnce(e.currentTarget, () => store.refresh({ includeStatic: true })) }, 'Retry now')));
  } else if (state.lastError) {
    els.banners.append(banner('warn', 'The server reported a problem', state.lastError.message));
  }
  
}

// ---------- start ----------
buildNav();
store.subscribe(renderStatus);
renderStatus(store.state);

els.menuBtn.addEventListener('click', () => (els.sidebar.classList.contains('open') ? closeMenu() : openMenu()));
els.scrim.addEventListener('click', closeMenu);
document.addEventListener('keydown', (e) => { if (e.key === 'Escape') closeMenu(); });
els.refreshBtn.addEventListener('click', () => runOnce(els.refreshBtn, async () => {
  await store.refresh({ includeStatic: true });
  if (store.state.lastError) toast('error', 'Refresh failed', store.state.lastError.message); else toast('success', 'Data refreshed', 'Latest data received from the C++ server.');
}));
document.addEventListener('visibilitychange', () => { if (!document.hidden) store.refresh(); });
window.addEventListener('hashchange', mount);

mount();
store.refresh({ includeStatic: true }).then(() => store.startPolling());
