// page_recordings.js: start and stop the SD-card recording, marks, the list of recordings,
// downloads (logGet, 4 KB at a time, each piece checked against its CRC-32) and a quick chart.

const LOG_PIECE = 4096;

const pageRecordings = {
  id: 'recordings',
  title: 'Recordings',
  short: 'Records', // in the tab bar of a narrow phone
  icon: 'rec',
  job: null,
  build(fs, free) {
    this.status = h('p');
    this.startBtn = h('button.primary', { type: 'button', text: 'Start recording', onclick: (e) => busy(e.currentTarget, () => this.start(), 'Start') });
    this.stopBtn = h('button.danger', { type: 'button', text: 'Stop recording', onclick: (e) => busy(e.currentTarget, () => this.stop(), 'Stop') });
    this.marks = h('div.marks', null, [1, 2, 3, 4, 5, 6, 7, 8, 9].map((i) => h('button', { type: 'button', text: String(i), 'aria-label': 'Mark ' + i, onclick: (e) => busy(e.currentTarget, () => this.mark(i), 'Mark') })));
    // Marks go into a running recording: not shown without one.
    this.marksBox = h('div', { hidden: true, title: 'Writes mark1 to mark9 into the recording, to note a moment' }, h('h3', { text: 'Marks' }), this.marks);
    this.list = h('div.table-wrap');
    this.jobCard = h('div.card', { hidden: true });
    this.chartCard = h('div.card', { hidden: true });
    add(fs,
      h('div.card', null, h('div.row.rec-row', null, this.startBtn, this.stopBtn, this.status), this.marksBox),
      h('div.card', null,
        h('div.row', null, h('h2.grow', { text: 'On the card' }), h('button.small', { type: 'button', text: 'Refresh', onclick: (e) => busy(e.currentTarget, () => this.load(), 'Recordings') })),
        this.list));
    // Outside the fieldset: Cancel must work while the connection is down.
    add(free, this.jobCard, this.chartCard);
    store.on('state', () => this.renderStatus());
    store.on('event', (e) => e.name === 'mark' && onPage('recordings') && toast('Mark ' + e.value + (e.recording ? ' written.' : ' not written: no recording running.'), e.recording ? 'ok' : 'warn'));
  },
  show() {
    this.renderStatus();
    if (conn.open) this.load().catch((e) => toastError(e, 'Recordings'));
  },

  renderStatus() {
    const s = store.state;
    if (!s) return;
    const rec = !!s.recording;
    let text;
    if (this.pending) text = this.pending;
    else if (rec) text = (s.recordingName || 'Opening the file') + ' \u00b7 ' + fmtDur((s.recordingElapsedMs || 0) + (s.at ? Date.now() - s.at : 0)) + (s.recordingDropped ? ' \u00b7 ' + s.recordingDropped + ' rows lost (card too slow)' : '');
    else if (s.recordingName) text = 'Saving ' + s.recordingName + '...';
    else if (s.sdCard === false) text = 'No SD card. The card is only read at power-on.';
    // Not recording: the Start button says so.
    else text = '';
    setText(this.status, text);
    this.startBtn.hidden = rec;
    this.stopBtn.hidden = !rec;
    this.marksBox.hidden = !rec;
  },
  async start() {
    this.pending = 'Starting...';
    this.renderStatus();
    try {
      const r = await conn.request('recordingStart', {}, { timeout: 6000 });
      toast(r.starting ? 'Recording started; the card is still opening the file.' : 'Recording ' + (r.name || ''), 'ok');
    } finally {
      this.pending = null;
      await refreshState();
    }
  },
  async stop() {
    this.pending = 'Stopping...';
    this.renderStatus();
    try {
      const r = await conn.request('recordingStop', {}, { timeout: 6000 });
      if (r.saving) toast('Stopped. The card is still saving ' + (r.name || 'the file') + '.');
      else toast('Saved ' + (r.name || '') + (r.dropped ? ', ' + r.dropped + ' rows lost (card too slow)' : '') + '.', r.dropped ? 'warn' : 'ok');
    } finally {
      this.pending = null;
      await refreshState();
      await this.load();
    }
  },
  async mark(i) {
    // Its event says that it was written (build): it comes for every mark, also the knob's.
    await conn.request('mark', { id: i });
  },

  // ---- list ----
  // The device lists the files in the card's order, about 58 at a time: all of them are read, then
  // shown newest first.
  async load() {
    const run = (this.loading = {});
    let logs = [];
    for (let offset = 0; offset != null; ) {
      const r = await conn.request('logList', { offset });
      if (this.loading !== run) return; // asked for again meanwhile
      logs = logs.concat(r.logs || []);
      offset = r.next > offset ? r.next : null;
    }
    this.logs = logs.sort(newestFirst);
    this.renderList();
  },
  renderList() {
    const logs = this.logs || [];
    if (!logs.length) {
      clear(this.list, h('p.muted', { text: 'No recordings on the card.' }));
      return;
    }
    const busyJob = !!this.job;
    clear(this.list, h('ul.files', null, logs.map((l) => h('li', null,
      h('div.grow', null, h('div.fname', { text: l.name }),
        h('div.small.muted', null, fmtBytes(l.size), l.recording ? h('span.badge', { text: 'being written' }) : null)),
      h('button.small', { type: 'button', text: 'Chart', title: 'Read it and show its chart and summary', disabled: busyJob || l.recording, onclick: () => this.download(l, true) }),
      h('button.small', { type: 'button', text: 'Download', disabled: busyJob || l.recording, onclick: () => this.download(l, false) })))));
  },

  // ---- download ----
  async download(l, chart) {
    if (this.job) return;
    const job = (this.job = { name: l.name, size: l.size, offset: 0, parts: [], crc: 0, cancelled: false, t0: performance.now() });
    this.renderList();
    const bar = h('progress', { max: l.size || 1, value: 0 });
    const line = h('p.small');
    const cancel = h('button', { type: 'button', text: 'Cancel', onclick: () => {
      job.cancelled = true;
    } });
    this.jobCard.hidden = false;
    clear(this.jobCard, h('h2', { text: (chart ? 'Reading ' : 'Downloading ') + l.name }), bar, line, cancel);
    const progress = () => {
      bar.max = job.size || 1;
      bar.value = job.offset;
      const s = (performance.now() - job.t0) / 1000;
      setText(line, fmtBytes(job.offset) + ' of ' + fmtBytes(job.size) + (s > 1 ? ', ' + fmtBytes(Math.round(job.offset / s)) + '/s' : '') + (job.retries ? ', ' + job.retries + ' pieces read again' : ''));
    };
    // The readings stream pauses while the download runs (subscribe() checks the job): the
    // device then has the connection to itself for the pieces, as for tools/recording_download.py.
    subscribe();
    try {
      await fetchLog(job, progress);
      const crcText = 'CRC-32 ' + hex8(job.crc);
      if (chart) {
        this.showChart(job);
        clear(this.jobCard, h('div.row', null, h('span.grow.small.muted', { text: 'Read ' + l.name + ' \u00b7 ' + fmtBytes(job.offset) + ' \u00b7 ' + crcText }),
          h('button.small', { type: 'button', text: 'Save the file', onclick: () => saveFile(job.name, job.parts, 'text/csv') })));
      } else {
        saveFile(job.name, job.parts, 'text/csv');
        clear(this.jobCard, h('p.small.muted', { text: 'Downloaded ' + l.name + ' \u00b7 ' + fmtBytes(job.offset) + ' \u00b7 ' + crcText }));
      }
    } catch (e) {
      clear(this.jobCard, h('p.danger-text', { text: (e.code === 'cancelled' ? 'Cancelled: ' : 'Download failed: ') + l.name + '. ' + (e.code === 'cancelled' ? '' : e.message) }));
    } finally {
      this.job = null;
      this.renderList();
      subscribe();
    }
  },

  // ---- chart and summary from the CSV ----
  showChart(job) {
    const rec = parseRecording(new TextDecoder().decode(concatBytes(job.parts)));
    this.chartCard.hidden = false;
    const close = h('button.small', { type: 'button', text: 'Close', onclick: () => {
      this.chartCard.hidden = true;
    } });
    if (rec.d.t.length < 2) {
      clear(this.chartCard, h('div.row', null, h('h2.grow', { text: job.name }), close), h('p.muted', { text: 'No rows to chart.' }));
      return;
    }
    recordingChart(this.chartCard, rec, job.name, close);
    this.chartCard.scrollIntoView({ block: 'start', behavior: 'smooth' });
  },
};

