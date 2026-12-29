// ui.js: the frame around the pages: navigation, connection state, banners, toasts, dialogs, and
// the STOP button.

const pages = [];
let currentPage = null;

function toast(text, kind, ms) {
  const box = $('#toasts');
  const el = h('div.toast' + (kind ? '.' + kind : ''), { role: kind === 'error' ? 'alert' : 'status', text });
  box.appendChild(el);
  while (box.children.length > 4) box.firstChild.remove();
  el.addEventListener('click', () => el.remove());
  setTimeout(() => el.remove(), ms || (kind === 'error' ? 9000 : 4000));
}

function toastError(e, what) {
  toast((what ? what + ': ' : '') + (e && e.message ? e.message : String(e)), 'error');
}

/*
 * A dialog that does not block the page, unlike confirm(): readings, STOP and its repeats keep
 * working while it is open (the STOP bar stays above it). Resolves with the value of the button
 * pressed, or null (Escape, or a tap outside).
 */
function dialog(title, body, buttons) {
  return new Promise((resolve) => {
    let back = null;
    const before = document.activeElement;
    const onKey = (e) => {
      if (e.key === 'Escape') close(null);
      if (e.key !== 'Tab') return;
      // Tab stays in the dialog, with STOP.
      e.preventDefault();
      const all = [...box.querySelectorAll('button, input, select, summary, a[href]'), $('#stop')];
      all[(all.indexOf(document.activeElement) + (e.shiftKey ? -1 : 1) + all.length) % all.length].focus();
    };
    const close = (v) => {
      if (!back) return;
      back.remove();
      back = null;
      document.removeEventListener('keydown', onKey);
      // Back to where it was; a button that is busy (off) takes it when it is done (busy).
      document.activeElement.blur();
      if (before) before.focus({ preventScroll: true });
      resolve(v);
    };
    const box = h('div.modal', { role: 'dialog', 'aria-modal': 'true', 'aria-label': title },
      h('h2', { text: title }),
      typeof body === 'string' ? h('p', { text: body }) : body,
      h('div.actions', null, buttons.map((b) => h('button' + (b.kind ? '.' + b.kind : ''), { type: 'button', text: b.label, onclick: () => close(b.value) }))));
    back = h('div.modal-back', { onclick: (e) => e.target === back && close(null) }, box);
    $('#modal-root').appendChild(back);
    document.addEventListener('keydown', onKey);
    const last = box.querySelector('.actions button:last-child');
    if (last) last.focus();
  });
}

function confirmDialog(title, body, okLabel, danger) {
  return dialog(title, body, [
    { label: 'Cancel', value: false },
    { label: okLabel || 'OK', value: true, kind: danger ? 'danger' : 'primary' },
  ]).then((v) => v === true);
}

// Runs fn with the button disabled, and shows its error.
async function busy(btn, fn, what) {
  if (btn.dataset.busy) return undefined;
  const had = document.activeElement === btn;
  btn.dataset.busy = '1';
  btn.disabled = true;
  try {
    return await fn();
  } catch (e) {
    toastError(e, what);
    return undefined;
  } finally {
    delete btn.dataset.busy;
    btn.disabled = false;
    if (had && document.activeElement === document.body) btn.focus({ preventScroll: true });
  }
}

// ---- choosing a file ----

/*
 * A box to drop a file on, or to tap for the browser's own picker: { el, input, show(), clear(),
 * refuse() }. The input holds the file either way, over the whole box but unseen, so that the keyboard
 * and screen readers have it. picked: called after each choice; nothing else happens to the file here.
 * With a file the box is a solid one ("has": a button after it shows only then, style.css).
 */
