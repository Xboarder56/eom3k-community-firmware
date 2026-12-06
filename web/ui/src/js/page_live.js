// page_live.js: arousal against the limit, motor, mode, denials, detection, and the chart.

const DETECT_NAMES = { IDLE: 'Resting', SUSTAINED: 'Clench', RHYTHMIC: 'Rhythm', DETECTED: 'Orgasm reported' };

const EVENT_TEXT = {
  orgasm_denial: (e) => 'Denial' + (e.reason === 'earlyStop' ? ' (early stop)' : '') + ' at arousal ' + e.value,
  orgasm_permit: (e) => 'Permit at arousal ' + e.value,
  edge_start: (e) => 'Clench started (edge) at arousal ' + e.value,
  orgasm_start: (e) => 'Orgasm detected at arousal ' + e.value,
  mode_set: (e) => 'Mode: ' + modeName(e.runMode || ['MANUAL_CONTROL', 'AUTOMAITC_CONTROL', 'PLUGIN_CONTROL'][e.value]),
  lock_changed: (e) => (e.locked || e.value ? 'Device buttons locked' + (e.reason ? ': ' + e.reason : '') : 'Device buttons unlocked'),
  config_changed: () => 'Settings changed',
  mark: (e) => 'Mark ' + e.value + (e.recording ? '' : ' (no recording running)'),
  plugin_installed: (e) => 'Plugin installed: ' + (e.plugin || '') + (e.version ? ' ' + e.version : ''),
  device_connect: (e) => 'Accessory connected: ' + (e.device || ''),
  device_disconnect: (e) => 'Accessory disconnected: ' + (e.device || ''),
};

const EVENT_MARK = { orgasm_denial: 'D', orgasm_start: 'O', edge_start: 'E' };

function eventText(e) {
  const f = EVENT_TEXT[e.name];
  return f ? f(e) : String(e.name);
}

