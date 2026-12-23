// calibrate.js: Calibrate Limit from this page, through the calibrate command: with Limit Scaling
// the pressure calibration, without it the plain one, which suggests an Arousal Limit (firmware
// with the feature calibrateLimit). The device runs it and shows it on its own screen; this card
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
  aborted: 'Stopped from a web page or app.',
  too_fast: 'The clenches came too fast. One at a time, at least 2 s apart.',
};

const CAL_REJECT = {
  clipped: 'a clench reached the top of the sensor. Let a little air out and try again.',
  small: 'the clenches were too small (under 50). Clench firmly.',
  noisy: 'there was too much movement at rest for the size of the clench. Keep still for the first 20 s.',
  uneven: 'the largest clench was more than twice the smallest. Clench the same way each time.',
  out_of_range: 'the adjustment would be more than double or less than half. If the plug or its inflation changed a lot, tune your Arousal Limit again, then Make this my reference.',
};

// The "!" lines of the device's result (Calibrate Limit without Limit Scaling).
const CAL_WARN = {
  not_counted: 'Your clenches do not count: they are under Arousal Peak Min. The motor would never stop. Lower that setting first.',
  near_ceiling: 'The sensor is near its top. Let a little air out.',
  noise_high: 'The reading is unsteady for this limit.',
  detector_busy: 'The orgasm detector did not settle at rest.',
};

const CAL_REFUSED = {
  cal_disabled: 'Limit Scaling is off.',
  cal_enabled: 'Limit Scaling is on.',
  no_readings: 'The pressure sensor gives no readings.',
  not_manual: 'Switch to manual mode first.',
  motor_on: 'Turn the motor off first.',
  locked: 'The device buttons are locked.',
  installing: 'A plugin is being installed.',
  updating: 'An update is running.',
  no_result: 'There is no result to use (it was rejected, used, or closed).',
  no_calibration: 'Nothing is calibrated yet.',
};

const CAL_PROMPT = {
  clench: ['Clench now', 'once, firmly, then let go.'],
  hold: ['Clench firmly', 'then let go.'],
  relax: ['Relax', 'and wait for the next one.'],
  tooFast: ['Too fast. Relax', 'one clench at a time, 2 s apart.'],
};

// "2 % lower" / "2 % higher" / "none": what an adjustment (permille, 1000 = x1) does to the limit.
function calDirection(permille) {
  const pct = Math.round(Math.abs(permille - 1000) / 10);
  if (permille === 1000 || !pct) return permille === 1000 ? 'none' : 'under 1 % ' + (permille < 1000 ? 'lower' : 'higher');
  return pct + ' % ' + (permille < 1000 ? 'lower' : 'higher');
}

