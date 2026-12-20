// ui.js - small DOM helpers shared by all pages.
// SAFETY RULE: text coming from the API is ONLY ever inserted with textContent / text nodes,
// never as HTML, so a description such as "<img onerror=...>" is displayed as plain text.
import { icon } from './icons.js';

// h('div', {class: 'card', onClick: fn}, 'text', childNode, [more children])
export function h(tag, props, ...children) {
  const element = document.createElement(tag);
  for (const [key, value] of Object.entries(props || {})) {
    if (value === undefined || value === null || value === false) continue;
    if (key === 'class') element.className = value;
    else if (key === 'text') element.textContent = value;
    else if (key === 'dataset') Object.assign(element.dataset, value);
    else if (key.startsWith('on') && typeof value === 'function') element.addEventListener(key.slice(2).toLowerCase(), value);
    else if (value === true) element.setAttribute(key, '');
    else element.setAttribute(key, String(value));
  }
  append(element, children);
  return element;
}

export function append(parent, children) {
  for (const child of children.flat(Infinity)) {
    if (child === null || child === undefined || child === false) continue;
    parent.append(child instanceof Node ? child : document.createTextNode(String(child)));
  }
  return parent;
}

export function clear(node) { while (node.firstChild) node.removeChild(node.firstChild); return node; }
export function replaceChildren(node, ...children) { clear(node); append(node, children); return node; }

// ---------- formatting ----------
export function formatKm(km) { return km === null || km === undefined ? '—' : `${Number(Number(km).toFixed(2))} km`; }
export function formatMinutes(min) { return min === null || min === undefined ? '—' : `${Number(Number(min).toFixed(1))} min`; }
export function statusClass(status) { return 's-' + String(status).toLowerCase().replace(/[^a-z]/g, ''); }
export function priorityClass(priority) { return 'p-' + String(priority).toLowerCase(); }

export function statusBadge(status) {
  return h('span', { class: `badge ${statusClass(status)}`, dataset: { status } }, h('span', { class: 'dot' }), status);
}
export function priorityBadge(priority) {
  return h('span', { class: `badge ${priorityClass(priority)}`, dataset: { priority } }, icon('flag'), priority);
}
export function ambulanceBadge(status) {
  return h('span', { class: `badge ${statusClass(status)}`, dataset: { status } }, h('span', { class: 'dot' }), status);
}

// ---------- states ----------
export function skeleton(lines = 3, height = 16) {
  const box = h('div', { class: 'stack-sm', 'aria-busy': 'true', 'aria-label': 'Loading' });
  for (let i = 0; i < lines; i++) box.append(h('div', { class: 'skeleton', style: `height:${height}px;width:${100 - (i % 3) * 14}%` }));
  return box;
}

export function emptyState(iconName, title, text, action) {
  return h('div', { class: 'empty', role: 'status' }, icon(iconName), h('h3', null, title), text ? h('p', null, text) : null, action || null);
}

export function errorState(message, onRetry) {
  return h('div', { class: 'empty', role: 'alert' }, icon('alert'), h('h3', null, 'Something went wrong'), h('p', null, message),
    onRetry ? h('button', { class: 'btn btn-sm', type: 'button', onClick: onRetry }, icon('refresh'), 'Try again') : null);
}

export function banner(kind, title, text, actions) {
  const iconName = { warn: 'alert', error: 'alert', info: 'info', ok: 'checkCircle' }[kind] || 'info';
  return h('div', { class: `banner ${kind}`, role: kind === 'error' ? 'alert' : 'status' }, icon(iconName),
    h('div', null, h('strong', null, title), text ? h('span', null, text) : null),
    actions ? h('div', { class: 'banner-actions' }, actions) : null);
}

// ---------- toasts ----------
export function toast(kind, title, message) {
  const region = document.getElementById('toasts');
  while (region.children.length >= 4) region.firstChild.remove();
  const iconName = { success: 'checkCircle', error: 'alert', warning: 'alert', info: 'info' }[kind] || 'info';
  const close = h('button', { type: 'button', 'aria-label': 'Dismiss notification' }, icon('x'));
  const item = h('div', { class: `toast ${kind}`, role: kind === 'error' ? 'alert' : 'status' },
    icon(iconName, 't lg'), h('div', null, h('strong', null, title), message ? h('span', null, message) : null), close);
  const remove = () => item.remove();
  close.addEventListener('click', remove);
  region.append(item);
  setTimeout(remove, kind === 'error' ? 9000 : 5000);
  return item;
}

// ---------- dialogs ----------
function dialogElement() { return document.getElementById('dialog'); }

