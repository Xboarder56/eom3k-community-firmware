// page_live.js: arousal against the limit (the ring), the motor, the round and the stops, the
// controls (live_control.js: mode with its state, motor speed, Finish), quick settings, the chart
// of the last minutes, detection, Limit Scaling (calibrate.js), the last session, events.

const DETECT_NAMES = { IDLE: 'Resting', SUSTAINED: 'Clench', RHYTHMIC: 'Rhythm', DETECTED: 'Orgasm reported' };

const EVENT_TEXT = {
  orgasm_denial: (e) => 'Denial' + (e.reason === 'earlyStop' ? ' (early stop)' : '') + ' at arousal ' + e.value,
  orgasm_permit: (e) => 'Permit at arousal ' + e.value,
  edge_start: (e) => 'Clench started (edge) at arousal ' + e.value,
  orgasm_start: (e) => 'Orgasm detected at arousal ' + e.value,
  mode_set: (e) => 'Mode: ' + modeName(e.runMode || ['MANUAL_CONTROL', 'AUTOMAITC_CONTROL', 'PLUGIN_CONTROL'][e.value]),
  lock_changed: (e) => (e.locked || e.value ? 'Device buttons locked' + (e.reason ? ': ' + e.reason : '') : 'Device buttons unlocked'),
  config_changed: () => 'Settings changed',
  user_stop: (e) => 'STOP' + (e.source === 'button' ? ' (button on the device)' : e.source === 'remote' ? ' (a web page or app)'
    : e.source === 'link' ? ' (by the device: the phone link went quiet or was lost)' : ''),
  mark: (e) => 'Mark ' + e.value + (e.recording ? '' : ' (no recording running)'),
  plugin_installed: (e) => 'Plugin installed: ' + (e.plugin || '') + (e.version ? ' ' + e.version : ''),
  device_connect: (e) => 'Accessory connected: ' + (e.device || ''),
  device_disconnect: (e) => 'Accessory disconnected: ' + (e.device || ''),
};

function eventText(e) {
  const f = EVENT_TEXT[e.name];
  return f ? f(e) : String(e.name);
}

// The chart windows; the 30 s one asks the device for 30 readings a second (app.js wantHz).
const LIVE_WINDOWS = [[30000, 'Last 30 s', '30 s'], [120000, '2 min', '2 min'], [300000, '5 min', '5 min']];