const calib = {
  st: null, // last calibrate status
  timer: 0,
  inflight: false,
  build() {
    this.tag = h('span.tag', { 'data-on': 'true' });
    this.summary = h('p');
    this.body = h('div.cal');
    this.el = h('details.group', { hidden: true, id: 'cal-card' },
      h('summary', null, 'Calibrate Limit ', this.tag), h('div.body', null, this.summary, lockHint(), (this.fs = h('fieldset.plain', null, this.body))));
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
  // The device can run it without Limit Scaling, and that is off: what a start here does.
  canPlain() {
    return this.supported() && store.info.features.includes('calibrateLimit');
  },
  plain() {
    return this.canPlain() && !this.scaling();
  },
  // Limit Scaling is on: by the status while the card is open, which is newer than getState.
  scaling() {
    return !!(this.st && this.watching() ? this.st.enabled : this.cal().enabled);
  },
  start(e) {
    return busy(e.currentTarget, () => this.send('start', 'Calibrate', this.plain() ? { plain: true } : null), 'Calibrate');
  },
  measuring() {
    const p = this.st && this.st.phase;
    return p === 'rest' || p === 'squeeze' || p === 'motorRun' || !!(this.st && this.st.pending);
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
  async send(action, what, more) {
    // Everything but Stop changes the device: not while locked (checked again here, after any
    // question, since the lock may have come while it was open).
    if (action !== 'abort' && isLocked()) {
      toast(what + ': ' + LOCKED_TEXT, 'error');
      return false;
    }
    this.inflight = true;
    try {
      this.take(await conn.request('calibrate', Object.assign({ action }, more), { timeout: 4000 }));
      return true;
    } catch (e) {
      const why = e && CAL_REFUSED[e.code];
      if (why) toast(what + ': ' + why, 'error');
      else toastError(e, what);
      // Limit Scaling was turned on or off since the page last heard.
      if (e && (e.code === 'cal_enabled' || e.code === 'cal_disabled')) refreshState();
      return false;
    } finally {
      this.inflight = false;
      this.poll();
    }
  },

  // The views below are polled: each is built once and then only its texts and the bar change, so
  // its buttons stay (renew).

  // What has to hold before a start, from the readings and the state (the device checks again).
  // Only what does not hold yet is shown (style.css).
  checks() {
    const r = store.reading || {};
    const s = store.state || {};
    return [
      this.canPlain() ? ['Pressure readings', !s.sensorFault, 'check the sensor']
        : ['Limit Scaling on', !!(this.st && this.st.enabled), 'in Settings, Advanced: Edging Settings, Sensor & Scaling'],
      ['Manual mode', r.runMode === 'MANUAL_CONTROL', 'choose Manual or press STOP'],
      ['Motor off', r.motor === 0, 'set the speed to 0 or press STOP'],
      ['Device buttons unlocked', !(s.lock && s.lock.locked), 'unlock on the Device page'],
    ];
  },
  renderChecks() {
    if (!this.checkList) return;
    const list = this.checks();
    renew(this.checkList, String(list.map((c) => c[1])), () => list.map(([text, ok, how]) => h('li', { 'data-ok': String(ok), text: (ok ? '✓ ' : '✗ ') + text + (ok ? '' : ': ' + how) })));
    this.startBtn.disabled = this.blocked || !!this.startBtn.dataset.busy || !list.every((c) => c[1]);
  },

  render() {
    const s = store.state;
    this.el.hidden = !this.supported() && !(s && s.calScale && s.calScale.enabled);
    if (this.el.hidden || !s) return;
    const cs = s.calScale || {};
    const on = this.scaling();
    const saved = store.config && store.config.sensitivity_threshold;
    this.tag.hidden = !on;
    setText(this.tag, 'Limit Scaling ' + (cs.clench ? 'x' + (cs.scalePermille / 1000).toFixed(2) : 'not calibrated'));
    setText(this.summary, !on
      ? !this.canPlain() ? 'Adjusts your Arousal Limit to today\'s clench.'
        : 'Suggests an Arousal Limit from your clenches' + (s.threshold != null ? ' (now ' + s.threshold + ').' : '.')
      : cs.clench
        ? this.summaryText(saved, s.threshold, cs)
        : 'Your limit is used as set until you calibrate.');
    // While the device measures, and on its result or failure, the steps are what matters (and the
    // result lists the same figures): the summary is not shown then.
    const st = this.st;
    // Not a run yet: the page just opened on the device, or a start that failed at once.
    this.fresh = !!st && !st.scaleRun && (st.enabled || this.canPlain()) && (st.phase === 'ready' || st.phase === 'failed');
    const phase = st && (st.scaleRun || this.canPlain() || (this.fresh && st.phase === 'failed')) && this.supported() ? st.phase : 'off';
    const view = phase === 'rest' || phase === 'squeeze' || phase === 'motorAsk' || phase === 'motorRun' ? 'Run'
      : phase === 'result' && st.result ? (st.scaleRun ? 'Result' : 'Limit') : phase === 'failed' ? 'Failed' : '';
    this.summary.hidden = !!view;
    if (!this.supported()) {
      renew(this.body, 'device', () => h('p.small.muted', { text: 'Calibrate on the device: Edging Settings > Calibrate Limit.' }));
      return;
    }
    if (view) return this['render' + view](st);
    this.renderIdle(st, cs);
  },

  // "Your limit of 200 works as 196: clench 294, 2 % weaker than your reference (300)."
  summaryText(saved, inUse, cs) {
    const p = cs.scalePermille != null ? cs.scalePermille : 1000;
    const lim = 'Your limit' + (saved != null ? ' of ' + saved : '');
    if (p === 1000) return lim + ' works as set: clench ' + cs.clench + ' matches your reference.';
    const pct = Math.round(Math.abs(p - 1000) / 10);
    return lim + ' works as ' + inUse + ': clench ' + cs.clench + ', ' + (pct ? pct + ' %' : 'slightly') + ' ' + (p < 1000 ? 'weaker' : 'stronger') +
      ' than your reference (' + cs.ref + ').';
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
    return h('button', { type: 'button', text: 'Make this my reference', onclick: () => this.setReference() });
  },

  renderIdle(st, cs) {
    const pending = !!(st && st.pending);
    const other = !!st && !st.scaleRun && !this.fresh && !this.canPlain() && phase_open(st.phase);
    const ref = this.scaling() && !!cs.clench;
    const plain = this.plain();
    const only = !this.scaling() && !plain; // firmware that runs it without Limit Scaling on its own screen only
    this.blocked = pending || other;
    renew(this.body, 'idle' + [pending, other, ref, plain, only], () => {
      this.checkList = h('ul.cal-checks');
      this.startBtn = h('button.primary', { type: 'button', text: pending ? 'Starting...' : 'Calibrate', disabled: true,
        onclick: (e) => this.start(e) });
      return [only ? h('p.small', { text: 'With Limit Scaling off, calibrate on the device: Edging Settings > Calibrate Limit.' })
        : h('p.small.muted', { text: 'Stay still for ' + (plain ? 8 : 20) + ' s, then clench firmly three times.' }),
        this.checkList,
        other ? h('p.small', { text: 'The device shows a Calibrate Limit without Limit Scaling: finish or close it there first.' }) : null,
        this.buttons(this.startBtn, pending ? this.abortBtn('Cancel') : null, ref ? this.refBtn() : null)];
    });
    this.renderChecks();
  },

  renderRun(st) {
    this.checkList = null;
    if (st.phase === 'motorAsk' || st.phase === 'motorRun') return this.renderMotor(st);
    const rest = st.phase === 'rest';
    renew(this.body, 'run' + st.phase, () => {
      const v = (this.run = { step: h('p.cal-step'), head: h('b'), tail: h('span'), fill: h('div.meter-fill' + (rest ? '' : '.cal-rise')), left: h('p.small.muted') });
      // What to do now, large, and the rest of it under that, small: two lines whatever the prompt,
      // so the bar and Stop below do not move when it changes.
      v.prompt = h('p.cal-prompt', { 'aria-live': 'polite' }, v.head, ' ', v.tail);
      v.need = rest ? null : h('div.cal-need', { title: 'counts as a clench from here' });
      v.bar = h('div.meter' + (rest ? '' : '.cal-bar'), { role: rest ? 'progressbar' : 'meter', 'aria-label': rest ? 'Rest step' : 'Clench', 'aria-valuemin': 0 }, v.fill, v.need);
      return [v.step, v.prompt, v.bar, v.left, this.buttons(this.abortBtn('Stop'))];
    });
    const v = this.run;
    const secs = Math.ceil((st.remainingMs || 0) / 1000);
    const bar = (now, top) => {
      v.fill.style.width = ((now * 100) / top).toFixed(1) + '%';
      v.bar.setAttribute('aria-valuemax', top);
      v.bar.setAttribute('aria-valuenow', now);
    };
    let pr = ['Stay relaxed', 'do not clench.'];
    if (rest) {
      setText(v.step, '1/3 Rest');
      bar(Math.round(100 * clamp(1 - (st.remainingMs || 0) / (st.scaleRun ? 20000 : 8000), 0, 1)), 100);
      setText(v.left, secs + ' s left');
    } else {
      // Without Limit Scaling the device says one thing throughout.
      pr = CAL_PROMPT[st.prompt] || CAL_PROMPT.hold;
      const need = st.riseNeeded || 50;
      const rise = Math.max(0, st.rise || 0);
      const top = Math.max(need * 6, rise);
      setText(v.step, '2/3 Clench ' + Math.min(3, (st.squeezes || 0) + 1) + ' of 3');
      bar(rise, top);
      v.fill.classList.toggle('on', rise >= need);
      v.need.style.left = ((need * 100) / top).toFixed(1) + '%';
      setText(v.left, 'Clench ' + rise + ', counts from ' + need + ' \u00b7 ' + secs + ' s left');
    }
    v.prompt.dataset.prompt = rest ? '' : st.prompt || 'hold';
    setText(v.head, pr[0]);
    setText(v.tail, pr[1]);
  },

  // The motor check of a run started on the device: it is answered there, never from here.
  renderMotor(st) {
    const runs = st.phase === 'motorRun';
    renew(this.body, 'run' + st.phase, () => [
      h('p.cal-step', { text: '3/3 Motor check' }),
      h('p.cal-prompt', { 'aria-live': 'polite' }, h('b', { text: runs ? 'The motor runs for 3 s' : 'Go on at the device' }), ' ', h('span', { text: runs ? 'any button there stops it.' : 'RUN or SKIP.' })),
      this.buttons(this.abortBtn('Stop'))]);
  },

  // The result without Limit Scaling: a suggested limit. Apply is what APPLY on the device is.
  renderLimit(st) {
    this.checkList = null;
    const r = st.result;
    const scaling = this.scaling();
    renew(this.body, 'limit' + JSON.stringify([r, scaling]), () => {
      const same = r.suggested === r.limit;
      const warn = (r.warnings || []).map((w) => h('p.cal-reject', { role: 'alert', text: CAL_WARN[w] || w }));
      const kids = [h('p.cal-step', { text: '3/3 Result' }),
        h('p.cal-prompt', null, h('b', { text: 'Suggested limit ' + r.suggested }), ' ', h('span', { text: same ? 'the same as now' : '(now ' + r.limit + ')' })),
        warn, h('p.small.muted', { text: 'Your clench ' + r.squeeze + ' \u00b7 rest ' + r.rest + ' \u00b7 noise ' + r.noise })];
      if (scaling) kids.push(h('p.cal-reject', { text: 'Limit Scaling was turned on since: calibrate again.' }));
      if (scaling || same) return [...kids, this.buttons(this.abortBtn('Close'))];
      const go = h('button.primary', { type: 'button', text: 'Apply', onclick: (e) => busy(e.currentTarget, () => this.applyLimit(r.suggested), 'Apply') });
      // As on the device: a click meant for Stop, in the same place a moment ago, is not Apply.
      go.disabled = true;
      setTimeout(() => (go.disabled = false), 700);
      return [...kids, this.buttons(go, this.abortBtn('Discard'))];
    });
  },
  async applyLimit(limit) {
    if (!(await this.send('apply', 'Apply', { limit }))) return;
    await this.refresh();
    const now = store.config && store.config.sensitivity_threshold;
    if (now === limit) this.done('Arousal Limit set to ' + limit);
    else toast('The Arousal Limit is ' + now + ', not ' + limit + '.', 'warn');
  },

  renderResult(st) {
    this.checkList = null;
    const c = this.cal();
    const limit = store.config && store.config.sensitivity_threshold;
    renew(this.body, 'result' + JSON.stringify([st.result, c.ref, !!c.clench, limit, store.notSaved]), () => this.resultView(st.result, limit));
  },
  resultView(r, limit) {
    const ref = this.cal().ref;
    const permille = r.scalePermille != null ? r.scalePermille : 1000;
    const held = Math.max(500, Math.min(2000, permille));
    const actsAs = limit != null ? Math.max(1, Math.round((limit * held) / 1000)) : null;
    const ok = !r.reject;
    const dl = (rows) => h('dl.cal-result', null, rows.filter(Boolean).map(([k, v]) => [h('dt', { text: k }), h('dd', { text: v })]).flat());
    const main = dl([
      ['Today\'s clench', r.squeeze + (ref ? ' (reference ' + ref + ')' : ' (becomes your reference)')],
      ['Adjustment', 'x' + (permille / 1000).toFixed(2) + ' (' + calDirection(permille) + ')'],
      ok && actsAs != null ? ['Your limit', actsAs === limit ? limit + ', works as set' : limit + ' → works as ' + actsAs] : null,
    ]);
    const details = dl([
      ['Clench range', r.smallest + ' to ' + r.largest],
      ['Rest', r.rest + ', noise ' + r.noise],
      ['Highest reading', r.maxReading + ' of 4095'],
    ]);
    // The device's other values fold away; the fold stays as it was left across the polls.
    const more = h('details.fhelp.cal-more', { open: !!this.moreOpen }, h('summary', { text: 'Details' }), details);
    more.addEventListener('toggle', () => (this.moreOpen = more.open));
    const kids = [h('p.cal-step', { text: '3/3 Result' }), main, more];
    if (!ok) {
      kids.push(h('p.cal-reject', { role: 'alert', text: 'Not used: ' + (CAL_REJECT[r.reject] || r.reject) + ' Nothing was changed.' }));
      kids.push(this.buttons(h('button.primary', { type: 'button', text: 'Try again', onclick: (e) => this.start(e) }), this.abortBtn('Close')));
    } else if (r.applied) {
      kids.push(h('p.cal-ok', { text: store.notSaved ? '✓ Applied, but not saved: ' + NOT_SAVED[store.notSaved] + '.' : '✓ Applied and saved.' }));
      kids.push(this.buttons(this.abortBtn('Close'), this.refBtn()));
    } else {
      kids.push(this.buttons(h('button.primary', { type: 'button', text: 'Use this adjustment', onclick: () => this.apply(r, limit, actsAs) }), this.abortBtn('Discard')));
    }
    return kids;
  },

  renderFailed(st) {
    this.checkList = null;
    renew(this.body, 'failed' + st.failure, () => [
      h('p.cal-reject', { role: 'alert', text: 'Calibration stopped: ' + (CAL_FAIL[st.failure] || st.failure || 'unknown reason') + ' Nothing was changed.' }),
      this.buttons(h('button.primary', { type: 'button', text: 'Try again', onclick: (e) => this.start(e) }), this.abortBtn('Close'))]);
  },

  async apply(r, limit, actsAs) {
    const go = await confirmDialog('Use this adjustment?',
      'The device saves today\'s clench (' + r.squeeze + ').' +
      (actsAs != null ? ' Your Arousal Limit of ' + limit + (actsAs === limit ? ' then works as set.' : ' then works as ' + actsAs + '.') : ''), 'Use this adjustment');
    if (!go || !(await this.send('apply', 'Use this adjustment'))) return;
    // The device closes its result at once: said here.
    await this.refresh();
    this.done('Adjustment in use' + (actsAs != null ? ': your limit works as ' + (actsAs === limit ? 'set' : actsAs) : ''));
  },
  // After apply or setReference: the scale and the stored values, which the device saves.
  async refresh() {
    await sleep(400);
    await refreshState().catch(() => undefined);
    await refreshConfig().catch(() => undefined);
  },
  done(text) {
    toast(text + (store.notSaved ? ', but not saved: ' + notSavedText() : '.'), store.notSaved ? 'warn' : 'ok', 6000);
  },
  async setReference() {
    const saved = store.config && store.config.sensitivity_threshold;
    const go = await confirmDialog('Make this my reference?',
      'Today\'s clench (' + this.cal().clench + ') becomes your reference' + (saved != null ? ', and your limit of ' + saved + ' works as set' : '') +
      '. Do this right after tuning your Arousal Limit.', 'Make this my reference');
    if (!go) return;
    if (!(await this.send('setReference', 'Make this my reference'))) return;
    await this.refresh();
    this.done('Reference set: your limit works as set');
  },
};

// A Calibrate Limit without Limit Scaling (the motor check) is open on the device.
function phase_open(p) {
  return p === 'ready' || p === 'rest' || p === 'squeeze' || p === 'motorAsk' || p === 'motorRun' || p === 'result' || p === 'failed';
}