// By the time in the name (log-20261204-093000.csv). Without a clock the name has the number of the
// device's start and the seconds since (log-boot12-000345.csv): those come after the dated ones, or
// before them while the clock is not set, when a new recording gets such a name. Other names last.
function newestFirst(a, b) {
  const noClock = store.state && store.state.timeValid === false;
  const rank = (l) => (l.recording ? 0 : /^log-boot\d/.test(l.name) ? (noClock ? 1 : 3) : /^log-\d{8}-/.test(l.name) ? 2 : 4);
  const stem = (l) => l.name.replace(/\.csv$/i, '');
  return rank(a) - rank(b) || stem(b).localeCompare(stem(a), 'en', { numeric: true });
}

/*
 * A recording's CSV as the chart draws it. The rounds of an automatic (or plugin) session: each
 * runs from the start, or the end of a cooldown, to its denial; the cooldown lasts until the motor
 * runs again. The device writes a denial row on every check while arousal stays over the limit,
 * so those rows count as one denial until the motor has run again. A round has the number of the
 * denial that ends it, counted from the start of the file. "orgasm|series" (the experimental
 * series detector) is one orgasm; "recording_start=<version>" in the first row names the
 * firmware and is no event; nor are the settings and plugins a file names from 2.1.3 on
 * ("settings=", "set:", "plugin:"). Older files without the mode in their first row: automatic if they
 * have denials. sensor_fault is on every row without a reading: one mark where the device stops the
 * motor for it (300 ms of them in a row), and another only after 1 s of good rows. Without a
 * baseline column, pressure above rest is above the file's lowest.
 */
