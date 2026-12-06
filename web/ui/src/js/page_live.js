// page_live.js: arousal against the limit (the ring), the motor, the round and the stops, the
// controls (live_control.js: mode, motor speed, Finish), the session, quick settings, the chart of
// the last minutes, detection, Limit Scaling (calibrate.js), events.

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

function eventText(e) {
  const f = EVENT_TEXT[e.name];
  return f ? f(e) : String(e.name);
}

// The chart windows; the 30 s one asks the device for 30 readings a second (app.js wantHz).
const LIVE_WINDOWS = [[30000, 'Last 30 s', '30 s'], [120000, '2 min', '2 min'], [600000, '10 min', '10 min']];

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
    ringSvg.append(svg('circle', { cx: 60, cy: 60, r: 50, class: 'ring-t' }), this.arc);
    this.ring = h('div.ring', null, ringSvg, h('div.ring-c', null,
      h('div.big', null, (v.arousal = h('span', { text: '-' }))),
      h('div.of', null, 'of ', (v.limit = h('b', { text: '-' })), ' limit')));
    this.motorBar = h('div.meter-fill');
    this.readEl = h('p.readout');
    this.canvas = h('canvas.chart.lanes.live', { role: 'img', 'aria-label': 'Chart of the last minutes: arousal and the limit, the motor, and pressure above rest' });
    this.chart = new LiveChart(this.canvas, this.readEl);
    this.events = h('ul.events');
    this.note = h('p.small.muted');
    this.limitNote = h('p.small.muted');
    this.infl = h('p.infl', { hidden: true, 'aria-live': 'polite' });
    this.facts = h('dl.facts.sfacts', { hidden: true });
    this.sessionNote = h('p.small.muted.snote', { hidden: true });
    this.lastCard = h('div.card', { hidden: true });
    this.winBtns = LIVE_WINDOWS.map(([ms, long, short]) => h('button', { type: 'button', 'aria-pressed': String(ms === this.chart.windowMs), onclick: () => this.setWindow(ms) },
      h('span.t-long', { text: long }), h('span.t-short', { text: short })));
    const pSwitch = h('input.switch', { type: 'checkbox', checked: this.chart.showP, onchange: (e) => {
      this.chart.showP = e.target.checked;
      store_put('chartPressure', this.chart.showP);
      this.chart.redraw();
    } });
    const key = (c, t, cls) => h('span', null, h('i' + (cls || ''), { style: 'background:var(' + c + ')' }), t);
    // The stop count is the device's (the number on its screen); a tap offers its reset.
    const stops = h('button.hs.hs-btn', { type: 'button', 'aria-label': 'Stops: reset the count', onclick: () => liveCtl.askReset() },
      h('div.stat-l', { text: 'Stops' }), (v.stops = h('div.hs-v', { text: '-' })), h('div.stat-s', null, 'total \u00b7 ', h('u', { text: 'reset' })));
    this.plugLine = h('p.small.muted', { hidden: true });
    liveCtl.build();
    add(fs,
      h('div.card.hero', null,
        h('div.row', null, h('h2.grow', { text: 'Now' }), (v.mode = h('span.tag', { text: '-' }))),
        h('div.hero-b', null, this.ring,
          h('div.hero-s', null,
            h('div.hs', null, h('div.stat-l', { text: 'Motor' }), (v.motor = h('div.hs-v', { text: '-' })), h('div.meter.thin', null, this.motorBar)),
            hs('round', 'Round'),
            stops,
            hs('since', 'Last stop'))),
        liveCtl.el,
        liveCtl.note,
        liveCtl.lock,
        this.facts,
        this.sessionNote,
        this.infl,
        this.limitNote,
        this.plugLine),
      liveCtl.quickBox,
      h('div.card', null,
        h('div.seg.win', { role: 'group', 'aria-label': 'Chart time span' }, this.winBtns),
        this.readEl,
        this.canvas,
        h('label.switchrow', null, pSwitch, 'Pressure lane'),
        h('div.legend', null, key('--c-arousal', 'Arousal'), key('--c-limit', 'Limit: the motor stops here'), key('--c-limit', 'Stop', '.dot'),
          key('--c-cool', 'Cooldown, motor off', '.blk.faint'), key('--c-motor', 'Motor speed', '.blk'), key('--c-pressure', 'Pressure above rest', '.blk'),
          key('--c-orgasm', 'Orgasm', '.dot'), h('span', { text: 'M1: a knob mark' })),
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
    const f = limit ? Math.min(1, r.arousal / limit) : 0;
    this.arc.setAttribute('stroke-dashoffset', (314.16 * (1 - f)).toFixed(1));
    this.ring.classList.toggle('close', f >= 0.85);
    this.ring.classList.toggle('over', !!limit && r.arousal >= limit);
    const mp = Math.round((r.motor / 255) * 100);
    setText(v.motor, mp + '%');
    this.motorBar.style.width = mp + '%';
    let mode = modeName(r.runMode);
    // Which plugin (getState pluginControlBy, firmware with the statePlugins feature).
    const by = r.runMode === 'PLUGIN_CONTROL' && store.state && store.state.pluginControlBy;
    if (by) mode += ': ' + by;
    if (r.stopLatched) mode = 'Stopped, held';
    else if (r.runMode === 'AUTOMAITC_CONTROL') mode += r.ctl === 'cooldown' ? ': cooldown, ' + fmtMs(r.ctlLeftMs) + ' left' : r.ctl === 'resuming' ? ': resuming' : ': running';
    setText(v.mode, mode);
    v.mode.dataset.on = String(r.runMode !== 'MANUAL_CONTROL');
    v.mode.dataset.st = r.ctl === 'cooldown' ? 'cool' : '';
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
    // A round runs from the session's start, or the end of a cooldown, to the next stop.
    const cool = r.runMode === 'AUTOMAITC_CONTROL' && r.ctl === 'cooldown';
    if (!session.cur) this.roundAt = null;
    else if (this.roundAt == null || (this.wasCool && !cool)) this.roundAt = r.at;
    this.wasCool = cool;
    this.renderNow(r);
    // Once a second while one runs, and when one starts or ends.
    const sec = Math.floor(r.at / 1000);
    if (had !== !!session.cur || (session.cur && sec !== this.sessionSec)) {
      this.sessionSec = sec;
      if (onPage('live')) this.renderSession();
    }
  },
  // Stops: the device's count since start-up or its reset, the number on its screen. The round
  // and the time since the last stop are the session's (its own count of stops is in the facts
  // under the controls). The lines under the figures are short and never wrap, so the controls
  // below them stay where they are.
  renderNow(r) {
    const v = this.v;
    const c = session.cur;
    setText(v.stops, r.denials);
    if (!c) {
      setText(v.round, '-');
      setText(v.roundS, 'no session');
      setText(v.since, '-');
      setText(v.sinceS, '');
      return;
    }
    const s = session.summary(c);
    setText(v.round, String(c.denials + 1));
    setText(v.roundS, this.wasCool ? 'after cooldown' : fmtDur(r.at - this.roundAt) + ' so far');
    setText(v.since, s.sinceDenialMs != null ? fmtDur(s.sinceDenialMs) : '-');
    setText(v.sinceS, s.sinceDenialMs != null ? 'ago' : 'none yet');
  },
  // The session's other figures in the card above (nothing shown twice); the last one, once it
  // has ended, in a card of its own.
  renderSession() {
    const c = session.cur;
    this.facts.hidden = !c;
    this.sessionNote.hidden = !(c && c.joined);
    if (c) {
      const s = session.summary(c);
      const names = { Time: 'Session', Denials: 'Session stops' };
      clear(this.facts, sessionFacts(s, true).filter((f) => f[0] !== 'Last denial')
        .map((f) => h('div', null, h('dt', { text: names[f[0]] || f[0] }), h('dd', { text: String(f[1]).replace(' of the time', '') }))));
      setText(this.sessionNote, 'Counted since this page joined; the session had already begun.');
    }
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
      h('dl.facts', null, sessionFacts(s, false).map((f) => h('div', null, h('dt', { text: f[0] === 'Denials' ? 'Stops' : f[0] }), h('dd', { text: f[1] })))),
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
    // The plugins loaded (getState plugins, firmware with the statePlugins feature).
    const pl = Array.isArray(s.plugins) ? s.plugins : [];
    this.plugLine.hidden = !pl.length;
    setText(this.plugLine, 'Plugins loaded: ' + pl.join(', ') + '.');
    tabBadge('plugins', pl.length || '', !!s.pluginControl);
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
