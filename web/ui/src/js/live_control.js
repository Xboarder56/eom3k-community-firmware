// live_control.js: the controls of the Live page: run mode (the switch also says what the mode is
// doing), motor speed, the Orgasm button, the denial count's reset and quick settings. Built by
// page_live.js into its card. While the device's buttons are locked (setLock) all of them are
// off: the lock is for the wearer, on the page as on the device. STOP is not one of them; Unlock
// is on the Device page (the lock pill in the top bar opens it), and each group of controls that
// is off says so once (ui.js lockHint).

// Clicks on Orgasm this soon after the one before are the same press (a double click, a key held
// down): they send nothing.
const ORGASM_REPEAT_MS = 1000;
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
    // A drag still going when STOP was pressed sends nothing more, until it ends. Input without a
    // pointer (keys, assistive technology) is a new choice and sends as before.
    this.slider.addEventListener('pointerdown', () => {
      this.dragging = true;
      this.afterStop = false;
    });
    this.slider.addEventListener('keydown', () => (this.afterStop = false));
    for (const ev of ['pointerup', 'pointercancel']) {
      window.addEventListener(ev, () => {
        this.dragging = false;
        this.afterStop = false;
      }, true);
    }
    this.motorVal = h('b', { text: '-' });
    const step = (d, text, label) => h('button.step', { type: 'button', text, 'aria-label': label, onclick: () => this.motorPreset(Math.max(0, Math.min(255, Number(this.slider.value) + d))) });
    this.steps = [step(-MOTOR_STEP, '−', 'Motor speed down'), step(MOTOR_STEP, '+', 'Motor speed up')];
    this.orgasmSub = h('span', { text: 'motor to -' });
    this.orgasmBtn = h('button.orgasm', { type: 'button', disabled: true, onclick: () => this.orgasmClick() }, h('b', { text: 'Orgasm' }), this.orgasmSub);
    this.note = h('p.small.lc-note', { hidden: true });
    this.quick = h('fieldset.plain', null, h('p.muted', { text: 'Waiting for the device...' }));
    this.quickBox = h('details.group', { open: !!store_get('liveQuick', false) }, h('summary', { text: 'Quick settings' }),
      h('div.body', null, h('p.intro', { text: 'Applied as soon as you change them. The rest are on the Settings page.' }), lockHint(), this.quick));
    this.quickBox.addEventListener('toggle', () => store_put('liveQuick', this.quickBox.open));
    // The speed is the user's only in manual mode: its row is not there in the others. It is the
    // last of the three, so Orgasm keeps its place whatever the mode: under the switch on a
    // phone, at the end of the switch's row on a wide screen (style.css).
    this.motorRow = h('div.lc-motor', { hidden: true },
      h('div.lc-cap', null, 'Motor speed ', this.motorVal),
      h('div.lc-row', null, this.steps[0], this.slider, this.steps[1]));
    this.el = h('div.lc', null, lockHint(), seg, this.orgasmBtn, this.motorRow);
    store.on('reading', (r) => this.reading(r));
    store.on('state', (s) => {
      this.lockState(s);
      this.setMax(s.motorMax);
    });
    // The state again after these: at once for the lock (the controls go off with it), within
    // 0.5 s for the plugin's name. At most one getState per 0.5 s for those: a plugin that asks
    // for the motor on every tick sends a mode_set each time.
    store.on('event', (e) => {
      // After Orgasm (orgasmCheck): a STOP (the device's button, another page or app) ends the
      // check of that press; another mode (a plugin, automatic) leaves it only saying what the
      // device reports. The press's own switch to manual is no news.
      if (e.name === 'user_stop') this.press = null;
      else if (e.name === 'mode_set' && e.runMode !== 'MANUAL_CONTROL' && this.press) this.press.resent = true;
      if (e.name === 'lock_changed') refreshState().catch(() => undefined);
      else if ((e.name === 'mode_set' || e.name === 'plugin_installed') && !this.refreshT) {
        this.refreshT = setTimeout(() => {
          this.refreshT = 0;
          refreshState();
        }, 500);
      }
    });
    // A lost connection ends the check: what the device did meanwhile is not known.
    conn.on('state', (s) => {
      if (s !== 'open') this.press = null;
    });
    store.on('schema', () => this.renderQuick());
    store.on('config', (c) => {
      this.fillQuick(c);
      this.setMax(c.motor_max_speed);
    });
    store.on('stop', () => {
      this.cancelMotor();
      this.afterStop = !!this.dragging;
    });
  },

  // ---- mode and motor ----
  async setMode(arg) {
    if (isLocked()) return;
    stopCtl.userAt = performance.now();
    const r = await conn.request('setMode', arg, { timeout: 4000 });
    toast('Mode: ' + modeName(r.mode), 'ok', 2000);
  },
  reading(r) {
    const manual = r.runMode === 'MANUAL_CONTROL';
    // Orgasm took if a reading after the reply showed it (orgasmCheck).
    const p = this.press;
    if (p && p.repliedAt != null && r.at >= p.repliedAt && manual && r.motor === p.v) p.took = true;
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
    if (this.locked || this.afterStop) return;
    this.touchedAt = performance.now();
    setText(this.motorVal, this.slider.value);
    this.want = Number(this.slider.value);
    this.pump();
  },
  motorPreset(v) {
    this.afterStop = false;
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
  // STOP (and Orgasm, and the lock): forget what the slider still wanted to send.
  cancelMotor() {
    this.gen++;
    this.want = null;
    clearTimeout(this.pumpTimer);
    this.touchedAt = 0;
  },

  // ---- Orgasm: manual mode and the motor at Motor Max Speed (255 if that is 0) ----
  //
  // One command: setMotor enters manual mode by itself. One click (or Enter or Space) sends it,
  // at once and without asking: the owner's choice. A second click within ORGASM_REPEAT_MS is the
  // same press and sends nothing. A speed above 0 ends a STOP's hold, as the slider does: that is
  // the user's choice.
  setMax(v) {
    if (typeof v !== 'number') return;
    this.max = v > 0 ? Math.min(255, v) : 255;
    this.sync();
    const what = 'motor to ' + this.max + ' (' + Math.round(this.max / 2.55) + '%)';
    setText(this.orgasmSub, what);
    this.orgasmBtn.setAttribute('aria-label', 'Orgasm: Manual, ' + what);
  },
  // Timed from the last click, not the one that fired: a key held down repeats its click for as
  // long as it is held, and only the first is sent.
  orgasmClick() {
    const t = performance.now();
    const last = this.clickAt;
    this.clickAt = t;
    if (last != null && t - last < ORGASM_REPEAT_MS) return;
    this.orgasm();
  },
  async orgasm() {
    const v = this.max;
    if (v == null || this.locked || isLocked()) return;
    if (!conn.open) {
      toast('Not connected: nothing was sent.', 'error');
      return;
    }
    this.cancelMotor();
    const gen = this.gen;
    const t = performance.now();
    // A re-send only for a press made outside manual mode (orgasmCheck). Not known: none.
    const r0 = store.reading;
    const press = { t, v, resent: false, fromAuto: !!r0 && r0.runMode !== 'MANUAL_CONTROL', took: false, repliedAt: null };
    this.press = press;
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
    press.repliedAt = performance.now();
    toast('Manual, motor at ' + v + '. STOP stops it.', 'ok', 3000);
    setTimeout(() => this.orgasmCheck(gen, press, 0), 500);
  },
  // The readings then show whether it took. From automatic mode, a step already under way can
  // write its own speed just after the command (manual then keeps that speed): sent once more, at
  // most once per press. Only then: never for a press made in manual mode, and never once any
  // reading after the reply showed manual at that speed (it took; a change after that is the
  // wearer's, the knob or the device's STOP button, or another client's). Never when the motor reads
  // 0, never after a STOP (this page's, or a user_stop event), another mode (mode_set), another
  // speed from this page (gen) or a lost connection, and never against a plugin that took the motor
  // back: that is said, not fought. Nothing is said of manual at 0 (a STOP) or of a change after it
  // took (a plugin's is).
  orgasmCheck(gen, p, tries) {
    if (p !== this.press || gen !== this.gen || this.want != null || this.inflight || this.touchedAt !== p.t || stopCtl.at > p.t || !conn.open) return;
    const r = store.reading;
    if (!r || r.at < p.t + 250) {
      if (tries < 4) setTimeout(() => this.orgasmCheck(gen, p, tries + 1), 300);
      return;
    }
    const manual = r.runMode === 'MANUAL_CONTROL';
    // Manual at 0 is a STOP (the device's button, another client): the user's, not a failure.
    if (manual && (r.motor === p.v || r.motor === 0)) return;
    if (p.took && r.runMode !== 'PLUGIN_CONTROL') return;
    if (manual && !r.stopLatched && r.motor !== 0 && p.fromAuto && !p.resent) {
      p.resent = true;
      conn.request('setMotor', p.v, { timeout: 4000 }).catch(() => undefined).then(() => {
        setTimeout(() => this.orgasmCheck(gen, p, 4), 500);
      });
      return;
    }
    toast(r.runMode === 'PLUGIN_CONTROL' ? 'A plugin took the motor back: the speed did not hold.'
      : 'The device reports ' + modeName(r.runMode) + ' mode with the motor at ' + r.motor + ', not ' + p.v + '.', 'warn', 8000);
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
    // QUICK_SHOWN in view, the others one tap away.
    const more = h('details.sub', { open: !!store_get('quickMore', false) }, h('summary', { text: 'More quick settings' }),
      list.filter((k) => !QUICK_SHOWN.includes(k)).map(row));
    more.addEventListener('toggle', () => store_put('quickMore', more.open));
    clear(this.quick, list.filter((k) => QUICK_SHOWN.includes(k)).map(row), more);
    if (store.config) this.fillQuick(store.config);
  },
  fillQuick(c) {
    for (const k in this.qf || {}) if (k in c && this.qf[k].input !== document.activeElement) this.qf[k].set(c[k]);
  },
  async applyQuick(f) {
    if (!f.dirty()) return;
    if (isLocked()) {
      f.set(f.base);
      return;
    }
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

  // ---- the denial count and the lock ----
  async askReset() {
    if (isLocked()) return;
    const r = store.reading;
    const n = r ? r.denials : 0;
    const ok = await confirmDialog('Reset the denial count?', 'The device has counted ' + n + (n === 1 ? ' denial' : ' denials') +
      ' since it started or the count was last reset: the number on its screen. Reset sets it to 0. A session\'s own figures on this page stay.', 'Reset to 0');
    // The lock can have come while the question was open.
    if (!ok || isLocked()) return;
    try {
      await conn.request('resetDenials');
      toast('Denial count reset.', 'ok');
    } catch (e) {
      toastError(e, 'Reset');
    }
  },
  // Locked: nothing here changes the device. What the slider still wanted to send is dropped at
  // that moment.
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
