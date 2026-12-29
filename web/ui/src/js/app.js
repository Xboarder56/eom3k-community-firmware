// app.js: start-up; the sync after every connect; polling; a hidden tab; other tabs; restart.

// The Bluetooth build (build_page.py --pages) has its own connection instead (ble_ui.js).
// @ws-begin
const conn = new Conn(wsUrl());
// @ws-end

let readingsRate = 10;
// Readings at 30 a second fall back to 10 when the device drops at least FAST_DROP_MAX of them
// within FAST_DROP_SPAN_MS (5 % of the 300 due), as getState readingsDropped shows; 30 is tried
// again after FAST_RETRY_MS. One dropped now and then (a phone's Wi-Fi) is not a reason.
const FAST_DROP_SPAN_MS = 10000;
const FAST_DROP_MAX = 15;
const FAST_RETRY_MS = 120000;
let fastRefusedUntil = 0; // Date.now() until which 30 a second is not asked for
let fastToldOnce = false;
let dropHist = []; // [Date.now(), readingsDropped] from the state polls at 30 a second
let lastPoll = 0;
let hiddenTimer = 0;
let seenAt = 0; // performance.now() when this connection opened, or the tab was shown again
let askedAt = 0; // when readings that stopped coming were last asked for again

function readingsHz() {
  return readingsRate;
}

// Readings: 10 a second; 30 while the Live page shows its 30 s window, unless the device kept
// dropping readings at that rate (then 10 for FAST_RETRY_MS, and 30 tried again).
function wantHz() {
  return Date.now() >= fastRefusedUntil && pageLive.chart && pageLive.chart.visible && pageLive.chart.windowMs <= 30000 ? 30 : 10;
}

function setReadingsHz(hz) {
  if (hz === readingsRate) return;
  readingsRate = hz;
  dropHist = [];
  subscribe();
}

// Asks for the readings; rejects if the device did not take it.
function askReadings() {
  if (!conn.open) return Promise.resolve();
  // Hidden, or a recording being downloaded: no readings (the download's pieces go faster).
  if (document.hidden || pageRecordings.job) {
    conn.send({ streamReadings: false });
    return Promise.resolve();
  }
  return conn.request('streamReadings', { hz: readingsRate }, { timeout: 4000 });
}

const subscribe = () => askReadings().catch((e) => toastError(e, 'Readings'));

async function readState() {
  const s = await conn.request('getState', {}, { timeout: 5000 });
  ingestState(s);
  renderStatusPills();
  return s;
}

async function refreshState() {
  if (!conn.open) return null;
  try {
    return await readState();
  } catch (e) {
    return null;
  }
}

async function refreshConfig() {
  ingestConfig(await conn.request('configList'));
}

// ---- settings schema: read once per firmware version (kept in this browser, localStorage eom.schema) ----
// 19 KB in 7 replies, over a second on Phone Link. One firmware's at a time: { fw, items }. What depends
// on the device's settings (limits) is read again at every connect (refreshSchemaLimits).

function setSchema(items) {
  const by = {};
  for (const it of items) {
    by[it.key] = it;
    if (it.secret) SECRET_KEYS.add(it.key);
  }
  store.schemaOrder = items.map((it) => it.key);
  store.set('schema', by);
}

// Also says whether that was all of it: a part is good enough for now, but not to be kept.
async function readSchema(help) {
  let items = [];
  let offset = 0;
  let total = null;
  for (let i = 0; i < 20; i++) {
    const r = await conn.request('configSchema', { offset, help }, { timeout: 8000 });
    items = items.concat(r.items || []);
    total = r.total;
    if (r.next == null || r.next <= offset) break;
    offset = r.next;
  }
  return { items, whole: items.length > 0 && items.length === total };
}

const keepSchema = (items) => store_put('schema', { fw: store.info.fwVersion, items });