// Opens the shared <dialog>. Returns a promise that resolves with the returnValue when it closes.
// Opening a dialog while another one is open replaces it. The browser fires the OLD dialog's
// "close" event later, after the new one is already open, so each session must ignore events
// that belong to the dialog it replaced.
let dialogSession = 0;
function showDialog(className, content) {
  const dialog = dialogElement();
  const mySession = ++dialogSession;
  if (dialog.open) dialog.close('cancel');
  dialog.className = `dialog ${className || ''}`.trim();
  replaceChildren(dialog, content);
  return new Promise((resolve) => {
    const onClose = () => {
      if (mySession !== dialogSession) { dialog.removeEventListener('close', onClose); resolve('cancel'); return; }  // replaced by a newer dialog
      if (dialog.open) return;                                                                                       // stale event of the replaced dialog
      dialog.removeEventListener('close', onClose);
      resolve(dialog.returnValue);
    };
    dialog.addEventListener('close', onClose);
    dialog.returnValue = '';
    dialog.showModal();
  });
}

export function closeDialog(value = 'cancel') { const dialog = dialogElement(); if (dialog.open) dialog.close(value); }

// confirmDialog({title, message, details: [[label, value]], confirmLabel, tone}) -> Promise<boolean>
export function confirmDialog({ title, message, details = [], confirmLabel = 'Confirm', cancelLabel = 'Cancel', tone = 'primary' }) {
  const form = h('form', { method: 'dialog' },
    h('div', { class: 'dlg-head' }, icon(tone === 'danger' ? 'alert' : 'shield', 'lg'), h('h2', null, title)),
    h('div', { class: 'dlg-body' },
      message ? h('p', null, message) : null,
      details.length ? h('div', { class: 'dlg-details' }, details.map(([label, value]) => h('div', null, h('span', null, label), h('strong', null, value)))) : null),
    h('div', { class: 'dlg-foot' },
      h('button', { class: 'btn btn-ghost', value: 'cancel', type: 'submit', 'data-testid': 'dialog-cancel' }, cancelLabel),
      h('button', { class: `btn ${tone === 'danger' ? 'btn-danger' : 'btn-primary'}`, value: 'confirm', type: 'submit', 'data-testid': 'dialog-confirm' }, confirmLabel)));
  return showDialog('', form).then((value) => value === 'confirm');
}

// Detail drawer (a wider dialog). `body` is a Node; returns a promise that resolves when it closes.
export function openPanel(title, body) {
  const form = h('form', { method: 'dialog' },
    h('div', { class: 'dlg-head' }, h('h2', null, title), h('button', { class: 'icon-btn', style: 'margin-left:auto', value: 'close', 'aria-label': 'Close', type: 'submit' }, icon('x'))),
    h('div', { class: 'dlg-body' }, body));
  return showDialog('drawer', form);
}

// ---------- duplicate-submission guard ----------
// Runs fn once; while it runs the button is disabled and shows a spinner, and extra clicks are ignored.
export async function runOnce(button, fn) {
  if (!button || button.dataset.busy === '1') return undefined;
  button.dataset.busy = '1';
  button.disabled = true;
  button.classList.add('is-busy');
  try { return await fn(); }
  finally { delete button.dataset.busy; button.disabled = false; button.classList.remove('is-busy'); }
}

export function routeSteps(route, nameOf) {
  // Show the named places only; the many unnamed road junctions in between are counted, not listed.
  const wrap = h('div', { class: 'route-steps' });
  const isJunction = (stop) => /^osm:/i.test(stop.id || '') || /road junction/i.test(stop.name || '');
  let skipped = 0, first = true;
  (route || []).forEach((stop) => {
    if (isJunction(stop)) { skipped += 1; return; }
    if (!first) wrap.append(h('span', { class: 'sep' }, '›'));
    wrap.append(h('span', { class: 'chip', title: stop.name || stop.id }, nameOf ? nameOf(stop) : (stop.name || stop.id)));
    first = false; skipped = 0;
  });
  return wrap;
}

// Dangerous actions: the confirm button stays disabled until the user types `phrase`.
export function typedConfirmDialog({ title, message, phrase, confirmLabel = 'Confirm' }) {
  const input = h('input', { class: 'input', type: 'text', autocomplete: 'off', 'aria-label': `Type ${phrase} to confirm`, 'data-testid': 'typed-confirm-input' });
  const confirm = h('button', { class: 'btn btn-danger', value: 'confirm', type: 'submit', disabled: true, 'data-testid': 'dialog-confirm' }, confirmLabel);
  input.addEventListener('input', () => { confirm.disabled = input.value.trim() !== phrase; });
  const form = h('form', { method: 'dialog' },
    h('div', { class: 'dlg-head' }, icon('alert', 'lg'), h('h2', null, title)),
    h('div', { class: 'dlg-body' }, h('p', null, message), h('div', { class: 'field' }, h('label', null, `Type ${phrase} to continue`), input)),
    h('div', { class: 'dlg-foot' }, h('button', { class: 'btn btn-ghost', value: 'cancel', type: 'submit', 'data-testid': 'dialog-cancel' }, 'Cancel'), confirm));
  return showDialog('', form).then((value) => value === 'confirm');
}