function parseRecording(text) {
  const lines = text.split('\n');
  const head = (lines[0] || '').trim().split(',');
  const col = (n) => head.indexOf(n);
  const ci = { t: col('millis'), a: col('arousal'), l: col('sensitivity_threshold'), p: col('pressure'), m: col('motor_speed'), b: col('baseline'), e: col('events') };
  const d = newSeries();
  const ev = [];
  const rounds = [];
  const rec = { d, ev, rounds, firmware: null, vibration: null, orgasmAt: null, series: false };
  const hasModes = /mode_(auto|plugin|manual)/.test(text);
  let mode = hasModes || !/denial/.test(text) ? ST_MANUAL : ST_RUN;
  let cool = false;
  let round = null; // the round under way: { n, start, stop, end, peak, limit }
  let stops = 0;
  let base = 0;
  let pmin = Infinity;
  let lastLim = null;
  let faultT = null; // the first row of the run without a reading
  let goodT = null; // while a fault lasts: the first good row since
  let fault = false;
  const startRound = (t) => {
    round = { n: stops + 1, start: t, stop: null, end: null, peak: 0, limit: 0 };
  };
  const endSession = (t) => {
    if (cool && rounds.length) rounds[rounds.length - 1].end = t;
    if (round && t - round.start > 5000) rounds.push(Object.assign(round, { end: t, fin: true }));
    round = null;
    cool = false;
  };
  if (mode === ST_RUN) startRound(0);
  for (let i = 1; i < lines.length; i++) {
    const c = lines[i].split(',');
    if (c.length < head.length - 1) continue;
    const t = Number(c[ci.t]);
    if (!Number.isFinite(t)) continue;
    const motor = Number(c[ci.m]) || 0;
    const a = Number(c[ci.a]) || 0;
    const lim = Number(c[ci.l]) || 0;
    const p = Number(c[ci.p]) || 0;
    if (ci.b >= 0 && Number(c[ci.b]) > 0) base = Number(c[ci.b]);
    if (ci.b < 0 && p < pmin) pmin = p;
    const names = ci.e >= 0 ? (c[ci.e] || '').trim().split('|') : [];
    for (const name of names) {
      if (!name) continue;
      if (name.startsWith('recording_start=')) {
        if (!d.t.length) rec.firmware = name.slice(16);
      } else if (name.startsWith('set:vibration_mode=')) {
        if (rec.vibration == null) rec.vibration = Number(name.slice(19)); // the first: that of the start
      } else if (name === 'mode_auto' || name === 'mode_plugin') {
        if (mode === ST_MANUAL) startRound(t);
        mode = name === 'mode_auto' ? ST_RUN : ST_PLUGIN;
      } else if (name === 'mode_manual') {
        if (mode !== ST_MANUAL) endSession(t);
        mode = ST_MANUAL;
      } else if (name === 'denial') {
        if (cool) continue; // the same denial, written again while over the limit
        cool = true;
        ev.push({ t, k: 'denial', n: ++stops });
        if (!round) startRound(d.t.length ? d.t[0] : t);
        round.stop = t;
        round.limit = lim;
        rounds.push(round);
        round = null;
      } else if (name === 'orgasm') {
        ev.push({ t, k: 'orgasm', label: 'Orgasm' });
        if (rec.orgasmAt == null) {
          rec.orgasmAt = t;
          rec.series = names.includes('series');
          if (round) round.orgasm = t;
        }
      } else if (name === 'calibration') ev.push({ t, k: 'cal' });
      else if (name === 'user_stop') ev.push({ t, k: 'stop' });
      else if (/^mark\d$/.test(name)) ev.push({ t, k: 'mark', label: 'M' + name.slice(4) });
    }
    if (names.includes('sensor_fault')) {
      if (faultT == null) faultT = t;
      goodT = null;
      if (!fault && t - faultT >= 300) {
        fault = true;
        ev.push({ t, k: 'fault' });
      }
    } else {
      faultT = null;
      if (goodT == null) goodT = t;
      if (t - goodT >= 1000) fault = false;
    }
    // The cooldown ends, and the next round starts, when the motor runs again.
    if (cool && motor > 0 && mode !== ST_MANUAL) {
      cool = false;
      rounds[rounds.length - 1].end = t;
      startRound(t);
    }
    if (round && a > round.peak) round.peak = a;
    if (lastLim != null && lim !== lastLim && mode !== ST_MANUAL) ev.push({ t, k: 'limit', n: lim });
    lastLim = lim;
    d.t.push(t);
    d.a.push(a);
    d.lim.push(lim);
    d.m.push(motor);
    d.p.push(ci.b >= 0 ? Math.max(0, p - (base || p)) : p);
    d.st.push(mode === ST_MANUAL ? ST_MANUAL : cool ? ST_COOL : mode);
  }
  if (ci.b < 0 && Number.isFinite(pmin)) for (let i = 0; i < d.p.length; i++) d.p[i] -= pmin;
  const last = d.t.length ? d.t[d.t.length - 1] : 0;
  for (const r of rounds) if (r.end == null) r.end = last;
  if (round) endSession(last);
  ev.sort((x, y) => x.t - y.t);
  return rec;
}