async function loadSchema() {
  const kept = store_get('schema', null);
  const cached = !!kept && kept.fw === store.info.fwVersion && Array.isArray(kept.items) && kept.items.length > 0;
  if (cached) {
    store.schemaKept = true;
    setSchema(kept.items);
  } else {
    const { items, whole } = await readSchema(true);
    store.schemaKept = whole;
    if (whole) keepSchema(items);
    setSchema(items);
  }
  return cached;
}

// Limits that depend on other settings (Motor Min Speed and Motor Max Speed, the rhythm interval).
async function refreshSchemaLimits() {
  try {
    const { items } = await readSchema(false);
    for (const it of items) {
      const old = store.schema && store.schema[it.key];
      if (!old) continue;
      for (const k of ['min', 'max', 'minNonZero']) {
        if (it[k] === undefined) delete old[k];
        else old[k] = it[k];
      }
    }
    const fields = Object.values(pageSettings.fields).concat(pageSettings.twins || [], Object.values(liveCtl.qf || {}));
    for (const f of fields) {
      if (!f.input || f.item.type !== 'int') continue;
      for (const k of ['min', 'max']) {
        if (f.item[k] == null) f.input.removeAttribute(k);
        else f.input.setAttribute(k, f.item[k]);
      }
      f.meta();
    }
    if (store.schemaKept) keepSchema(store.schemaOrder.map((k) => store.schema[k]));
  } catch (e) {
    // the old limits stay; the device corrects a value outside the new ones
  }
}

// ---- after every connect: read everything again ----

// What the device says when it could do it a little later: worth asking again.
const askAgain = (e) => /^(no_answer|no_memory|busy|updating|timeout|ble_busy|ble_frame_error)$/.test(e.code);
let readRun = 0; // the steps under way; a newer run ends them
let reading = false;

// Runs the steps in order. One that fails is tried again every 3 s, as long as this connection lasts:
// without it the page would show old values as if they were the device's.
async function readSteps(steps) {
  const run = ++readRun;
  let told = false;
  reading = true;
  for (const step of steps) {
    for (;;) {
      if (run !== readRun) return;
      try {
        await step();
        break;
      } catch (e) {
        if (run !== readRun) return;
        const again = askAgain(e);
        if (!told && e.code !== 'disconnected') toastError(e, again ? 'Reading the device, trying again' : 'Reading the device');
        told = true;
        if (!again) {
          reading = false;
          return;
        }
        await sleep(3000);
      }
    }
  }
  reading = false;
}

const openSteps = [
  async () => {
    const info = await conn.request('info', {}, { timeout: 5000 });
    store.set('info', info);
    conn.maxFrame = info.maxFrame || 4096;
    const f = info.features || [];
    if (!f.includes('getState') || !f.includes('configSchema')) toast('This firmware is older than this page: some parts will not work.', 'warn', 10000);
  },
  askReadings,
  () => conn.request('streamEvents', {}, { timeout: 4000 }).catch((e) => {
    if (askAgain(e)) throw e; // else older firmware
  }),
  readState,
  refreshConfig,
  async () => {
    // Some limits follow other settings (Motor Min Speed up to Motor Max Speed): a schema kept
    // from before gets them afresh.
    let fresh = false;
    if (!store.schema || store.schemaFw !== store.info.fwVersion) {
      fresh = !(await loadSchema());
      store.schemaFw = store.info.fwVersion;
    }
    if (!fresh) await refreshSchemaLimits();
    if (currentPage && currentPage.show) currentPage.show();
  },
];

function onOpen() {
  dropHist = [];
  seenAt = performance.now();
  readSteps(openSteps);
}