function dropBox(label, attrs, picked) {
  const text = h('span.drop-in');
  const input = h('input', Object.assign({ type: 'file', 'aria-label': label }, attrs));
  const box = {
    input,
    el: h('label.drop', null, input, text),
    // why: a refusal, which stays in the box until the next choice; name: of a file it holds no more.
    show(why, name) {
      const f = input.files[0];
      box.el.classList.toggle('has', !!f);
      clear(text, f || name ? h('b', { text: f ? f.name : name }) : null,
        f ? h('span.small', null, fmtBytes(f.size) + ' ', h('u', { text: 'change' })) : null,
        why ? h('span.small.danger-text', { role: 'alert', text: why }) : null,
        f ? null : [h('span.fine', { text: 'Drop a file here or click to choose' }), h('span.coarse', { text: 'Tap to choose a file' })]);
    },
    clear() {
      input.value = '';
      box.show();
    },
    // The file is put down, and the box says why: a notice would go while the wrong file stayed.
    refuse(why, name) {
      input.value = '';
      box.show(why, name);
    },
  };
  const chosen = () => {
    box.show();
    if (picked) picked();
  };
  input.addEventListener('change', chosen);
  box.el.take = (files) => {
    if (files.length > 1) return box.show('Only one file at a time. None was taken.');
    if (!files.length) return undefined;
    input.files = files;
    return chosen();
  };
  box.show();
  return box;
}

// Files dragged over the page, all of it: dropped beside a box, the browser would open the file in
// place of the page, and STOP would be gone. A box that is off (locked, not connected) takes none.
function bindDrop() {
  let over = null;
  const mark = (el) => {
    if (over) over.classList.remove('over');
    over = el;
    if (over) over.classList.add('over');
  };
  const on = (e) => {
    if (!e.dataTransfer || [...e.dataTransfer.types].indexOf('Files') < 0) return;
    e.preventDefault();
    const at = e.target.closest ? e.target.closest('.drop') : null;
    const el = at && !at.querySelector('input').matches(':disabled') ? at : null;
    e.dataTransfer.dropEffect = el ? 'copy' : 'none';
    mark(e.type === 'drop' ? null : el);
    if (e.type === 'drop' && el) el.take(e.dataTransfer.files);
  };
  for (const t of ['dragenter', 'dragover', 'drop']) window.addEventListener(t, on);
  // Out of the window, or given up.
  window.addEventListener('dragleave', (e) => e.relatedTarget || mark(null));
}

// ---- pages and navigation ----

function buildPages() {
  for (const p of pages) {
    p.fs = h('fieldset');
    p.free = h('div');
    p.section = h('section.page', { id: 'p-' + p.id, hidden: true, 'aria-label': p.title }, p.fs, p.free);
    // A page that is off as a whole while locked says so once, at its top.
    if (p.lockable) p.fs.appendChild(lockHint());
    $('#main').appendChild(p.section);
    p.build(p.fs, p.free);
    $('#nav').appendChild(h('a', { href: '#' + p.id, 'data-page': p.id, 'aria-label': p.title }, icon(p.icon),
      h('span.t-long', { text: p.title, 'aria-hidden': 'true' }), p.short ? h('span.t-short', { text: p.short, 'aria-hidden': 'true' }) : null));
  }
  window.addEventListener('hashchange', route);
  route();
  setLayout();
  for (const q of [layoutQuery, shortQuery]) {
    if (q.addEventListener) q.addEventListener('change', setLayout);
    else q.addListener(setLayout); // iOS Safari before 14
  }
  // The real heights of the top bar (it grows with a phone's notch) and of the dock (with the
  // save bar), for what sticks under the one and the room kept above the other.
  const top = $('.top');
  const dock = $('.bottom');
  const root = document.documentElement.style;
  const measure = () => {
    root.setProperty('--top-real', top.offsetHeight + 'px');
    root.setProperty('--dock-real', dock.offsetHeight + 'px');
    fitBrand();
  };
  measure();
  window.addEventListener('resize', measure);
  if (window.ResizeObserver) {
    const ro = new ResizeObserver(measure);
    ro.observe(top);
    ro.observe(dock);
  }
}

// A small figure on a page's tab (the number of plugins loaded); on: a plugin has the motor.
// label: what the tab then says to a screen reader, and on hover.
function tabBadge(id, text, on, label) {
  const a = $('#nav a[data-page="' + id + '"]');
  if (!a) return;
  a.title = label;
  a.setAttribute('aria-label', label);
  let b = a.querySelector('.tbadge');
  // After the icon: the labels' rules (style.css) count on the label being the last child.
  if (!b) b = a.insertBefore(h('span.tbadge', { 'aria-hidden': 'true' }), a.children[1] || null);
  b.hidden = text === '';
  setText(b, text);
  b.dataset.on = String(!!on);
}