// Seconds rounded, for round lengths (a round of 44.99 s reads 0:45).
const fmtRound = (ms) => fmtDur(Math.round(ms / 1000) * 1000);

// The chart section of a recording: summary, zoom, the lanes, the readout of a chosen moment (nothing
// until one is first chosen, then its place is kept, as on Live), the rounds as chips (a tap zooms
// to one), the legend, and how to read it, folded: no help above the chart.
function recordingChart(card, rec, name, close) {
  const d = rec.d;
  const first = d.t[0];
  const end = d.t[d.t.length - 1];
  const len = end - first;
  const tt = (t) => fmtDur(t - first);
  const stopped = rec.rounds.filter((r) => !r.fin);
  const lens = stopped.map((r) => r.stop - r.start);
  const longest = lens.indexOf(Math.max.apply(null, lens));
  const facts = [['Length', fmtDur(len)], ['Denials', String(stopped.length)]];
  if (stopped.length) {
    facts.push(['Average round', fmtRound(lens.reduce((s, v) => s + v, 0) / lens.length)]);
    facts.push(['Longest round', fmtRound(lens[longest]) + ' (round ' + stopped[longest].n + ')']);
  }
  facts.push(['Orgasm', rec.orgasmAt != null ? 'at ' + tt(rec.orgasmAt) + (rec.series ? ' (series, experimental)' : '') : 'none reported']);
  if (rec.vibration != null) facts.push(['Vibration mode', ENUM_LABELS.vibration_mode[rec.vibration] || String(rec.vibration)]);
  if (rec.firmware) facts.push(['Firmware', rec.firmware]);

  const minSpan = Math.min(len, 15000);
  const view = { t0: first, t1: end, chip: null, cross: null, showP: store_get('chartPressure', true), geo: null };
  const canvas = h('canvas.chart.lanes', { role: 'img', 'aria-label': 'Chart of the recording ' + name + ': arousal and the limit, the motor, and pressure above rest' });
  const readEl = h('p.readout', { hidden: true });
  const range = h('span.small.muted.grow.range');
  const chips = h('div.rounds');
  const roundAt = (t) => {
    const r = rec.rounds.find((q) => t >= q.start && t < (q.end || end));
    return r ? (r.fin ? (stopped.length ? 'Final run' : 'Session') : 'Round ' + r.n) : '';
  };
  let raf = 0;
  const draw = () => {
    raf = 0;
    view.geo = drawLanes(canvas, d, rec.ev, { t0: view.t0, t1: view.t1, showP: view.showP, cross: view.cross, timeText: tt, origin: first });
    setText(range, tt(view.t0) + '\u2013' + tt(view.t1));
  };
  const redraw = () => {
    if (!raf) raf = requestAnimationFrame(draw);
  };
  const markChips = () => {
    for (const b of chips.children) b.setAttribute('aria-pressed', String(Number(b.dataset.r) === view.chip));
  };
  const setView = (t0, span, keepChip) => {
    span = clamp(span, minSpan, len);
    view.t0 = clamp(t0, first, end - span);
    view.t1 = view.t0 + span;
    if (!keepChip && view.chip != null) {
      view.chip = null;
      markChips();
    }
    redraw();
  };
  const read = (t) => {
    view.cross = t;
    if (t != null) readEl.hidden = false;
    chartReadout(readEl, d, t, tt, roundAt);
    redraw();
  };
  const zoom = (f) => {
    const tc = view.cross != null && view.cross >= view.t0 && view.cross <= view.t1 ? view.cross : (view.t0 + view.t1) / 2;
    const span = view.t1 - view.t0;
    const ns = clamp(span * f, minSpan, len);
    setView(tc - ((tc - view.t0) * ns) / span, ns);
  };
  chartPointer(canvas, () => view.geo, read, setView);
  rec.rounds.forEach((r, k) => {
    const fin = r.fin;
    chips.appendChild(h('button.rchip' + (fin ? '.fin' : ''), { type: 'button', 'data-r': k, 'aria-pressed': 'false', onclick: () => {
      view.chip = k;
      markChips();
      read(null);
      setView(r.start - 4000, (r.end || end) - r.start + 7000, true);
    } },
    h('b', { text: (fin ? (stopped.length ? 'Final run' : 'Session') : 'Round ' + r.n) + ' \u00b7 ' + fmtRound((fin ? r.end : r.stop) - r.start) }),
    h('span', { text: fin ? (r.orgasm != null ? 'orgasm at ' + tt(r.orgasm) : 'peak ' + Math.round(r.peak) + ', no stop') : 'peak ' + Math.round(r.peak) + ', limit ' + r.limit })));
  });
  const pSwitch = h('input.switch', { type: 'checkbox', checked: view.showP, onchange: (e) => {
    view.showP = e.target.checked;
    store_put('chartPressure', view.showP);
    redraw();
  } });
  clear(card,
    h('div.row', null, h('h2.grow', { text: name }), close),
    h('dl.facts', null, facts.map((f) => h('div', null, h('dt', { text: f[0] }), h('dd', { text: f[1] })))),
    h('div.cbar', null,
      h('button', { type: 'button', text: '\u2212', 'aria-label': 'Zoom out', onclick: () => zoom(2) }),
      h('button', { type: 'button', text: '+', 'aria-label': 'Zoom in', onclick: () => zoom(0.5) }),
      h('button', { type: 'button', text: 'Fit', 'aria-label': 'Show the whole recording', onclick: () => setView(first, len) }),
      range,
      h('label.switchrow', null, 'Pressure', pSwitch)),
    canvas,
    readEl,
    chips,
    chartLegend('in this recording'),
    h('details.fhelp.howto', null, h('summary', { text: 'How to read this chart.' }), h('p', { text:
      (stopped.length ? 'When arousal reaches the red limit (with Early Stop, a little before), the motor stops: a numbered denial. A grey cooldown follows, and the next round starts. Tap a round to zoom to it.'
        : rec.rounds.length ? 'No denial in this recording.'
          : 'No automatic session in this recording, so no rounds.') +
      ' Each bump of pressure is a clench. Tap or hover over the chart to read a moment.' })));
  requestAnimationFrame(draw);
  if (window.ResizeObserver) new ResizeObserver(redraw).observe(canvas);
  canvas.repaint = redraw; // ui.js repaintCharts
}