async function restartDevice() {
  const net = store.restartKeys.some((k) => /^(wifi_|hostname|websocket_port|use_ssl|ssl_|mdns)/.test(k));
  const gone = overWifi() && store.config && store.config.wifi_on === false;
  const ok = await confirmDialog('Restart the device?',
    (gone ? 'Wi-Fi is off in the settings. ' + WIFI_OFF_TEXT : 'Back in 10 to 20 seconds; this page connects again by itself.') + ' A running recording is saved first.' +
    (store.notSaved ? ' The settings are not saved: ' + notSavedText() : '') +
    (net && !gone ? ' Network settings have changed: the device may come back at another address, where this page cannot find it.' : ''),
    'Restart', true);
  if (!ok) return;
  try {
    const r = await conn.request('restart', {}, { timeout: 5000 });
    toast('Restarting' + (r.recording ? ': the recording is saved first.' : '.'), 'ok', 9000);
  } catch (e) {
    if (e.code === 'session_active') {
      await dialog('Not restarted', 'The device does not restart while a session runs (automatic or plugin mode, or the motor on). Press STOP, or switch to Manual with the motor off, then restart.',
        [{ label: 'OK', value: true, kind: 'primary' }]);
      return;
    }
    // Firmware before 2.1.1-dev.15 restarts at once without a reply.
    if (e.code === 'disconnected' || e.code === 'no_answer') {
      toast('Restarting.', 'ok');
      return;
    }
    throw e;
  }
}

// ---- other tabs of this page: each holds a connection, and the device has four ----

const tabs = {
  id: Math.random().toString(36).slice(2),
  peers: new Map(),
  init() {
    if (!window.BroadcastChannel) return;
    this.ch = new BroadcastChannel('eom-ui');
    this.ch.onmessage = (e) => {
      const m = e.data || {};
      if (!m.id || m.id === this.id) return;
      if (m.bye) this.peers.delete(m.id);
      else {
        this.peers.set(m.id, Date.now());
        if (m.hello) this.announce(false);
      }
      this.update();
    };
    this.announce(true);
    setInterval(() => {
      this.announce(false);
      this.update();
    }, 10000);
    window.addEventListener('pagehide', () => this.ch.postMessage({ id: this.id, bye: true }));
  },
  // Only a tab that holds a connection says so.
  announce(hello) {
    if (this.ch && conn.state !== 'paused') this.ch.postMessage({ id: this.id, hello });
  },
  update() {
    const now = Date.now();
    for (const [k, t] of this.peers) if (now - t > 25000) this.peers.delete(k);
    const other = this.peers.size > 0;
    if (other !== !!store.otherTabs) {
      store.otherTabs = other;
      renderBanners();
    }
  },
};

// A hidden tab stops its readings at once, and gives its connection back after two minutes (20 s
// if this page is open in another tab), unless a download or an upload is running.
function pauseIfIdle() {
  if (!document.hidden) return;
  if (pageRecordings.job || pagePlugins.uploading || store.updating) {
    hiddenTimer = setTimeout(pauseIfIdle, 30000);
    return;
  }
  conn.pause();
}

function onVisibility() {
  clearTimeout(hiddenTimer);
  if (document.hidden) {
    if (conn.open) conn.send({ streamReadings: false });
    hiddenTimer = setTimeout(pauseIfIdle, store.otherTabs ? 20000 : 120000);
    return;
  }
  // A connection can have died while the phone slept: over Wi-Fi it gets 3 s to answer, not 9 (tick).
  conn.lastMsgAt = Date.now() - (overWifi() ? 6000 : 0);
  seenAt = performance.now();
  if (conn.open) {
    subscribe();
    if (!reading) readSteps([readState, refreshConfig]);
  } else {
    conn.now();
  }
  tabs.announce(false);
}