const pageLive = {
  id: 'live',
  title: 'Live',
  icon: 'live',
  build(fs) {
    const v = (this.v = {});
    const stat = (k, label) => h('div.card.stat', null, h('div.stat-l', { text: label }), (v[k] = h('div.stat-v', { text: '-' })), (v[k + 'S'] = h('div.stat-s')));
    const choose = (opts, cur, on) => h('select', { onchange: (e) => on(Number(e.target.value)), 'aria-label': opts.label },
      opts.map((o) => h('option', { value: o[0], text: o[1], selected: o[0] === cur })));
    const win = [[15000, '15 s'], [30000, '30 s'], [60000, '60 s']];
    win.label = 'Chart time span';
    const rates = [[5, '5/s'], [10, '10/s'], [20, '20/s'], [30, '30/s']];
    rates.label = 'Readings per second';
    this.meter = h('div.meter-fill');
    this.canvas = h('canvas.chart', { role: 'img', 'aria-label': 'Chart of arousal, the limit, pressure and motor speed' });
    this.chart = new LiveChart(this.canvas);
    this.events = h('ul.events');
    this.note = h('p.small.muted');
    this.limitNote = h('p.small.muted');
    this.infl = h('p.infl', { hidden: true, 'aria-live': 'polite' });
    this.sessionCard = h('div.card', { hidden: true });
    this.rateSel = choose(rates, readingsHz(), (x) => setReadingsHz(x, true));
    const key = (c, t) => h('span', null, h('i', { style: 'background:var(' + c + ')' }), t);
    add(fs,
      h('div.card.hero', null,
        h('div.row', null, h('div.stat-l.grow', { text: 'Arousal' }), (v.mode = h('span.tag', { text: '-' }))),
        h('div.big', null, (v.arousal = h('span', { text: '-' })), h('span.of', null, ' / ', (v.limit = h('span', { text: '-' })), ' limit')),
        h('div.meter', null, this.meter),
        this.infl,
        this.limitNote),
      h('div.grid.stats', null, stat('motor', 'Motor'), stat('denials', 'Denials'), stat('detect', 'Orgasm detection'), stat('pressure', 'Pressure')),
      this.sessionCard,
      h('div.card', null,
        h('div.row', null,
          h('h2.grow', { text: 'Chart' }),
          choose(win, this.chart.windowMs, (x) => {
            this.chart.windowMs = x;
            store_put('chartWindow', x);
            this.chart.redraw();
          }),
          this.rateSel),
        this.canvas,
        h('div.legend', null, key('--c-arousal', 'arousal'), key('--c-limit', 'limit'), key('--c-pressure', 'pressure (own scale)'), key('--c-motor', 'motor'),
          key('--c-event', 'D denial'), key('--c-orgasm', 'O orgasm')),
        this.note),
      h('div.card', null, h('h2', { text: 'Events' }), this.events));
    store.on('reading', (r) => this.reading(r));
    store.on('event', (e) => this.event(e));
    store.on('state', (s) => this.stateNote(s));
    this.renderSession();
  },
  show() {
    this.chart.visible = true;
    this.chart.redraw();
    this.renderEvents();
    this.renderSession();
  },
  hide() {
    this.chart.visible = false;
  },
  reading(r) {
    const v = this.v;
    const limit = r.threshold != null ? r.threshold : store.config && store.config.sensitivity_threshold;
    setText(v.arousal, r.arousal);
    setText(v.limit, limit != null ? limit : '-');
    const pct = limit ? Math.min(100, (r.arousal / limit) * 100) : 0;
    this.meter.style.width = pct.toFixed(1) + '%';
    this.meter.classList.toggle('over', !!limit && r.arousal >= limit);
    setText(v.motor, Math.round((r.motor / 255) * 100) + '%');
    setText(v.motorS, r.motor + ' of 255');
    let mode = modeName(r.runMode);
    if (r.stopLatched) mode = 'Stopped, held';
    else if (r.runMode === 'AUTOMAITC_CONTROL') mode += r.ctl === 'cooldown' ? ': cooldown, ' + fmtMs(r.ctlLeftMs) + ' left' : r.ctl === 'resuming' ? ': resuming' : ': running';
    setText(v.mode, mode);
    v.mode.dataset.on = String(r.runMode !== 'MANUAL_CONTROL');
    const armed = store.config ? store.config.od_detection_armed !== false : true;
    setText(v.detect, DETECT_NAMES[r.detectState] || r.detectState || '-');
    let ds = '';
    if (r.detectState === 'SUSTAINED') ds = 'clench ' + fmtMs(r.detectSustainedMs);
    else if (r.detectState === 'RHYTHMIC') ds = r.detectPeakCount + ' peaks, ' + fmtMs(r.detectLastIntervalMs) + ' apart';
    else if (r.detectState === 'DETECTED') ds = 'by ' + (r.detectMode === 'R' ? 'rhythm' : 'long clench');
    if (!armed) ds = (ds ? ds + '; ' : '') + 'not armed (no reports)';
    setText(v.detectS, ds);
    setText(v.pressure, r.pressure);
    setText(v.pressureS, typeof r.detectBaseline === 'number' ? Math.max(0, r.pressure - r.detectBaseline) + ' above rest (' + r.detectBaseline + ')' : '');
    this.chart.push(r);
    const had = !!session.cur;
    session.feed(r);
    // One count of denials on the page: the session's (as in its card) while one runs, the
    // device's own (since it started or was reset) otherwise.
    const c = session.cur;
    setText(v.denials, c ? c.denials : r.denials);
    setText(v.denialsS, c ? (c.joined ? 'since this page joined' : 'this session') + '; ' + r.denials + ' since start-up' : 'since start-up or a reset');
    // Once a second while one runs, and when one starts or ends.
    const sec = Math.floor(r.at / 1000);
    if (had !== !!session.cur || (session.cur && sec !== this.sessionSec)) {
      this.sessionSec = sec;
      if (onPage('live')) this.renderSession();
    }
  },
  renderSession() {
    const c = session.cur;
    const s = c ? session.summary(c) : session.last;
    this.sessionCard.hidden = !s;
    if (!s) return;
    let title = 'This session';
    let note = s.joined ? 'Counted since this page first saw it; it had already begun.' : '';
    if (!c) {
      const d = new Date(s.endedAt);
      const today = new Date().toDateString() === d.toDateString();
      title = 'Last session';
      note = 'Ended ' + (today ? 'today' : d.toLocaleDateString()) + ' at ' + pad2(d.getHours()) + ':' + pad2(d.getMinutes()) + (s.joined ? '; this page joined it part-way' : '') + '. Counted by this page while it was open.';
    }
    clear(this.sessionCard,
      h('div.row', null, h('h2.grow', { text: title }),
        c ? h('span.tag', { 'data-on': 'true', text: modeName(s.mode) }) : h('button.small', { type: 'button', text: 'Forget', onclick: () => {
          session.forget();
          this.renderSession();
        } })),
      h('dl.facts', null, sessionFacts(s, !!c).map((f) => h('div', null, h('dt', { text: f[0] }), h('dd', { text: f[1] })))),
      note ? h('p.small.muted', { text: note }) : null);
  },
  event(e) {
    const m = e.name === 'mark' ? 'M' + e.value : EVENT_MARK[e.name];
    if (m && typeof e.millis === 'number') this.chart.mark(e.millis, m);
    if (onPage('live')) this.renderEvents();
  },
  renderEvents() {
    const list = store.events.slice(0, 12).map((e) => {
      const d = new Date(e.at);
      return h('li', null, h('span.muted', { text: pad2(d.getHours()) + ':' + pad2(d.getMinutes()) + ':' + pad2(d.getSeconds()) + '  ' }), eventText(e));
    });
    clear(this.events, list.length ? list : h('li.muted', { text: 'None yet.' }));
  },
  // Inflation check (getState inflation, firmware 2.1.1-dev.17): the at-rest pressure against the
  // target. Absent on older firmware: nothing shown.
  renderInflation(f) {
    const el = this.infl;
    el.hidden = !f || (f.percent == null && !f.target);
    if (el.hidden) return;
    const pc = f.percent == null ? '-' : f.percent + '%';
    const t = ' (target ' + f.target + '%)';
    const txt = {
      ok: '\u2713 Inflation ' + pc + ': on target' + t,
      low: '\u2191 Inflation ' + pc + ': inflate a little' + t,
      high: '\u2193 Inflation ' + pc + ': let a little air out' + t,
      motor: 'Inflation ' + (f.percent == null ? 'not read yet' : pc + ' before the motor ran') + ': read with the motor off' + (f.target ? t : ''),
    }[f.status] || 'Inflation ' + pc + ' at rest (no target set)';
    setText(el, txt);
    el.dataset.status = f.status || 'off';
  },
  stateNote(s) {
    this.renderInflation(s.inflation);
    // Why the limit in use is not the Arousal Limit as set: Limit Scaling, or a plugin's offset.
    // Both figures come from the device (getState and the reading just before it).
    const r = store.reading;
    const cs = s.calScale;
    const lim = [];
    if (cs && cs.enabled && cs.scalePermille !== 1000 && s.threshold != null) lim.push('Limit Scaling x' + (cs.scalePermille / 1000).toFixed(2) + ' makes it ' + s.threshold);
    if (r && r.threshold != null && s.threshold != null && r.threshold !== s.threshold && performance.now() - r.at < 1500) {
      lim.push('a plugin has moved it by ' + (r.threshold > s.threshold ? '+' : '') + (r.threshold - s.threshold));
    }
    setText(this.limitNote, lim.length ? 'Arousal Limit as set: ' + (store.config && store.config.sensitivity_threshold != null ? store.config.sensitivity_threshold : '?') + '. ' + lim.join('; ') + '.' : '');
    const parts = [];
    if (s.readingsDropped) parts.push(s.readingsDropped + ' readings dropped on this connection (the network was behind)');
    if (s.clients > 2) parts.push(s.clients + ' connections open; the device has four');
    setText(this.note, parts.join('. '));
  },
};

pages.push(pageLive);
