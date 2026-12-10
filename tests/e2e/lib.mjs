// Tiny end-to-end test harness: starts the REAL resq_server binary and drives the UI in a browser.
// Needs Node 18+, Playwright (+ a Chromium build) and a built resq_server.
//   RESQ_SERVER_BIN   path to resq_server           (required)
//   PLAYWRIGHT_DIR    folder that contains node_modules/playwright (default: current folder)
//   RESQ_SHOTS        folder for screenshots         (optional)
import { spawn } from 'node:child_process';
import { createRequire } from 'node:module';
import { mkdirSync, rmSync } from 'node:fs';
import path from 'node:path';

const require = createRequire((process.env.PLAYWRIGHT_DIR || process.cwd()) + '/');
export const { chromium } = require('playwright');

export const root = path.resolve(new URL('../..', import.meta.url).pathname);
const BIN = process.env.RESQ_SERVER_BIN;
const SHOTS = process.env.RESQ_SHOTS;
if (SHOTS) mkdirSync(SHOTS, { recursive: true });

export async function startServer({ port = 18090, dataDir = path.join(root, 'data'), stateDir = '/tmp/resq_e2e_state' } = {}) {
  if (!BIN) throw new Error('Set RESQ_SERVER_BIN to the resq_server executable.');
  rmSync(stateDir, { recursive: true, force: true });
  const args = ['--port', String(port), '--data', dataDir, '--state', path.join(stateDir, 'state.json'), '--frontend', path.join(root, 'frontend')];
  let child = null;
  const url = `http://127.0.0.1:${port}`;
  const launch = async () => {
    child = spawn(BIN, args, { cwd: root, stdio: 'ignore' });
    for (let i = 0; i < 60; i++) { try { if ((await fetch(url + '/api/health')).ok) return; } catch (_) { /* not yet */ } await new Promise((r) => setTimeout(r, 100)); }
    throw new Error('server did not start');
  };
  await launch();
  return {
    url,
    stop: async () => { if (child) { child.kill(); await new Promise((r) => setTimeout(r, 150)); child = null; } },
    restart: async () => { if (child) { child.kill(); await new Promise((r) => setTimeout(r, 200)); } await launch(); },
    kill: async () => { if (child) { child.kill(); await new Promise((r) => setTimeout(r, 200)); child = null; } }
  };
}

// Calls the API directly (used to prepare data and to check what the UI shows).
export function apiClient(url) {
  return async (method, p, body) => {
    const res = await fetch(url + p, { method, headers: body ? { 'Content-Type': 'application/json' } : {}, body: body ? JSON.stringify(body) : undefined });
    const text = await res.text();
    return { status: res.status, body: text ? JSON.parse(text) : null };
  };
}

export async function shot(page, name) { if (SHOTS) await page.screenshot({ path: path.join(SHOTS, `${name}.png`), fullPage: false }); }

export async function run(tests, { server, only } = {}) {
  const browser = await chromium.launch();
  const api = apiClient(server.url);
  let passed = 0, failed = 0;
  for (const t of tests) {
    if (only && !t.name.includes(only)) continue;
    await api('POST', '/api/admin/reset', { confirm: true });
    const context = await browser.newContext({ viewport: t.viewport || { width: 1440, height: 900 }, serviceWorkers: 'block' });
    const page = await context.newPage();
    const problems = [];
    page.on('pageerror', (e) => problems.push('pageerror: ' + e.message));
    page.on('console', (m) => { if (m.type() === 'error' && !(t.allowConsole || []).some((s) => m.text().includes(s))) problems.push('console: ' + m.text()); });
    try {
      await t.fn({ page, api, server, context, browser });
      if (problems.length) throw new Error('browser problems: ' + problems.join(' | '));
      passed++; console.log('  PASS', t.name);
    } catch (e) {
      failed++; console.log('  FAIL', t.name, '\n      ', String(e.message).split('\n').slice(0, 6).join('\n       '));
      try { await shot(page, 'FAIL-' + t.name.replace(/\W+/g, '_')); } catch (_) { /* ignore */ }
    }
    await context.close();
  }
  await browser.close();
  console.log(`\n${passed} passed, ${failed} failed`);
  return failed === 0;
}