// From 900 px wide, or on a phone held sideways, the tabs go into a rail on the left (style.css,
// "Layout"). STOP stays docked at the bottom, centred, except on a phone held sideways (600 px
// high or less), where it goes into the top bar to keep the height for the page. STOP is moved,
// not copied: one button, one handler.
const layoutQuery = window.matchMedia('(min-width: 900px), (max-height: 600px) and (orientation: landscape)');
const shortQuery = window.matchMedia('(max-height: 600px) and (orientation: landscape)');
function setLayout() {
  const rail = layoutQuery.matches;
  const stopTop = rail && shortQuery.matches;
  const de = document.documentElement;
  de.dataset.layout = rail ? 'rail' : 'dock';
  de.dataset.stop = stopTop ? 'top' : 'dock';
  const stop = $('#stop');
  if (stopTop) $('.top').appendChild(stop);
  else $('.bottom').insertBefore(stop, $('#nav'));
}

// The whole name when it fits beside the pills, "EOM" when not.
// ---- theme ----

// Auto (the system's light or dark setting, live), Light or Dark: one button in the top bar steps
// through them. Kept in this browser only (localStorage eom.theme); the head of index.html
// applies a kept choice before the first paint, so the page never flashes the other theme.
const THEMES = ['auto', 'light', 'dark'];
const THEME_TEXT = { auto: 'Auto (follows the system)', light: 'Light', dark: 'Dark' };
const THEME_ICON = { auto: 'auto', light: 'sun', dark: 'moon' };

function setTheme(t, keep) {
  if (THEMES.indexOf(t) < 0) t = 'auto';
  if (keep) store_put('theme', t);
  const root = document.documentElement;
  if (t === 'auto') root.removeAttribute('data-theme');
  else root.setAttribute('data-theme', t);
  // The browser's bar: the first meta is for dark, the second for a system set to light.
  const m = document.querySelectorAll('meta[name="theme-color"]');
  if (m.length === 2) {
    m[0].content = t === 'light' ? '#ffffff' : '#101112';
    m[1].content = t === 'dark' ? '#101112' : '#ffffff';
  }
  const b = $('#theme-btn');
  const next = THEMES[(THEMES.indexOf(t) + 1) % THEMES.length];
  const label = 'Theme: ' + THEME_TEXT[t] + '. Tap for ' + THEME_TEXT[next].split(' ')[0] + '.';
  b.dataset.theme = t;
  b.title = label;
  b.setAttribute('aria-label', label);
  clear(b, icon(THEME_ICON[t]));
  repaintCharts();
}

// The charts are canvases with their colours read at drawing: drawn again on a change of theme.
function repaintCharts() {
  for (const c of document.querySelectorAll('canvas.lanes')) if (c.repaint) c.repaint();
}

function bindTheme() {
  const b = $('#theme-btn');
  setTheme(store_get('theme', 'auto'), false);
  b.addEventListener('click', () => setTheme(THEMES[(THEMES.indexOf(b.dataset.theme) + 1) % THEMES.length], true));
  const q = window.matchMedia('(prefers-color-scheme: light)');
  if (q.addEventListener) q.addEventListener('change', repaintCharts);
  else q.addListener(repaintCharts); // iOS Safari before 14
}

function fitBrand() {
  const b = $('.brand');
  b.classList.remove('short');
  if (b.scrollWidth > b.clientWidth + 1) b.classList.add('short');
}

function route() {
  const id = location.hash.slice(1);
  const p = pages.find((q) => q.id === id) || pages[0];
  if (currentPage === p) return;
  if (currentPage) {
    currentPage.section.hidden = true;
    if (currentPage.hide) currentPage.hide();
  }
  currentPage = p;
  p.section.hidden = false;
  for (const a of document.querySelectorAll('.tabs a')) {
    if (a.dataset.page === p.id) a.setAttribute('aria-current', 'page');
    else a.removeAttribute('aria-current');
  }
  document.title = p.title + ' - Edge-o-Matic 3000';
  if (p.show) p.show();
  window.scrollTo(0, 0);
}