function concatBytes(parts) {
  let n = 0;
  for (const p of parts) n += p.length;
  const out = new Uint8Array(n);
  let o = 0;
  for (const p of parts) {
    out.set(p, o);
    o += p.length;
  }
  return out;
}

// logGet requests a download keeps on their way. The device answers them one after the other on
// the connection, so while it reads one piece the next reply is already travelling: the time per
// piece drops from (device + network round trip) to about the device's time. A STOP sent during a
// download waits behind at most LOG_AHEAD - 1 pieces on the device (a few tens of milliseconds);
// downloads only run in manual mode with the motor off.
const LOG_AHEAD = 5;

// Chrome and Edge 80 to 102 have DecompressionStream, but not this format of it.
const CAN_UNPACK = (() => {
  try {
    return !!new DecompressionStream('deflate-raw');
  } catch (e) {
    return false;
  }
})();

// The bytes of a logGet reply; the browser unpacks them if the device packed them.
async function unpack(r) {
  if (!r.deflate) return r.bytes || [];
  const s = new Blob([r.bytes]).stream().pipeThrough(new DecompressionStream('deflate-raw'));
  return new Uint8Array(await new Response(s).arrayBuffer());
}

/*
 * Reads a recording into job.parts, up to LOG_AHEAD logGets on their way at once. The pieces are
 * taken strictly in order: each is checked against its CRC-32 and its offset, and only then added.
 * Anything wrong with a piece (a bad CRC, a dropped connection, a missing answer) forgets every
 * request still on its way (their replies are ignored when they come) and goes on from the same
 * offset, one request first: each logGet stands alone on the device.
 */