const pageLive = {
  id: 'live',
  title: 'Live',
  icon: 'live',
  build(fs) {
    const v = (this.v = {});
    const stat = (k, label) => h('div.card.stat', null, h('div.stat-l', { text: label }), (v[k] = h('div.stat-v', { text: '-' })), (v[k + 'S'] = h('div.stat-s')));
    const hs = (k, label) => h('div.hs', null, h('div.stat-l', { text: label }), (v[k] = h('div.hs-v', { text: '-' })), (v[k + 'S'] = h('div.stat-s')));
    const svg = (tag, a) => {
      const e = document.createElementNS('http://www.w3.org/2000/svg', tag);
      for (const k in a) e.setAttribute(k, a[k]);
      return e;
    };
    this.arc = svg('circle', { cx: 60, cy: 60, r: 50, class: 'ring-v', 'stroke-dasharray': '314.16', 'stroke-dashoffset': '314.16', transform: 'rotate(-90 60 60)' });
    const ringSvg = svg('svg', { viewBox: '0 0 120 120', 'aria-hidden': 'true' });
    // The session's highest arousal so far: a tick across the track (its figure in the tooltip).
    this.peakTick = svg('line', { x1: 60, y1: 4.5, x2: 60, y2: 15.5, class: 'ring-p', style: 'display:none' });
    ringSvg.append(svg('circle', { cx: 60, cy: 60, r: 50, class: 'ring-t' }), this.arc, this.peakTick);
    this.ring = h('div.ring', null, ringSvg, h('div.ring-c', null,
      h('div.big', null, (v.arousal = h('span', { text: '-' }))),
      h('div.of', null, 'limit ', (v.limit = h('b', { text: '-' })))));
    this.motorBar = h('div.meter-fill');
    this.readEl = h('p.readout');
    this.canvas = h('canvas.chart.lanes.live', { role: 'img', 'aria-label': 'Chart of the last minutes: arousal and the limit, the motor, and pressure above rest' });
    this.chart = new LiveChart(this.canvas, this.readEl);
    // A window kept from before that is no longer offered (10 min): the longest there is.
    if (!LIVE_WINDOWS.some((w) => w[0] === this.chart.windowMs)) this.chart.windowMs = LIVE_WINDOWS[LIVE_WINDOWS.length - 1][0];
    this.events = h('ul.events');
    this.note = h('p.small.muted');
    this.limitNote = h('p.small.muted');
    this.infl = h('p.infl', { hidden: true, 'aria-live': 'polite' });
    this.lastCard = h('div.card', { hidden: true });
    this.winBtns = LIVE_WINDOWS.map(([ms, long, short]) => h('button', { type: 'button', 'aria-pressed': String(ms === this.chart.windowMs), onclick: () => this.setWindow(ms) },
      h('span.t-long', { text: long }), h('span.t-short', { text: short })));
    const pSwitch = h('input.switch', { type: 'checkbox', checked: this.chart.showP, onchange: (e) => {
      this.chart.showP = e.target.checked;
      store_put('chartPressure', this.chart.showP);
      this.chart.redraw();
    } });
    const key = (c, t, cls) => h('span', null, h('i' + (cls || ''), { style: 'background:var(' + c + ')' }), t);
    // The denial count is the device's (the number on its screen); a tap offers its reset.
    const stops = h('button.hs.hs-btn', { type: 'button', 'aria-label': 'Denials: reset the count', onclick: () => liveCtl.askReset() },
      h('div.stat-l', { text: 'Denials' }), (v.stops = h('div.hs-v', { text: '-' })), h('div.stat-s', null, h('span.tot', { text: 'total \u00b7 ' }), h('u', { text: 'reset' })));
    liveCtl.build();
    liveCtl.resetBtn = stops;
    add(fs,
      h('div.card.hero', null,
        h('div.row', null, h('h2.grow', { text: 'Now' }), (v.sess = h('span.small.muted.sess'))),
        h('div.hero-b', null, this.ring,
          h('div.hero-s', null,
            h('div.hs', null, h('div.stat-l', { text: 'Motor' }), (v.motor = h('div.hs-v', { text: '-' })), h('div.meter.thin', null, this.motorBar)),
            hs('round', 'Round'),
            stops,
            hs('since', 'Last denial')),
          liveCtl.el),
        liveCtl.note,
        this.infl,
        this.limitNote),
      liveCtl.quickBox,
      h('div.card', null,
        h('div.seg.win', { role: 'group', 'aria-label': 'Chart time span' }, this.winBtns),
        this.canvas,
        this.readEl,
        h('label.switchrow', null, pSwitch, 'Pressure lane'),
        h('div.legend', null, key('--c-arousal', 'Arousal'), key('--c-limit', 'Limit: the motor stops here'), key('--c-limit', 'Denial', '.dot'),
          key('--c-cool', 'Cooldown, motor off', '.blk.faint'), key('--c-motor', 'Motor speed', '.blk'), key('--c-pressure', 'Pressure above rest', '.blk'),
          key('--c-orgasm', 'Orgasm', '.dot'), key('--c-stop', 'STOP'), h('span', { text: 'M1: a knob mark' })),
        this.note),
      h('div.grid.stats', null, stat('detect', 'Orgasm detection'), stat('pressure', 'Pressure')),
      calib.build(),
      this.lastCard,
      h('div.card', null, h('h2', { text: 'Events' }), this.events));
    this.chart.readout();
    store.on('reading', (r) => this.reading(r));
    store.on('event', (e) => this.event(e));
    store.on('state', (s) => this.stateNote(s));
    this.renderSession();
  },
  setWindow(ms) {
    this.chart.windowMs = ms;
    store_put('chartWindow2', ms);
    this.winBtns.forEach((b, k) => b.setAttribute('aria-pressed', String(LIVE_WINDOWS[k][0] === ms)));
    this.chart.redraw();
    setReadingsHz(wantHz());
  },
  show() {
    this.chart.visible = true;
    this.chart.redraw();
    this.renderEvents();
    this.renderSession();
    setReadingsHz(wantHz());
    calib.render();
    calib.show();
  },
  hide() {
    calib.hide();
    this.chart.visible = false;
    setReadingsHz(wantHz());
  },
  reading(r) {
    const v = this.v;
    const limit = r.threshold != null ? r.threshold : store.config && store.config.sensitivity_threshold;
    setText(v.arousal, r.arousal);
    setText(v.limit, limit != null ? limit : '-');
    this.ring.classList.toggle('wide', r.arousal > 999);
    this.limit = limit;
    const f = limit ? Math.min(1, r.arousal / limit) : 0;
    this.arc.setAttribute('stroke-dashoffset', (314.16 * (1 - f)).toFixed(1));
    this.ring.classList.toggle('close', f >= 0.85);
    this.ring.classList.toggle('over', !!limit && r.arousal >= limit);
    const mp = Math.round((r.motor / 255) * 100);
    setText(v.motor, mp + '%');
    this.motorBar.style.width = mp + '%';
    const armed = store.config ? store.config.od_detection_armed !== false : true;
    setText(v.detect, DETECT_NAMES[r.detectState] || r.detectState || '-');
    let ds = '';
    if (r.detectState === 'SUSTAINED') ds = 'clench ' + fmtMs(r.detectSustainedMs);
    else if (r.detectState === 'RHYTHMIC') ds = r.detectPeakCount + ' peaks, ' + fmtMs(r.detectLastIntervalMs) + ' apart';
    else if (r.detectState === 'DETECTED') ds = 'by ' + (r.detectMode === 'R' ? 'rhythm' : 'long clench');
    if (!armed) ds = (ds ? ds + '; ' : '') + 'not armed (no reports)';
    setText(v.detectS, ds);
    setText(v.pressure, typeof r.detectBaseline === 'number' ? '+' + Math.max(0, r.pressure - r.detectBaseline) : r.pressure);
    setText(v.pressureS, typeof r.detectBaseline === 'number' ? 'above rest; reads ' + r.pressure + ', rest ' + r.detectBaseline : 'raw reading');
    this.chart.push(r);
    const had = !!session.cur;
    session.feed(r);
    // A round runs from the session's start, or the end of a cooldown, to the next stop: timed,
    // like the session, on the device's clock (millis), so the two always agree.
    const c = session.cur;
    const cool = r.runMode === 'AUTOMAITC_CONTROL' && r.ctl === 'cooldown';
    if (!c) this.roundT = null;
    else if (this.roundT == null || this.roundT < c.t0 || this.roundT > c.endT) {
      this.roundT = c.t0;
      this.roundOpen = c.joined;
    } else if (this.wasCool && !cool) {
      this.roundT = c.endT;
      this.roundOpen = false;
    }
    this.wasCool = cool;
    this.renderNow(r);
    if (had !== !!c && onPage('live')) this.renderSession();
  },
  // One count of denials: the device's, since start-up or its reset (the number on its screen),
  // and the round is the one after it. The times are the session's as this page saw it; a "+"
  // marks one that had begun before the page opened. Each figure has one short line under it,
  // empty when there is nothing to say, so the controls below stay where they are.
  renderNow(r) {
    const v = this.v;
    const c = session.cur;
    setText(v.stops, r.denials);
    setText(v.sess, c ? 'Session ' + fmtDur(c.endT - c.t0) + (c.joined ? '+' : '') : '');
    v.sess.title = c && c.joined ? 'Since this page opened: the session had already begun.' : '';
    setText(v.round, c ? (r.denials || 0) + 1 : '-');
    setText(v.roundS, !c ? '' : this.wasCool ? 'cooldown' : fmtDur(c.endT - this.roundT) + (this.roundOpen ? '+' : ''));
    const pk = c && this.limit ? c.peak : 0;
    if (pk !== this.peakShown || this.limit !== this.peakLimit) {
      this.peakShown = pk;
      this.peakLimit = this.limit;
      this.peakTick.style.display = pk > 0 ? '' : 'none';
      if (pk > 0) this.peakTick.setAttribute('transform', 'rotate(' + (360 * Math.min(1, pk / this.limit)).toFixed(1) + ' 60 60)');
      this.ring.title = pk > 0 ? 'Highest this session: ' + pk : '';
    }
    const since = c && c.denialT != null;
    setText(v.since, since ? fmtDur(c.endT - c.denialT) : '-');
    setText(v.sinceS, since ? 'ago' : '');
  },
  // The last session, once it has ended, in a card of its own (while one runs its time is in the
  // card's heading, and its other figures wait for that card).
  renderSession() {
    const c = session.cur;
    const s = !c && session.last;
    this.lastCard.hidden = !s;
    if (!s) return;
    const d = new Date(s.endedAt);
    const today = new Date().toDateString() === d.toDateString();
    clear(this.lastCard,
      h('div.row', null, h('h2.grow', { text: 'Last session' }), h('button.small', { type: 'button', text: 'Forget', onclick: () => {
        session.forget();
        this.renderSession();
      } })),
      h('dl.facts', null, sessionFacts(s, false).map((f) => h('div', null, h('dt', { text: f[0] }), h('dd', { text: f[1] })))),
      h('p.small.muted', { text: 'Ended ' + (today ? 'today' : d.toLocaleDateString()) + ' at ' + pad2(d.getHours()) + ':' + pad2(d.getMinutes()) + (s.joined ? '; this page joined it part-way' : '') + '. Counted by this page while it was open.' }));
  },
  event(e) {
    this.chart.event(e);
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
    // The plugins loaded (getState plugins, firmware with the statePlugins feature): how many, on
    // the Plugins tab; which of them has the motor is in the mode switch (live_control.js).
    const pl = Array.isArray(s.plugins) ? s.plugins : [];
    tabBadge('plugins', pl.length || '', !!s.pluginControl, pl.length ? 'Plugins: ' + pl.join(', ') : 'Plugins');
    // Why the limit in use is not the Arousal Limit as set: Limit Scaling, or a plugin's offset.
    // Both figures come from the device (getState and the reading just before it).
    const r = store.reading;
    const cs = s.calScale;
    const lim = [];
    if (cs && cs.enabled && cs.scalePermille !== 1000 && s.threshold != null) lim.push('Limit Scaling (today\'s clench, ' + calDirection(cs.scalePermille) + ') makes it ' + s.threshold);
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