const onPage = (id) => !!currentPage && currentPage.id === id && !document.hidden;

// ---- connection state ----

let everConnected = false;

function renderConn() {
  const s = conn.state;
  const pill = $('#conn-pill');
  pill.dataset.state = s;
  // Shown only while not connected (connecting, offline with its retry, paused): connected is
  // the normal state, and STOP and the banner already say when it is lost.
  pill.hidden = s === 'open';
  // A dot and a short word; the whole of it in the label.
  let text = 'Connecting';
  let long = 'Connecting';
  if (s === 'open') {
    text = 'Online';
    long = 'Connected to ' + conn.url;
  } else if (s === 'waiting') {
    const left = Math.max(0, Math.ceil((conn.retryAt - Date.now()) / 1000));
    text = 'Offline';
    long = 'Offline, retry in ' + left + ' s';
  } else if (s === 'paused') text = long = 'Paused';
  setText(pill.firstChild, text);
  if (s !== 'open') long += '. Tap to connect now.';
  pill.title = long;
  pill.setAttribute('aria-label', long);
  fitBrand();
  syncFs();
  if (s === 'open') everConnected = true;
  stopCtl.show();
  renderBanners();
}

// While the device's buttons are locked (setLock: a session app, the wearer's keyholder, or Lock
// on the Device page), the page's controls that change the device are off too: the pages marked
// lockable as a whole, the Live page's by live_control.js and calibrate.js. Page-side only: the
// device still takes the commands, because the app that locked the buttons drives the motor with
// them. STOP is never off. Lock and Unlock are on the Device page (page_device.js), which the
// lock pill in the top bar opens; Recordings and Device stay usable.
const isLocked = () => !!(store.state && store.state.lock && store.state.lock.locked);
const LOCKED_TEXT = 'Locked \u00b7 unlock on the Device page';

// The one line a group of controls that is off while locked shows (not one per control). Its
// link opens the Device page; a link stays usable inside a disabled fieldset.
const lockHints = [];
function lockHint() {
  const el = h('p.small.lockhint', { hidden: !isLocked() }, icon('lock'), ' Locked \u00b7 ', h('a', { href: '#device', text: 'unlock on the Device page' }));
  lockHints.push(el);
  return el;
}

function syncFs() {
  for (const p of pages) if (p.fs) p.fs.disabled = conn.state !== 'open' || (!!p.lockable && isLocked());
  for (const el of lockHints) el.hidden = !isLocked();
}

async function setDeviceLock(locked) {
  await conn.request('setLock', { locked });
  await refreshState();
}

// Not connected: what to do about it (the STOP button on the device) is on this page's STOP
// button, which is always on screen (stopCtl.show); the banner does not repeat it.
function renderBanners() {
  const off = conn.state !== 'open' && everConnected && conn.state !== 'paused';
  renew($('#banners'), JSON.stringify([off, store.restartKeys, conn.open, store.otherTabs, store.notSaved, store.newFw, store.crowded]), () => bannerList(off));
}

function bannerList(off) {
  const root = document.createDocumentFragment();
  if (off) {
    root.appendChild(h('div.banner.danger', { role: 'alert' },
      h('span.grow', { text: 'Not connected. The device carries on as it was.' }),
      h('button.small', { type: 'button', text: 'Reconnect', onclick: () => conn.now() })));
  }
  if (store.crowded) {
    root.appendChild(h('div.banner', { role: 'alert' }, h('span.grow', { text: 'The device closed this connection: it has room for four, and probably another page or app has connected. Close one you do not need.' })));
  }
  if (store.newFw) {
    root.appendChild(h('div.banner', null, h('span.grow', { text: 'The device has another firmware now. Reload to get its page.' }),
      h('button.small', { type: 'button', text: 'Reload', onclick: () => location.reload() })));
  }
  if (store.notSaved) {
    root.appendChild(h('div.banner', { role: 'alert' }, h('span.grow', { text: 'The settings are in use but not saved: ' + notSavedText() })));
  }
  if (store.restartKeys.length) {
    const names = store.restartKeys.map((k) => (k.startsWith('plugin:') ? 'plugin ' + k.slice(7) : k === '?' ? 'changes' : labelOf(k)));
    // A long list of them: on a phone the text gets the banner's width, the button goes under it.
    root.appendChild(h('div.banner' + (names.join().length > 40 ? '.long' : ''), null,
      h('span.grow', { text: 'Restart to apply: ' + names.join(', ') })));
    root.lastChild.appendChild(h('button.small.primary', { type: 'button', text: 'Restart', disabled: !conn.open, onclick: (e) => busy(e.target, restartDevice) }));
  }
  if (store.otherTabs) {
    root.appendChild(h('div.banner', null, h('span.grow', { text: 'Open in another tab too. Each tab uses one of the device\'s four connections.' })));
  }
  return root;
}