async function fetchLog(job, progress) {
  job.retries = 0;
  let fails = 0;
  let ahead = []; // requests on their way, oldest first: { offset, reply }
  let next = job.offset; // the offset the next request asks for
  const ask = (offset) => ({
    offset,
    reply: conn.request('logGet', { name: job.name, offset, length: LOG_PIECE, binary: true, deflate: CAN_UNPACK }, { timeout: 6000 }).then((r) => ({ r }), (e) => ({ e })),
  });
  const restart = () => {
    ahead = [];
    next = job.offset;
  };
  for (;;) {
    if (job.cancelled) throw new DeviceError('cancelled');
    // The first request alone; then more only up to the size the device last gave.
    if (!ahead.length) {
      ahead.push(ask(next));
      next += LOG_PIECE;
    }
    while (ahead.length < LOG_AHEAD && fails === 0 && job.size > 0 && next < job.size) {
      ahead.push(ask(next));
      next += LOG_PIECE;
    }
    const want = ahead.shift();
    const { r, e } = await want.reply;
    if (job.cancelled) throw new DeviceError('cancelled');
    if (e) {
      if (e.code === 'bad_offset' && job.offset === 0 && e.reply && e.reply.size === 0) return;
      const transient = e.code === 'disconnected' || e.code === 'no_answer' || e.code === 'no_memory';
      if (!transient || ++fails > 10) throw e;
      job.retries++;
      restart();
      progress();
      for (let i = 0; i < 240 && !conn.open && !job.cancelled; i++) await sleep(250);
      await sleep(300);
      continue;
    }
    const bytes = await unpack(r).catch(() => []);
    if (job.cancelled) throw new DeviceError('cancelled');
    // The next offset is counted here; a reply whose own differs is a bad piece.
    if (want.offset !== job.offset || r.offset !== job.offset || bytes.length !== r.length || r.next !== job.offset + bytes.length ||
      crc32(bytes) !== r.crc32 >>> 0) {
      if (++fails > 10) throw new DeviceError('crc_mismatch');
      job.retries++;
      restart();
      continue;
    }
    fails = 0;
    job.parts.push(bytes);
    job.crc = crc32(bytes, job.crc);
    job.offset += bytes.length;
    job.size = r.size;
    progress();
    if (r.eof || job.offset >= r.size || !bytes.length) return;
    // A piece shorter than asked for (the device's choice) leaves the requests on their way at
    // the wrong offsets: start again from here.
    if (ahead.length && ahead[0].offset !== job.offset) restart();
  }
}

pages.push(pageRecordings);
