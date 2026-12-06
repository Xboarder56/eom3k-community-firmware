// calibrate.js: Calibrate Limit with Limit Scaling (the pressure calibration) from this page,
// through the calibrate command. The device runs it and shows it on its own screen; this card
// only shows the device's status and sends start, abort, apply and setReference. A section of the
// Live page that folds away; the device is asked for its status only while it is open.

const CAL_FAIL = {
  no_readings: 'The device got no pressure readings.',
  no_squeeze: 'No clench was seen in 15 s.',
  not_released: 'A clench was not let go.',
  not_manual: 'The device left manual mode.',
  motor_on: 'The motor was turned on. It must stay off.',
  updating: 'An update started.',
  no_memory: 'The device was short of memory.',
  locked: 'The device buttons were locked.',
  installing: 'A plugin install started.',
  button: 'Stopped by a button on the device.',
  aborted: 'Stopped from this page.',
  too_fast: 'The clenches came too fast. One at a time, at least 2 s apart.',
};

const CAL_REJECT = {
  clipped: 'a clench reached the top of the sensor. Let a little air out and try again.',
  small: 'the clenches were too small (under 50). Clench firmly.',
  noisy: 'there was too much movement at rest for the size of the clench. Keep still for the first 20 s.',
  uneven: 'the largest clench was more than twice the smallest. Clench the same way each time.',
  out_of_range: 'the scale is outside x0.5 to x2. If the plug or its inflation changed, set the Arousal Limit again and then Set Reference.',
};

const CAL_REFUSED = {
  cal_disabled: 'Limit Scaling is off.',
  not_manual: 'Switch to manual mode first.',
  motor_on: 'Turn the motor off first.',
  locked: 'The device buttons are locked.',
  installing: 'A plugin is being installed.',
  updating: 'An update is running.',
  busy: 'A calibration is already running.',
  no_result: 'There is no result to use (it was rejected, used, or closed).',
  no_calibration: 'Nothing is calibrated yet.',
};

const CAL_PROMPT = {
  clench: ['Clench now', 'once, firmly, then let go.'],
  hold: ['Clench firmly, then let go.', ''],
  relax: ['Relax', 'and wait for the next one.'],
  tooFast: ['Too fast. Relax', 'one clench at a time, 2 s apart.'],
};