// The knob's light: from getState knobLight, and the knob_light event between polls (app.js). A
// dot of its colour with the word "Knob", so it is not taken for a status light.
function renderKnobLight(colour) {
  const el = $('#knob-light');
  if (!/^#[0-9a-f]{6}$/i.test(colour || '')) return;
  const off = /^#0{6}$/.test(colour);
  el.hidden = false;
  el.dataset.off = String(off);
  el.style.setProperty('--knob', off ? 'transparent' : colour);
  const text = 'The light of the knob on the device: ' + (off ? 'off' : colour);
  el.title = text;
  el.setAttribute('aria-label', text);
}

function renderStatusPills() {
  const s = store.state;
  const rec = $('#rec-pill');
  const recording = s && s.recording;
  rec.hidden = !recording;
  if (recording) {
    // The record symbol (ring, blinking centre dot) is drawn by CSS (.pill.rec::before); the text is the elapsed time only.
    setText(rec, s.recordingElapsedMs != null ? fmtDur(s.recordingElapsedMs + (Date.now() - s.at)) : 'Recording');
    rec.title = 'Recording to the SD card';
  }
  if (s && s.knobLight) renderKnobLight(s.knobLight);
  const lock = $('#lock-pill');
  const locked = s && s.lock && s.lock.locked;
  lock.hidden = !locked;
  if (locked) {
    if (!lock.firstChild) add(lock, icon('lock'), h('span', { text: 'Locked' }));
    const t = 'The device buttons and knob are locked' + (s.lock.reason ? ': ' + s.lock.reason : '') + '. Opens the Device page, where Unlock is.';
    lock.title = t;
    lock.setAttribute('aria-label', t);
  }
  // What the lock turns off, when it comes or goes.
  if (!!locked !== renderStatusPills.lk) {
    renderStatusPills.lk = !!locked;
    syncFs();
  }
  fitBrand();
}

// ---- STOP ----
//
// Firmware with the "stop" feature (info.features) gets {"stop": true}: manual mode and motor 0
// at once, carried out again by the device's control loop, and held there: no automatic-mode step
// and no plugin can start the motor again until the user does something (a button or the knob on
// the device, Automatic, or a speed). Older firmware gets {"setMotor": 0}, the same as the
// device's own STOP button; there an automatic-mode step already under way can still set a speed
// just after it, and a plugin can take the motor back. Before the page knows which (just
// connected), it sends both in one frame; older firmware answers "stop" with unknown_command.
//
// Either way it is sent straight away (it never waits behind another request of this page). With
// "stop", it is sent again (after 150 and 500 ms) only if the device has not yet replied with the
// hold set; once it has, the hold redoes the stop on every control pass. With setMotor 0 it is
// always sent twice more. Never again once the user has set the motor or mode. The readings
// then confirm it (manual mode, motor 0, and with "stop" the hold); if they do not, the button
// says so. If the device reports that the hold was ended after this stop (a button or the knob on
// the device, or another page), that was someone's choice: nothing more is sent, whatever the
// motor does. doc/WebUI.md, "STOP".

function stopFrame() {
  const f = store.info && store.info.features;
  if (!f) return { setMotor: 0, stop: true };
  return f.includes('stop') ? { stop: true } : { setMotor: 0 };
}

const stopCtl = {
  at: 0,
  userAt: 0,
  state: '',
  held: false, // this STOP used the "stop" command
  // Device time (millis) by which this stop held: the reply's, or failing that the first reading
  // that showed the hold. A reading made after it without the hold means the hold was ended.
  heldAt: null,
  released: false, // the device reported the hold ended after this stop
  confirmed: false, // this STOP's own reply came back with the hold set: no resends needed
  owed: 0, // Date.now() of a STOP the device has not answered yet (reconnected()); 0: none
  press() {
    const t = performance.now();
    this.at = t;
    const now = (this.owed = Date.now());
    this.heldAt = null;
    this.released = false;
    this.confirmed = false;
    store.emit('stop');
    const frame = stopFrame();
    this.held = 'stop' in frame && !('setMotor' in frame);
    let sent = false;
    try {
      sent = conn.send(frame);
    } catch (e) {
      sent = false;
    }
    if (!sent) {
      toast('Not connected: nothing was sent. Use the STOP button on the device. The stop is sent if this page connects again within a minute.', 'error');
      conn.now();
      return;
    }
    this.show('sent');
    for (const ms of [150, 500]) {
      setTimeout(() => {
        // With "stop", only while no reply has come back (a slow server): once the device has
        // the hold, it redoes the stop on every control pass, and a resend could only re-stop
        // someone who has since ended the hold. With setMotor 0 (older firmware) as before.
        if (this.at === t && this.userAt < t && !this.released && !(this.held && this.confirmed)) this.resend();
      }, ms);
    }
    setTimeout(() => this.verify(t, 0), 900);
    // Nothing at all came since (readings come 10 times a second): over Wi-Fi the connection has
    // probably died without a close. A new one, at once, takes the stop (reconnected()). Not while a
    // plugin is installed: the device is silent then, with the motor off.
    setTimeout(() => {
      if (this.at === t && this.owed && conn.open && conn.lastMsgAt < now && overWifi() && !pagePlugins.uploading) {
        conn.restart();
        conn.now();
      }
    }, 1200);
  },
  // A new connection, before anything else is sent on it. A STOP the device never answered is sent
  // again: the link can have gone with it. Not once the user has set the motor or the mode since,
  // nor after a minute: something new may have been started at the device by then.
  reconnected() {
    const old = Date.now() - this.owed > 60000;
    if (!this.owed || this.userAt > this.at) return;
    this.owed = 0;
    if (old) {
      toast('Your last STOP was never confirmed, and it is too old to send now. Press STOP if the motor should stop.', 'warn', 12000);
      return;
    }
    this.press();
    toast('Your STOP was not confirmed before the connection was lost: sent again.', 'warn', 8000);
  },
  resend() {
    try {
      conn.send(stopFrame());
    } catch (e) {
      // not connected: verify() reports it
    }
  },
  // What the device says about the hold (the stop's reply, a reading, getState), for the STOP
  // pressed last. Readings already on their way when the stop arrived lack the hold, so only one
  // made after the hold was seen (its millis) counts as the hold ended.
  observe(r) {
    // Readings long after it: the connection works, so the stop has arrived, whatever came of it.
    if (this.owed && Date.now() - this.owed > 6000) this.owed = 0;
    if (!this.at || !r || typeof r.stopLatched !== 'boolean') return;
    const ms = typeof r.millis === 'number' ? r.millis : null;
    if (r.stopLatched) {
      if (this.heldAt == null && ms != null) this.heldAt = ms;
    } else if (this.heldAt != null && ms != null && ms > this.heldAt && !this.released) {
      this.released = true;
      this.owed = 0;
      if (this.state === 'sent' || this.state === 'stopped') {
        this.show('ended');
        // The label only: back to STOP after 4 s, as verify() does, which does not get here when
        // the hold was ended from this page (a speed or a mode set just after the stop).
        const t = this.at;
        setTimeout(() => this.at === t && this.state === 'ended' && this.show(''), 4000);
      }
    }
  },
  // The device's answer to "stop" (sent without a nonce, so it is not a request's reply). Only
  // while this page's STOP is under way: a resend's reply must not move heldAt.
  replied(r) {
    if (!r || this.state === '' || this.released) return;
    if (r.stopLatched === true && this.heldAt == null && typeof r.millis === 'number') this.heldAt = r.millis;
    if (r.stopLatched === true) {
      this.confirmed = true;
      this.owed = 0;
    }
    if (this.state === 'sent' && r.stopLatched === true && isManualStopped({ runMode: r.mode, motor: r.motor })) this.show('stopped');
  },
  async verify(t, tries) {
    if (this.at !== t || this.userAt > t) return this.userActed(t);
    let r = store.reading;
    let ok = null;
    if (!this.released && !(r && r.at > t + 200)) {
      try {
        r = await conn.request('getState', {}, { timeout: 3000 });
        ingestState(r);
        this.observe(r);
      } catch (e) {
        r = null;
      }
    }
    if (this.at !== t || this.userAt > t) return this.userActed(t);
    if (this.released) {
      // Someone ended the hold after this stop: their choice stands, whatever the motor does now.
      this.show('ended');
      toast('Stopped, then the hold was ended (a button or the knob on the device, or another page): the motor may run again, and plugins may take it.', 'warn', 8000);
      setTimeout(() => this.at === t && this.show(''), 4000);
      return;
    }
    // Stopped: manual and motor 0. With "stop", also held (stopLatched), unless the hold was
    // ended in a way this page could not date (no reading after the stop): stopped, not held.
    const unheld = !!r && this.held && r.stopLatched === false;
    if (r) ok = isManualStopped(r) && (!this.held || r.stopLatched === true || unheld);
    if (ok) {
      this.owed = 0;
      this.show('stopped');
      if (unheld) toast('Stopped. The hold has ended (a button or the knob on the device, or another page, was used): plugins may take the motor again.', 'warn', 8000);
      setTimeout(() => this.at === t && this.show(''), 2500);
      return;
    }
    if (ok === false && tries < 2 && !this.released) {
      this.resend();
      setTimeout(() => this.verify(t, tries + 1), 700);
      return;
    }
    this.show('unconfirmed');
    toast(ok === false
      ? 'The device still reports ' + modeName(r.runMode) + ' mode with the motor at ' + r.motor + (r.pluginControl && !this.held ? ' (a plugin has taken control back)' : '') + '. Press STOP again, or the STOP button on the device.'
      : 'The stop could not be confirmed. Check the device, and use its STOP button if needed.', 'error', 12000);
    setTimeout(() => this.at === t && this.show(''), 8000);
  },
  // The user set a speed or a mode just after this stop, so verify() stops checking. An action
  // that did not end the hold (a speed of 0) leaves no reading for observe() to time the label
  // by: "STOPPING" or "STOPPED" goes back to STOP after 2.5 s, as verify() does. The label only.
  userActed(t) {
    if (this.at === t) setTimeout(() => this.at === t && (this.state === 'sent' || this.state === 'stopped') && this.show(''), 2500);
  },
  show(st) {
    if (st !== undefined) {
      this.state = st;
      // For a screen reader, which does not hear a button's name change. The other outcomes come
      // with a notice, which it reads.
      setText($('#stop-said'), st === 'sent' ? 'Stopping' : st === 'stopped' ? 'Stopped' : '');
    }
    const b = $('#stop');
    if (!conn.open) {
      b.dataset.state = 'offline';
      setText(b, 'Not connected: use the STOP button on the device');
      return;
    }
    const texts = { sent: 'STOPPING', stopped: 'STOPPED', ended: 'STOPPED, HOLD ENDED', unconfirmed: 'NOT CONFIRMED: PRESS AGAIN' };
    b.dataset.state = this.state || 'ready';
    setText(b, texts[this.state] || 'STOP');
  },
};

function bindStop() {
  conn.on('open', () => stopCtl.reconnected());
  const b = $('#stop');
  // On pointer down, not on release: no waiting for the finger to lift. A key (Enter, Space)
  // gives a click with detail 0.
  b.addEventListener('pointerdown', (e) => {
    if (e.button === 0 || e.pointerType !== 'mouse') stopCtl.press();
  });
  b.addEventListener('click', (e) => {
    if (e.detail === 0) stopCtl.press();
  });
}