function tick() {
  if (conn.state === 'waiting') renderConn();
  if (fastRefusedUntil && Date.now() >= fastRefusedUntil) {
    fastRefusedUntil = 0;
    setReadingsHz(wantHz());
  }
  renderStatusPills();
  if (onPage('recordings')) pageRecordings.renderStatus();
  if (!conn.open || document.hidden) return;
  const now = Date.now();
  if (store.crowded && now - conn.openAt > LASTED_MS) setCrowded(false);
  const t = performance.now();
  const last = Math.max(seenAt, store.reading ? store.reading.at : 0);
  if (t - last > 2500) {
    pageLive.stale(true);
    // Asked for, and none come: again every 5 s.
    if (t - last > 5000 && t - askedAt > 5000 && !reading && !pageRecordings.job && !pagePlugins.uploading && !store.updating) {
      askedAt = t;
      askReadings().catch(() => undefined);
    }
  }
  // A connection with no message for 9 s (readings, or this poll's replies) has gone without a
  // close, as when Wi-Fi drops: give it up and connect again. During a plugin install the device's
  // web server sends nothing while it waits for the plugin to load (up to about 25 s, then the
  // last piece's reply): dropping it then would report a failed install of a file that is in place.
  if (now - conn.lastMsgAt > (pagePlugins.uploading ? 35000 : 9000)) {
    conn.restart();
    return;
  }
  // Faster on the Live page with an inflation target set: the reading is watched while pumping.
  const infl = onPage('live') && store.state && store.state.inflation && store.state.inflation.target;
  const every = onPage('device') || onPage('recordings') || infl ? 2000 : 5000;
  if (now - lastPoll >= every && !store.updating) {
    lastPoll = now;
    refreshState();
  }
}

function setCrowded(on) {
  store.crowded = on;
  renderBanners();
}

function init() {
  restartLoad();
  buildPages();
  bindStop();
  bindTheme();
  bindDrop();
  conn.on('state', renderConn);
  conn.on('open', onOpen);
  conn.on('close', (closed) => {
    readRun++;
    // Closed by the device with all its connections in use: the one a new page or app pushed out.
    if (closed && store.state && store.state.clients >= 4) setCrowded(true);
  });
  conn.on('readings', (r) => {
    ingestReading(r);
    stopCtl.observe(r);
  });
  conn.on('configList', ingestConfig);
  conn.on('event', ingestEvent);
  conn.on('deviceError', (e) => toastError(e));
  conn.on('stop', (r) => stopCtl.replied(r));
  store.on('restartKeys', renderBanners);
  store.on('notSaved', renderBanners);
  // This page came with the firmware it first met (over Wi-Fi: with the Bluetooth build it did not).
  let fw = null;
  store.on('info', (i) => {
    fw = fw || i.fwVersion;
    store.newFw = overWifi() && fw !== i.fwVersion;
    renderBanners();
  });
  store.on('knobLight', renderKnobLight);
  store.on('state', (s) => {
    renderStatusPills();
    if (typeof s.readingsDropped !== 'number') return;
    // The count (this connection's, since it opened) against the oldest poll at 30 a second within
    // the last FAST_DROP_SPAN_MS: the first poll after the switch is the base.
    if (readingsRate > 10) {
      const now = Date.now();
      dropHist.push([now, s.readingsDropped]);
      while (now - dropHist[0][0] > FAST_DROP_SPAN_MS) dropHist.shift();
      if (s.readingsDropped - dropHist[0][1] >= FAST_DROP_MAX) {
        fastRefusedUntil = now + FAST_RETRY_MS;
        setReadingsHz(10);
        // Said once per page: the Device page counts the drops.
        if (!fastToldOnce) toast("Readings at 10 a second: the connection couldn't keep up with 30.", '', 6000);
        fastToldOnce = true;
      }
    }
  });
  store.on('deviceRestarted', () => {
    setNotSaved(null);
    toast('The device has restarted.', 'ok');
    pageLive.chart.reset();
  });
  $('#conn-pill').addEventListener('click', () => conn.now());
  // The lock pill opens the Device page, where Unlock is.
  $('#lock-pill').addEventListener('click', () => (location.hash = '#device'));
  document.addEventListener('visibilitychange', onVisibility);
  setInterval(tick, 1000);
  tabs.init();
  renderConn();
  conn.connect();
}

init();