const calib = {
  st: null, // last calibrate status
  timer: 0,
  inflight: false,
  build() {
    this.tag = h('span.tag', { 'data-on': 'true' });
    this.summary = h('p');
    this.body = h('div.cal');
    this.el = h('details.group', { hidden: true, id: 'cal-card' },
      h('summary', null, 'Limit Scaling ', this.tag), h('div.body', null, this.summary, lockHint(), (this.fs = h('fieldset.plain', null, this.body))));
    this.el.addEventListener('toggle', () => (this.el.open ? this.poll() : this.hide()));
    // Off while the device's buttons are locked, like the page's other controls.
    store.on('state', (s) => {
      this.fs.disabled = !!(s.lock && s.lock.locked);
      this.render();
    });
    store.on('reading', () => this.st && this.watching() && !this.measuring() && this.renderChecks());
    store.on('config', () => this.render());
    return this.el;
  },
  supported() {
    const f = store.info && store.info.features;
    return !!f && f.includes('calibrate');
  },
  measuring() {
    const p = this.st && this.st.phase;
    return p === 'rest' || p === 'squeeze' || !!(this.st && this.st.pending);
  },
  // Polled while the section is open on the Live page: fast while measuring, slowly otherwise
  // (the device's buttons can start, stop or close it too).
  watching() {
    return currentPage === pageLive && this.el.open;
  },
  show() {
    this.poll();
  },
  hide() {
    clearTimeout(this.timer);
    this.timer = 0;
  },
  async poll() {
    clearTimeout(this.timer);
    this.timer = 0;
    if (!this.watching()) return;
    if (this.supported() && conn.open && !document.hidden && !this.inflight) {
      try {
        this.take(await conn.request('calibrate', { action: 'status' }, { timeout: 3000 }));
      } catch (e) {
        // shown by the connection banner; try again at the next poll
      }
    }
    if (this.watching()) this.timer = setTimeout(() => this.poll(), this.measuring() ? 250 : 2000);
  },
  take(st) {
    this.st = st;
    this.render();
  },
  async send(action, what) {
    // Everything but Stop changes the device: not while locked (checked again here, after any
    // question, since the lock may have come while it was open).
    if (action !== 'abort' && isLocked()) {
      toast(what + ': ' + LOCKED_TEXT, 'error');
      return false;
    }
    this.inflight = true;
    try {
      this.take(await conn.request('calibrate', { action }, { timeout: 4000 }));
      return true;
    } catch (e) {
      const why = e && CAL_REFUSED[e.code];
      if (why) toast(what + ': ' + why, 'error');
      else toastError(e, what);
      return false;
    } finally {
      this.inflight = false;
      this.poll();
    }
  },

  // What has to hold before a start, from the readings and the state (the device checks again).
  checks() {
    const r = store.reading || {};
    const s = store.state || {};
    return [
      ['Limit Scaling on', !!(this.st && this.st.enabled), 'Settings, Advanced, Limit calibration'],
      ['Manual mode', r.runMode === 'MANUAL_CONTROL', 'choose Manual at the top, or press STOP'],
      ['Motor off', r.motor === 0, 'set the speed to 0, or press STOP'],
      ['Device buttons unlocked', !(s.lock && s.lock.locked), 'unlock them on the Device page'],
    ];
  },
  renderChecks() {
    if (!this.checkList) return;
    const list = this.checks();
    clear(this.checkList, list.map(([text, ok, how]) => h('li', { 'data-ok': String(ok), text: (ok ? '✓ ' : '✗ ') + text + (ok ? '' : ': ' + how) })));
    if (this.startBtn) this.startBtn.disabled = !list.every((c) => c[1]);
  },

  render() {
    const s = store.state;
    this.el.hidden = !this.supported() && !(s && s.calScale && s.calScale.enabled);
    if (this.el.hidden || !s) return;
    const cs = s.calScale || {};
    const saved = store.config && store.config.sensitivity_threshold;
    setText(this.tag, !cs.enabled ? 'off' : cs.clench ? 'x' + (cs.scalePermille / 1000).toFixed(2) : 'not calibrated');
    this.tag.dataset.on = String(!!cs.enabled);
    setText(this.summary, !cs.enabled
      ? 'Off: the Arousal Limit is used as set. With it on, a calibration measures how firmly you clench today and scales the limit to match.'
      : cs.clench
        ? 'Your Arousal Limit' + (saved != null ? ' of ' + saved : '') + ' acts as ' + s.threshold + ': the last calibration measured a clench of ' + cs.clench + ' against the reference ' + cs.ref + '.'
        : 'On, but nothing is calibrated yet, so the limit is used as set.');
    if (!this.supported()) {
      clear(this.body, h('p.small.muted', { text: 'To calibrate, choose Calibrate Limit in Edging Settings on the device (manual mode, motor off).' }));
      return;
    }
    const st = this.st;
    const phase = st ? st.phase : 'off';
    if (st && st.scaleRun && (phase === 'rest' || phase === 'squeeze')) return this.renderRun(st);
    if (st && st.scaleRun && phase === 'result' && st.result) return this.renderResult(st);
    if (st && st.scaleRun && phase === 'failed') return this.renderFailed(st);
    this.renderIdle(st, cs);
  },

  buttons(...b) {
    return h('div.row.cal-actions', null, b);
  },
  abortBtn(label) {
    return h('button', { type: 'button', text: label || 'Stop', onclick: (e) => busy(e.currentTarget, () => this.send('abort', 'Stop calibration'), 'Stop') });
  },
  // The stored calibration, from getState calScale (polled), not the settings read at connect.
  cal() {
    return (store.state && store.state.calScale) || {};
  },
  refBtn() {
    if (!this.cal().clench) return null;
    return h('button', { type: 'button', text: 'Set Reference', onclick: () => this.setReference() });
  },

  renderIdle(st, cs) {
    this.checkList = h('ul.cal-checks');
    const pending = st && st.pending;
    this.startBtn = h('button.primary', { type: 'button', text: pending ? 'Starting...' : 'Calibrate', disabled: true,
      onclick: (e) => busy(e.currentTarget, () => this.send('start', 'Calibrate'), 'Calibrate') });
    const other = st && !st.scaleRun && phase_open(st.phase);
    clear(this.body,
      h('p.small.muted', { text: 'Wear it as in a session. 20 s at rest, then three firm clenches, one at a time. The motor stays off. It also shows on the device, where any button stops it.' }),
      this.checkList,
      other ? h('p.small', { text: 'The device shows a Calibrate Limit without Limit Scaling: finish or close it there first.' }) : null,
      this.buttons(this.startBtn, pending ? this.abortBtn('Cancel') : null, cs.enabled ? this.refBtn() : null));
    this.renderChecks();
    if (pending || other) this.startBtn.disabled = true;
  },

  renderRun(st) {
    this.checkList = null;
    this.startBtn = null;
    const secs = Math.ceil((st.remainingMs || 0) / 1000);
    const kids = [];
    if (st.phase === 'rest') {
      const done = Math.max(0, Math.min(1, 1 - (st.remainingMs || 0) / 20000));
      kids.push(h('p.cal-step', { text: '1/3 Rest' }),
        h('p.cal-prompt', { text: 'Stay relaxed, do not clench.' }),
        h('div.meter', { role: 'progressbar', 'aria-label': 'Rest step', 'aria-valuemin': 0, 'aria-valuemax': 100, 'aria-valuenow': Math.round(done * 100) },
          h('div.meter-fill', { style: 'width:' + (done * 100).toFixed(1) + '%' })),
        h('p.small.muted', { text: secs + ' s left' }));
    } else {
      const n = Math.min(3, (st.squeezes || 0) + 1);
      const pr = CAL_PROMPT[st.prompt] || CAL_PROMPT.clench;
      const need = st.riseNeeded || 50;
      const rise = Math.max(0, st.rise || 0);
      const top = Math.max(need * 6, rise);
      const fill = h('div.meter-fill.cal-rise', { style: 'width:' + (rise * 100 / top).toFixed(1) + '%' });
      if (rise >= need) fill.classList.add('on');
      kids.push(h('p.cal-step', { text: '2/3 Clench ' + n + ' of 3' + (st.squeezes ? ' (' + st.squeezes + ' counted)' : '') }),
        h('p.cal-prompt', { 'data-prompt': st.prompt || 'clench', 'aria-live': 'polite', text: pr[0] + (pr[1] ? ': ' + pr[1] : '') }),
        h('div.meter.cal-bar', { role: 'meter', 'aria-label': 'Clench', 'aria-valuemin': 0, 'aria-valuemax': top, 'aria-valuenow': rise },
          fill, h('div.cal-need', { style: 'left:' + (need * 100 / top).toFixed(1) + '%', title: 'counts as a clench from here' })),
        h('p.small.muted', { text: 'Clench ' + rise + ' (counts from ' + need + '). ' + secs + ' s left.' }));
    }
    kids.push(this.buttons(this.abortBtn('Stop')));
    clear(this.body, kids);
  },

  renderResult(st) {
    this.checkList = null;
    this.startBtn = null;
    const r = st.result;
    const c = store.config || {};
    const ref = this.cal().ref;
    const permille = r.scalePermille != null ? r.scalePermille : 1000;
    const limit = c.sensitivity_threshold;
    const held = Math.max(500, Math.min(2000, permille));
    const actsAs = limit != null ? Math.max(1, Math.round((limit * held) / 1000)) : null;
    const ok = !r.reject;
    const rows = [
      ['Scale', 'x' + (permille / 1000).toFixed(2)],
      ok && actsAs != null ? ['Limit', limit + ' acts as ' + actsAs] : null,
      ['Clench', r.squeeze + (ref ? ', reference ' + ref : ' (becomes the reference)')],
      ['Clenches', r.smallest + ' to ' + r.largest],
      ['Rest', r.rest + ', noise ' + r.noise],
      ['Highest reading', r.maxReading + ' of 4095'],
    ].filter(Boolean);
    const table = h('dl.cal-result', null, rows.map(([k, v]) => [h('dt', { text: k }), h('dd', { text: v })]).flat());
    const kids = [h('p.cal-step', { text: '3/3 Result' }), table];
    if (!ok) {
      kids.push(h('p.cal-reject', { role: 'alert', text: 'Not used: ' + (CAL_REJECT[r.reject] || r.reject) + ' Nothing was changed.' }));
      kids.push(this.buttons(h('button.primary', { type: 'button', text: 'Try again', onclick: (e) => busy(e.currentTarget, () => this.send('start', 'Calibrate'), 'Calibrate') }), this.abortBtn('Close')));
    } else if (r.applied) {
      kids.push(h('p.cal-ok', { text: '✓ Applied and saved.' }));
      kids.push(this.buttons(this.abortBtn('Close'), this.refBtn()));
    } else {
      kids.push(h('p.small.muted', { text: 'Nothing is stored until you apply it (APPLY on the device does the same).' }));
      kids.push(this.buttons(h('button.primary', { type: 'button', text: 'Apply', onclick: () => this.apply(r, limit, actsAs) }), this.abortBtn('Discard')));
    }
    clear(this.body, kids);
  },

  renderFailed(st) {
    this.checkList = null;
    this.startBtn = null;
    clear(this.body,
      h('p.cal-reject', { role: 'alert', text: 'Calibration stopped: ' + (CAL_FAIL[st.failure] || st.failure || 'unknown reason') + ' Nothing was changed.' }),
      this.buttons(h('button.primary', { type: 'button', text: 'Try again', onclick: (e) => busy(e.currentTarget, () => this.send('start', 'Calibrate'), 'Calibrate') }), this.abortBtn('Close')));
  },

  async apply(r, limit, actsAs) {
    const go = await confirmDialog('Apply this calibration?',
      'The device stores clench ' + r.squeeze + ', rest ' + r.rest + ' and noise ' + r.noise + ', and saves.' +
      (actsAs != null ? ' Your Arousal Limit of ' + limit + ' then acts as ' + actsAs + '.' : ''), 'Apply');
    if (go && (await this.send('apply', 'Apply'))) await this.refresh();
  },
  // After apply or setReference: the scale and the stored values, which the device saves.
  async refresh() {
    await sleep(400);
    await refreshState().catch(() => undefined);
    await refreshConfig().catch(() => undefined);
  },
  async setReference() {
    const go = await confirmDialog('Set Reference?',
      'Makes the last calibration\'s clench (' + this.cal().clench + ') the reference, so the scale is x1.00 from now on and your Arousal Limit acts as set. Do this after you have set the limit for how firmly you clench now.', 'Set Reference');
    if (!go) return;
    if (!(await this.send('setReference', 'Set Reference'))) return;
    await this.refresh();
    toast('Reference set: the scale is x1.00.', 'ok');
  },
};

// A Calibrate Limit without Limit Scaling (the motor check) is open on the device.
function phase_open(p) {
  return p === 'ready' || p === 'rest' || p === 'squeeze' || p === 'motorAsk' || p === 'motorRun' || p === 'result' || p === 'failed';
}
