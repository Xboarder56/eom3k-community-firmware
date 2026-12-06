// live_control.js: the controls of the Live page: run mode (the switch also says what the mode is
// doing), motor speed, the Orgasm button, the stop count's reset and quick settings. Built by
// page_live.js into its card. While the device's buttons are locked (setLock) all of them are
// off: the lock is for the wearer, on the page as on the device. STOP is not one of them, and the
// notice with Unlock is a banner on every page (ui.js).

// How long Orgasm must be held. style.css (.orgasm.holding::before) fills the button in this time.
const ORGASM_HOLD_MS = 800;
const MOTOR_STEP = 5;

const liveCtl = {
  gen: 0,
  want: null,
  inflight: false,
  lastSent: 0,
  touchedAt: 0,
  max: null, // Motor Max Speed as last heard (settings, or getState motorMax)
  mode: null,
  build() {
    this.modeBtns = {};
    this.modeSub = {};
    const modes = [['manual', 'Manual', 'MANUAL_CONTROL'], ['automatic', 'Automatic', 'AUTOMAITC_CONTROL']];
    // The mode in use says under its name what it is doing (running, cooldown and the time left,
    // stopped and held). A plugin takes the motor itself, so "Plugin" (and which) is shown, only
    // while one has it, not chosen.
    this.modeSub.PLUGIN_CONTROL = h('small');
    this.pluginSeg = h('span.seg-on', { hidden: true }, h('span', { text: 'Plugin' }), this.modeSub.PLUGIN_CONTROL);
    const seg = h('div.seg.modes', { role: 'group', 'aria-label': 'Run mode' }, modes.map((m) => {
      this.modeSub[m[2]] = h('small');
      this.modeBtns[m[2]] = h('button', { type: 'button', 'aria-pressed': 'false', onclick: (e) => busy(e.currentTarget, () => this.setMode(m[0]), 'Mode').then(() => this.sync()) },
        h('span', { text: m[1] }), this.modeSub[m[2]]);
      return this.modeBtns[m[2]];
    }), this.pluginSeg);
    this.slider = h('input', { type: 'range', min: 0, max: 255, step: 1, value: 0, 'aria-label': 'Motor speed', oninput: () => this.motorInput() });
    this.motorVal = h('b', { text: '-' });
    const step = (d, text, label) => h('button.step', { type: 'button', text, 'aria-label': label, onclick: () => this.motorPreset(Math.max(0, Math.min(255, Number(this.slider.value) + d))) });
    this.steps = [step(-MOTOR_STEP, '−', 'Motor speed down'), step(MOTOR_STEP, '+', 'Motor speed up')];
    this.orgasmSub = h('span', { text: 'hold' });
    this.orgasmBtn = h('button.orgasm', { type: 'button', disabled: true }, h('b', { text: 'Orgasm' }), this.orgasmSub);
    this.bindOrgasm(this.orgasmBtn);
    this.note = h('p.small.lc-note', { hidden: true });
    this.quick = h('fieldset.plain', null, h('p.muted', { text: 'Waiting for the device...' }));
    this.quickBox = h('details.group', { open: !!store_get('liveQuick', false) }, h('summary', { text: 'Quick settings' }),
      h('div.body', null, h('p.intro', { text: 'Applied as soon as you change them. The rest are on the Settings page.' }), this.quick));
    this.quickBox.addEventListener('toggle', () => store_put('liveQuick', this.quickBox.open));
    // The speed is the user's only in manual mode: its row is not there in the others. It is the
    // last of the three, so Orgasm keeps its place whatever the mode: under the switch on a
    // phone, at the end of the switch's row on a wide screen (style.css).
    this.motorRow = h('div.lc-motor', { hidden: true },
      h('div.lc-cap', null, 'Motor speed ', this.motorVal),
      h('div.lc-row', null, this.steps[0], this.slider, this.steps[1]));
    this.el = h('div.lc', null, seg, this.orgasmBtn, this.motorRow);
    store.on('reading', (r) => this.reading(r));
    store.on('state', (s) => {
      this.lockState(s);
      this.setMax(s.motorMax);
    });
    store.on('event', (e) => (e.name === 'lock_changed' || e.name === 'mode_set' || e.name === 'plugin_installed') && refreshState());
    store.on('schema', () => this.renderQuick());
    store.on('config', (c) => {
      this.fillQuick(c);
      this.setMax(c.motor_max_speed);
    });
    store.on('stop', () => this.cancelMotor());
  },

  // ---- mode and motor ----
  async setMode(arg) {
    stopCtl.userAt = performance.now();
    const r = await conn.request('setMode', arg, { timeout: 4000 });
    toast('Mode: ' + modeName(r.mode), 'ok', 2000);
  },
  reading(r) {
    const manual = r.runMode === 'MANUAL_CONTROL';
    const plugin = r.runMode === 'PLUGIN_CONTROL';
    const cool = r.ctl === 'cooldown';
    // What the mode in use is doing; which plugin from getState pluginControlBy (firmware with
    // the statePlugins feature).
    const sub = r.stopLatched ? 'stopped, held' : manual ? '' : plugin ? (store.state && store.state.pluginControlBy) || ''
      : cool ? 'cooldown ' + Math.ceil((r.ctlLeftMs || 0) / 1000) + ' s' : r.ctl === 'resuming' ? 'resuming' : 'running';
    for (const k in this.modeSub) setText(this.modeSub[k], k === r.runMode ? sub : '');
    const key = r.runMode + (r.stopLatched ? '!' : '') + (cool ? 'c' : '');
    if (key !== this.mode) {
      this.mode = key;
      for (const k in this.modeBtns) {
        this.modeBtns[k].setAttribute('aria-pressed', String(r.runMode === k));
        this.modeBtns[k].dataset.st = cool && r.runMode === k ? 'cool' : '';
      }
      this.pluginSeg.hidden = !plugin;
      this.motorRow.hidden = !manual;
      // Said only when it matters: a stop that holds, a plugin with the motor.
      const note = r.stopLatched
        ? 'Stopped, and held: plugins cannot start the motor until you choose Automatic, set a speed, or use a button or the knob on the device.'
        : plugin ? 'A plugin has control of the motor. Manual or STOP takes it back.' : '';
      setText(this.note, note);
      this.note.hidden = !note;
    }
    const idle = performance.now() - this.touchedAt > 1500 && !this.inflight && this.want == null;
    if (idle && Number(this.slider.value) !== r.motor) this.slider.value = r.motor;
    if (idle) setText(this.motorVal, r.motor);
  },
  motorInput() {
    if (this.locked) return;
    this.touchedAt = performance.now();
    setText(this.motorVal, this.slider.value);
    this.want = Number(this.slider.value);
    this.pump();
  },
  motorPreset(v) {
    this.slider.value = v;
    this.motorInput();
  },
  // At most one setMotor in flight and one every 100 ms; the newest value wins.
  async pump() {
    if (this.inflight || this.want == null) return;
    const wait = 100 - (performance.now() - this.lastSent);
    if (wait > 0) {
      clearTimeout(this.pumpTimer);
      this.pumpTimer = setTimeout(() => this.pump(), wait);
      return;
    }
    const v = this.want;
    const gen = this.gen;
    this.want = null;
    this.inflight = true;
    this.lastSent = performance.now();
    stopCtl.userAt = this.lastSent;
    try {
      await conn.request('setMotor', v, { timeout: 4000 });
    } catch (e) {
      if (gen === this.gen) toastError(e, 'Motor');
    } finally {
      this.inflight = false;
      this.pump();
    }
  },
  // STOP (and Orgasm): forget what the slider still wanted to send.
  cancelMotor() {
    this.gen++;
    this.want = null;
    clearTimeout(this.pumpTimer);
    this.touchedAt = 0;
    this.holdEnd();
  },

  // ---- Orgasm: manual mode and the motor at Motor Max Speed (255 if that is 0) ----
  //
  // One command: setMotor enters manual mode by itself. It is not STOP's opposite in how it is
  // pressed: STOP acts on touch, Orgasm only after it has been held for ORGASM_HOLD_MS (a tap,
  // or a key, asks first), so a stray touch never starts the motor. A speed above 0 ends a
  // STOP's hold, as the slider does: that is the user's choice.
  setMax(v) {
    if (typeof v !== 'number') return;
    this.max = v > 0 ? Math.min(255, v) : 255;
    this.sync();
    const what = 'motor to ' + this.max + ' (' + Math.round(this.max / 2.55) + '%)';
    setText(this.orgasmSub, 'hold \u00b7 ' + what);
    this.orgasmBtn.setAttribute('aria-label', 'Orgasm: Manual, ' + what + '. Hold, or press and confirm.');
  },
  bindOrgasm(b) {
    b.addEventListener('pointerdown', (e) => {
      if (b.disabled || this.hold || (e.pointerType === 'mouse' && e.button !== 0)) return;
      this.held = false;
      this.hold = { id: e.pointerId, x: e.clientX, y: e.clientY, at: performance.now() };
      b.classList.add('holding');
      this.holdTimer = setTimeout(() => {
        this.holdEnd();
        this.held = true;
        if (navigator.vibrate) navigator.vibrate(40);
        this.orgasm();
      }, ORGASM_HOLD_MS);
    });
    // A finger that slides off, or a scroll (pointercancel), is not a hold.
    b.addEventListener('pointermove', (e) => {
      const d = this.hold;
      if (d && e.pointerId === d.id && Math.hypot(e.clientX - d.x, e.clientY - d.y) > 24) this.holdEnd();
    });
    for (const ev of ['pointerup', 'pointercancel', 'pointerleave']) {
      b.addEventListener(ev, () => {
        this.holdEnd();
        // The click that follows a completed hold is not a tap; it comes before this runs out.
        if (this.held) setTimeout(() => (this.held = false), 400);
      });
    }
    b.addEventListener('contextmenu', (e) => e.preventDefault());
    // A tap, or Enter or Space: ask first.
    b.addEventListener('click', () => {
      if (!this.held) this.askOrgasm();
    });
  },
  holdEnd() {
    clearTimeout(this.holdTimer);
    this.hold = null;
    if (this.orgasmBtn) this.orgasmBtn.classList.remove('holding');
  },
  async askOrgasm() {
    if (this.asking || this.locked) return;
    this.asking = true;
    const ok = await confirmDialog('Orgasm?', 'Switches to Manual and runs the motor at ' + this.max + ' (' + Math.round(this.max / 2.55) + '%), your Motor Max Speed' +
      ', until you press STOP or set another speed. Holding the button for a second does the same without asking.', 'Run at ' + this.max);
    this.asking = false;
    if (ok) this.orgasm();
  },
  async orgasm() {
    const v = this.max;
    if (v == null || this.locked) return;
    if (!conn.open) {
      toast('Not connected: nothing was sent.', 'error');
      return;
    }
    this.cancelMotor();
    const gen = this.gen;
    const t = performance.now();
    stopCtl.userAt = t;
    this.touchedAt = t;
    this.slider.value = v;
    setText(this.motorVal, v);
    this.orgasmBtn.classList.add('fired');
    setTimeout(() => this.orgasmBtn.classList.remove('fired'), 1500);
    try {
      await conn.request('setMotor', v, { timeout: 4000 });
    } catch (e) {
      toastError(e, 'Orgasm');
      return;
    }
    toast('Manual, motor at ' + v + '. STOP stops it.', 'ok', 3000);
    setTimeout(() => this.orgasmCheck(gen, t, v, 0), 500);
  },
  // The readings then show whether it took. A step of automatic mode already under way can write
  // its own speed just after the command (manual then keeps that speed): sent once more. Never
  // after a STOP or another speed from this page (gen), and never against a plugin that took the
  // motor back: that is said, not fought.
  orgasmCheck(gen, t, v, tries) {
    if (gen !== this.gen || this.want != null || this.inflight || this.touchedAt !== t || stopCtl.at > t || !conn.open) return;
    const r = store.reading;
    if (!r || r.at < t + 250) {
      if (tries < 4) setTimeout(() => this.orgasmCheck(gen, t, v, tries + 1), 300);
      return;
    }
    if (r.runMode === 'MANUAL_CONTROL' && r.motor === v) return;
    if (r.runMode === 'MANUAL_CONTROL' && !r.stopLatched && !this.resent) {
      this.resent = true;
      conn.request('setMotor', v, { timeout: 4000 }).catch(() => undefined).then(() => {
        this.resent = false;
        setTimeout(() => this.orgasmCheck(gen, t, v, 4), 500);
      });
      return;
    }
    toast(r.runMode === 'PLUGIN_CONTROL' ? 'A plugin took the motor back: the speed did not hold.'
      : 'The device reports ' + modeName(r.runMode) + ' mode with the motor at ' + r.motor + ', not ' + v + '.', 'warn', 8000);
  },

  // ---- quick settings ----
  renderQuick() {
    this.qf = {};
    const list = Object.keys(QUICK).filter((k) => store.schema[k]);
    const row = (k) => {
      const f = makeField(store.schema[k], (x) => this.applyQuick(x), { event: 'change', step: QUICK[k] });
      this.qf[k] = f;
      return f.el;
    };
    // The Basic ones in view, the others one tap away.
    const more = h('details.sub', { open: !!store_get('quickMore', false) }, h('summary', { text: 'More quick settings' }),
      list.filter((k) => !BASIC.includes(k)).map(row));
    more.addEventListener('toggle', () => store_put('quickMore', more.open));
    clear(this.quick, list.filter((k) => BASIC.includes(k)).map(row), more);
    if (store.config) this.fillQuick(store.config);
  },
  fillQuick(c) {
    for (const k in this.qf || {}) if (k in c && this.qf[k].input !== document.activeElement) this.qf[k].set(c[k]);
  },
  async applyQuick(f) {
    if (!f.dirty()) return;
    if (!f.valid()) {
      f.set(f.base);
      return;
    }
    const v = f.get();
    try {
      await conn.request('configSet', { [f.key]: v });
      const c = await conn.request('configList');
      ingestConfig(c);
      if (store.config[f.key] !== v) toast(labelOf(f.key) + ': the device set ' + valueText(f.item, store.config[f.key]) + ' (its limits)', 'warn');
      else toast(labelOf(f.key) + ': ' + valueText(f.item, v), 'ok', 2000);
    } catch (e) {
      toastError(e, labelOf(f.key));
      f.set(f.base);
    }
  },

  // ---- the stop count (denials) and the lock ----
  async askReset() {
    const r = store.reading;
    const n = r ? r.denials : 0;
    const ok = await confirmDialog('Reset the stop count?', 'The device has counted ' + n + (n === 1 ? ' stop' : ' stops') +
      ' (denials) since it started or the count was last reset: the number on its screen. Reset sets it to 0. A session\'s own figures on this page stay.', 'Reset to 0');
    if (!ok) return;
    try {
      await conn.request('resetDenials');
      toast('Stop count reset.', 'ok');
    } catch (e) {
      toastError(e, 'Reset');
    }
  },
  // Locked: nothing here changes the device. What the slider still wanted to send, and a hold
  // under way, are dropped at that moment.
  lockState(s) {
    const locked = !!(s.lock && s.lock.locked);
    if (locked && !this.locked) this.cancelMotor();
    this.locked = locked;
    this.sync();
  },
  sync() {
    const off = !!this.locked;
    for (const k in this.modeBtns) if (!this.modeBtns[k].dataset.busy) this.modeBtns[k].disabled = off;
    for (const el of [this.slider, this.steps[0], this.steps[1], this.quick, this.resetBtn]) if (el) el.disabled = off;
    this.orgasmBtn.disabled = off || this.max == null;
  },
};
