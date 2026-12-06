// page_recordings.js: start and stop the SD-card recording, marks, the list of recordings,
// downloads (logGet, 2 KB at a time, each piece checked against its CRC-32) and a quick chart.

const LOG_PIECE = 2048;

const pageRecordings = {
  id: 'recordings',
  title: 'Recordings',
  short: 'Records', // in the tab bar of a narrow phone
  icon: 'rec',
  job: null,
  build(fs, free) {
    this.status = h('p', { text: '-' });
    this.startBtn = h('button.primary', { type: 'button', text: 'Start recording', onclick: (e) => busy(e.currentTarget, () => this.start(), 'Start') });
    this.stopBtn = h('button.danger', { type: 'button', text: 'Stop recording', onclick: (e) => busy(e.currentTarget, () => this.stop(), 'Stop') });
    this.marks = h('div.marks', null, [1, 2, 3, 4, 5, 6, 7, 8, 9].map((i) => h('button', { type: 'button', text: String(i), 'aria-label': 'Mark ' + i, onclick: (e) => busy(e.currentTarget, () => this.mark(i), 'Mark') })));
    this.list = h('div.table-wrap');
    this.more = h('button', { type: 'button', text: 'Load more', hidden: true, onclick: (e) => busy(e.currentTarget, () => this.load(true), 'Recordings') });
    this.jobCard = h('div.card', { hidden: true });
    this.chartCard = h('div.card', { hidden: true });
    add(fs,
      h('div.card', null, h('h2', { text: 'SD-card recording' }), this.status, h('div.row', null, this.startBtn, this.stopBtn),
        h('h3', { text: 'Marks' }), h('p.small.muted', { text: 'Writes mark1 to mark9 into the running recording, to note a moment.' }), this.marks),
      h('div.card', null,
        h('div.row', null, h('h2.grow', { text: 'Recordings on the card' }), h('button.small', { type: 'button', text: 'Refresh', onclick: (e) => busy(e.currentTarget, () => this.load(false), 'Recordings') })),
        this.list, this.more));
    // Outside the fieldset: Cancel must work while the connection is down.
    add(free, this.jobCard, this.chartCard);
    store.on('state', () => this.renderStatus());
    store.on('event', (e) => e.name === 'mark' && onPage('recordings') && toast('Mark ' + e.value + (e.recording ? ' written.' : ': no recording running.')));
  },
  show() {
    this.renderStatus();
    if (conn.open) this.load(false).catch((e) => toastError(e, 'Recordings'));
  },

  renderStatus() {
    const s = store.state;
    if (!s) return;
    const rec = !!s.recording;
    let text;
    if (this.pending) text = this.pending;
    else if (rec) text = 'Recording ' + (s.recordingName || '(opening the file)') + ', ' + fmtDur((s.recordingElapsedMs || 0) + (s.at ? Date.now() - s.at : 0)) + (s.recordingDropped ? ', ' + s.recordingDropped + ' rows lost (card too slow)' : '');
    else if (s.recordingName) text = 'Saving ' + s.recordingName + '...';
    else if (s.sdCard === false) text = 'No SD card. The card is only read at power-on.';
    else text = 'Not recording.';
    setText(this.status, text);
    this.startBtn.hidden = rec;
    this.stopBtn.hidden = !rec;
    for (const b of this.marks.children) b.disabled = !rec;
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
      await this.load(false);
    }
  },
  async mark(i) {
    const r = await conn.request('mark', { id: i });
    if (!onPage('recordings')) return;
    toast(r.recording ? 'Mark ' + i + ' written.' : 'No recording running: mark not written.', r.recording ? 'ok' : 'warn');
  },

  // ---- list ----
  async load(more) {
    const offset = more && this.next ? this.next : 0;
    const r = await conn.request('logList', { offset });
    this.logs = more ? (this.logs || []).concat(r.logs || []) : r.logs || [];
    this.next = r.next;
    this.more.hidden = r.next == null;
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
      const crcText = 'CRC-32 ' + hex8(job.crc) + ', every piece checked';
      if (chart) {
        this.showChart(job);
        clear(this.jobCard, h('p', { text: 'Read ' + l.name + ': ' + fmtBytes(job.offset) + ', ' + crcText + '.' }),
          h('button', { type: 'button', text: 'Save the file', onclick: () => saveFile(job.name, job.parts, 'text/csv') }));
      } else {
        saveFile(job.name, job.parts, 'text/csv');
        clear(this.jobCard, h('p', { text: 'Downloaded ' + l.name + ': ' + fmtBytes(job.offset) + ', ' + crcText + '.' }));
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
    const text = new TextDecoder().decode(concatBytes(job.parts));
    const lines = text.split('\n');
    const head = (lines[0] || '').trim().split(',');
    const col = (n) => head.indexOf(n);
    const ci = { t: col('millis'), a: col('arousal'), l: col('sensitivity_threshold'), p: col('pressure'), m: col('motor_speed'), e: col('events') };
    const d = { t: [], arousal: [], limit: [], pressure: [], motor: [] };
    const marks = [];
    // The summary: time in a session (automatic or plugin mode, by the mode events; the first row
    // names the mode), time the motor ran, denials and the longest stretch without one.
    const sum = { denials: 0, amax: 0, sessionMs: 0, motorMs: 0, gapMs: 0, orgasmAt: null, orgasms: 0 };
    let inSession = false;
    let lastT = null;
    let lastDenial = null;
    for (let i = 1; i < lines.length; i++) {
      const c = lines[i].split(',');
      if (c.length < head.length - 1) continue;
      const t = Number(c[ci.t]);
      if (!Number.isFinite(t)) continue;
      const motor = Number(c[ci.m]) || 0;
      d.t.push(t);
      d.arousal.push(Number(c[ci.a]) || 0);
      d.limit.push(Number(c[ci.l]) || 0);
      d.pressure.push(Number(c[ci.p]) || 0);
      d.motor.push(motor);
      sum.amax = Math.max(sum.amax, d.arousal[d.arousal.length - 1]);
      // A gap in the rows (the card fell behind) is not counted either way.
      const dt = lastT != null && t - lastT < 2000 ? t - lastT : 0;
      lastT = t;
      if (inSession) sum.sessionMs += dt;
      if (motor > 0) sum.motorMs += dt;
      const ev = ci.e >= 0 ? (c[ci.e] || '').trim() : '';
      if (!ev) continue;
      for (const name of ev.split('|')) {
        if (name === 'mode_auto' || name === 'mode_plugin') {
          inSession = true;
          if (lastDenial == null) lastDenial = t;
        } else if (name === 'mode_manual') {
          inSession = false;
        } else if (name === 'denial') {
          sum.denials++;
          if (lastDenial != null) sum.gapMs = Math.max(sum.gapMs, t - lastDenial);
          lastDenial = t;
        } else if (name === 'orgasm') {
          sum.orgasms++;
          if (sum.orgasmAt == null) sum.orgasmAt = t;
        }
        const m = name === 'denial' ? 'D' : name === 'orgasm' ? 'O' : name === 'edge' ? 'E' : name === 'calibration' ? 'C' : name.startsWith('mark') ? 'M' + name.slice(4) : '';
        if (m) marks.push({ t, label: m });
      }
    }
    this.chartCard.hidden = false;
    if (d.t.length < 2) {
      clear(this.chartCard, h('h2', { text: job.name }), h('p.muted', { text: 'No rows to chart.' }));
      return;
    }
    const first = d.t[0];
    const end = d.t[d.t.length - 1];
    const len = end - first;
    // Older files have no mode events: the motor's time stands in for the session's.
    const sess = sum.sessionMs || sum.motorMs;
    const facts = [
      ['Length', fmtDur(len)],
      ['In a session', fmtDur(sess)],
      ['Motor running', fmtDur(sum.motorMs) + (sess ? ' (' + Math.min(100, Math.round((sum.motorMs / sess) * 100)) + '%)' : '')],
      ['Denials', sum.denials + (sum.denials > 1 && sess ? ', one every ' + fmtDur(sess / sum.denials) : '')],
      sum.denials > 1 ? ['Longest without one', fmtDur(sum.gapMs)] : null,
      ['Orgasm reported', sum.orgasms ? 'at ' + fmtDur(sum.orgasmAt - first) + (sum.orgasms > 1 ? ' (' + sum.orgasms + ' reports)' : '') : 'no'],
      ['Highest arousal', sum.amax],
    ].filter(Boolean);

    // The view: all of it, or a span that the slider moves along it.
    const view = { span: 0, at: 0 };
    const spans = [[0, 'All'], [1800000, '30 min'], [600000, '10 min'], [120000, '2 min']].filter((o) => o[0] < len);
    const canvas = h('canvas.chart.tall', { role: 'img', 'aria-label': 'Chart of the recording ' + job.name });
    const pos = h('input', { type: 'range', min: 0, max: 1000, value: 0, hidden: true, 'aria-label': 'Move along the recording' });
    const draw = () => {
      const t0 = view.span ? first + (len - view.span) * view.at : first;
      drawChart(canvas, d, t0, view.span ? t0 + view.span : end, marks, (a, b) => clockLabels(a - first, b - first).map((l) => ({ t: l.t + first, text: l.text })));
    };
    pos.addEventListener('input', () => {
      view.at = Number(pos.value) / 1000;
      draw();
    });
    const zoom = spans.length > 1 ? h('select', { 'aria-label': 'Time span shown', onchange: (e) => {
      view.span = Number(e.target.value);
      pos.hidden = !view.span;
      draw();
    } }, spans.map((o) => h('option', { value: o[0], text: o[1] }))) : null;
    const key = (c, t) => h('span', null, h('i', { style: 'background:var(' + c + ')' }), t);
    clear(this.chartCard,
      h('div.row', null, h('h2.grow', { text: job.name }), zoom, h('button.small', { type: 'button', text: 'Close', onclick: () => {
        this.chartCard.hidden = true;
      } })),
      h('dl.facts', null, facts.map((f) => h('div', null, h('dt', { text: f[0] }), h('dd', { text: f[1] })))),
      canvas, pos,
      h('div.legend', null, key('--c-arousal', 'arousal'), key('--c-limit', 'limit'), key('--c-pressure', 'pressure'), key('--c-motor', 'motor'),
        key('--c-event', 'D denial'), key('--c-orgasm', 'O orgasm'), key('--text', 'M mark, C calibration'), key('--c-pressure', 'short tick: a clench')));
    requestAnimationFrame(draw);
    if (window.ResizeObserver) new ResizeObserver(draw).observe(canvas);
    this.chartCard.scrollIntoView({ block: 'start', behavior: 'smooth' });
  },
};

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
const LOG_AHEAD = 3;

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
    reply: conn.request('logGet', { name: job.name, offset, length: LOG_PIECE }, { timeout: 6000 }).then((r) => ({ r }), (e) => ({ e })),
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
    const bytes = b64decode(r.data || '');
    if (want.offset !== job.offset || r.offset !== job.offset || bytes.length !== r.length || crc32(bytes) !== r.crc32 >>> 0) {
      if (++fails > 10) throw new DeviceError('crc_mismatch');
      job.retries++;
      restart();
      continue;
    }
    fails = 0;
    job.parts.push(bytes);
    job.crc = crc32(bytes, job.crc);
    job.offset = r.next;
    job.size = r.size;
    progress();
    if (r.eof || job.offset >= r.size || !bytes.length) return;
    // A piece shorter than asked for (the device's choice) leaves the requests on their way at
    // the wrong offsets: start again from here.
    if (ahead.length && ahead[0].offset !== job.offset) restart();
  }
}

pages.push(pageRecordings);
