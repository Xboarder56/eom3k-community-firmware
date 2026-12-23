// page_device.js: the device buttons' lock (setLock), firmware, Wi-Fi, SD card, the clock (time,
// setTime), connections (clientList), saving the settings file, restart, and, folded, diagnostics
// (getState). Not off while the device's buttons are locked: Unlock is here, first. On a wide
// screen the short lists sit side by side (style.css).

const RESET_REASONS = {
  poweron: 'switched on',
  sw: 'restarted (menu, restart command or update)',
  panic: 'crashed',
  task_wdt: 'watchdog (a task hung)',
  int_wdt: 'watchdog (interrupts)',
  wdt: 'watchdog',
  brownout: 'supply voltage too low',
  deepsleep: 'woke from deep sleep',
  ext: 'external reset',
  sdio: 'SDIO reset',
  unknown: 'unknown',
};

function kv(rows) {
  return h('dl.kv', null, rows.filter(Boolean).map((r) => [h('dt', { text: r[0] }), h('dd', { text: r[1] == null ? '-' : r[1], class: r[2] || null })]));
}

function stackText(v) {
  if (v == null) return 'not started';
  return v + ' B' + (v < 512 ? ' (very low)' : '');
}

// getState's cores (2.1.3+): the control loop and the plugins on core 1, the web server on core 0.
function coresRight(c) {
  return c.main === 1 && (c.plugin == null || c.plugin === 1) && c.httpd === 0;
}

function coresText(c) {
  const one = (v) => (v == null ? 'not started' : v < 0 ? 'either' : String(v));
  return 'control ' + one(c.main) + ', plugins ' + one(c.plugin) + ', web ' + one(c.httpd) + (coresRight(c) ? '' : ' (should be 1, 1 and 0)');
}

// getState's cpu (2.1.3+): percent of each core over the last 5 s, and the highest so far.
function cpuRows(c) {
  if (!c) return [];
  return [
    ['Processor, control core', c.core1 + ' % (control ' + c.main + ' %, plugins ' + c.plugin + ' %), most ' + c.core1Max + ' %', c.core1Max > 85 ? 'warn-text' : null],
    ['Processor, network core', c.core0 + ' %, most ' + c.core0Max + ' %'],
  ];
}

// btOn is the setting; btRunning (2.1.3+) whether Bluetooth actually runs. Older firmware has
// only btOn.
function btText(s) {
  if (s.btRunning === undefined) return s.btOn ? 'on' : 'off';
  if (s.btRunning) return 'on';
  return s.btOn ? 'on in settings, not running' : 'off';
}

const pageDevice = {
  id: 'device',
  title: 'Device',
  icon: 'device',
  build(fs) {
    this.infoBox = h('div');
    this.diag = h('div');
    this.clients = h('div.table-wrap');
    this.net = h('div');
    this.clock = h('div');
    this.lockBox = h('div');
    // Diagnostics fold away: figures for finding a fault, not for a session.
    const diag = h('details.group.across', { open: !!store_get('deviceDiag', false) }, h('summary', { text: 'Diagnostics' }), h('div.body', null, this.diag,
      h('button.small', { type: 'button', text: 'Reset control gap', title: 'Start measuring the longest control-loop gap afresh', onclick: (e) => busy(e.currentTarget, () => this.resetGap(), 'Reset') })));
    diag.addEventListener('toggle', () => store_put('deviceDiag', diag.open));
    add(fs,
      h('div.card', { id: 'device-lock' }, h('h2', { text: 'Device buttons' }), this.lockBox),
      h('div.card', null, h('h2', { text: 'Firmware' }), this.infoBox,
        // Not in the Bluetooth build (page_update.js).
        // @ws-begin
        fwUpdate.build(),
        // @ws-end
        null),
      h('div.card', null, h('h2', { text: 'Network and SD card' }), this.net),
      h('div.card', null, h('h2', { text: 'Clock' }), this.clock),
      h('div.card.across', null,
        h('div.row', null, h('h2.grow', { text: 'Connections' }), h('button.small', { type: 'button', text: 'Refresh', onclick: (e) => busy(e.currentTarget, () => this.loadClients(), 'Connections') })),
        this.clients),
      h('div.card.across', null,
        h('div.row', null,
          h('button', { type: 'button', text: 'Save settings to the card', title: 'Settings are saved by themselves a moment after a change; this writes the file now', onclick: (e) => busy(e.currentTarget, () => this.configSave(), 'Save') }),
          h('button.danger', { type: 'button', text: 'Restart the device', onclick: (e) => busy(e.currentTarget, restartDevice, 'Restart') }))),
      diag);
    store.on('info', () => this.renderInfo());
    store.on('state', (s) => {
      this.renderLock(s);
      if (onPage('device')) this.renderDiag(s);
    });
  },
  show() {
    this.renderInfo();
    if (store.state) this.renderDiag(store.state);
    if (conn.open) {
      refreshState();
      this.loadClients().catch((e) => toastError(e, 'Connections'));
      this.loadNet().catch((e) => toastError(e, 'Network'));
      this.loadClock().catch((e) => toastError(e, 'Clock'));
    }
  },
  renderInfo() {
    const i = store.info;
    if (!i) return;
    clear(this.infoBox, kv([
      ['Device', i.device],
      ['Firmware', i.fwVersion],
      ['Hardware', i.hwVersion],
      ['Serial', i.serial],
      ['API level', i.apiLevel],
      ['Connected to', conn.url],
    ]));
  },
  // From getState's lock, at every state: also a lock set by an app, or undone with BACK+OK.
  renderLock(s) {
    const l = s.lock || {};
    const k = (l.locked ? 'L' : 'U') + (l.reason || '');
    if (k === this.lockKey) return;
    this.lockKey = k;
    clear(this.lockBox, l.locked
      ? [h('div.row', null, h('b.grow', { text: 'Locked' + (l.reason ? ': ' + l.reason : '') }),
        h('button.primary', { type: 'button', text: 'Unlock', onclick: (e) => busy(e.currentTarget, () => setDeviceLock(false), 'Unlock') })),
      h('p.small.muted', { text: 'The device\'s own STOP button is off too. STOP on this page works.' })]
      : h('div.row', null, h('b.grow', { text: 'Unlocked' }),
        h('button', { type: 'button', text: 'Lock', onclick: (e) => busy(e.currentTarget, () => this.lock(), 'Lock') })));
  },
  async lock() {
    const ok = await confirmDialog('Lock the device buttons?', 'The device\'s buttons and knob then do nothing, its STOP button included, and this page\'s controls are off. STOP on this page keeps working. To undo: Unlock here, or hold BACK and OK on the device for 5 seconds.', 'Lock');
    if (ok) await setDeviceLock(true);
  },
  renderDiag(s) {
    const st = s.stacks || {};
    clear(this.diag, kv([
      ['Free heap', fmtBytes(s.freeHeap)],
      ['Least free heap', s.minFreeHeap != null ? fmtBytes(s.minFreeHeap) : null],
      ['Largest free block', s.largestFreeBlock != null ? fmtBytes(s.largestFreeBlock) : null],
      ['Last start', s.resetReason ? RESET_REASONS[s.resetReason] || s.resetReason : null, s.resetReason === 'panic' || /wdt|brownout/.test(s.resetReason || '') ? 'warn-text' : null],
      ['Running for', fmtDur(s.millis)],
      ['Longest control gap', s.controlGapMaxMs != null ? s.controlGapMaxMs + ' ms' + (s.controlGapMaxAt ? ' (at ' + fmtDur(s.controlGapMaxAt) + ')' : '') : null, s.controlGapMaxMs > 200 ? 'warn-text' : null],
      s.pluginGapMaxMs != null ? ['Longest wait of the plugin task', s.pluginGapMaxMs + ' ms' + (s.pluginGapMaxAt ? ' (at ' + fmtDur(s.pluginGapMaxAt) + ')' : ''), s.pluginGapMaxMs > 200 ? 'warn-text' : null] : null,
      ...cpuRows(s.cpu),
      s.cores ? ['Processor cores', coresText(s.cores), coresRight(s.cores) ? null : 'warn-text'] : null,
      ['Free stack, control', stackText(st.main), st.main != null && st.main < 512 ? 'warn-text' : null],
      ['Free stack, plugins', stackText(st.plugin), st.plugin != null && st.plugin < 512 ? 'warn-text' : null],
      ['Free stack, web', stackText(st.httpd), st.httpd != null && st.httpd < 512 ? 'warn-text' : null],
      ['Free stack, recorder', s.recordingWriterStackMin ? s.recordingWriterStackMin + ' B' : null],
      ['Readings dropped, this page', s.readingsDropped],
      ['Readings skipped, all', s.readingsSkipped],
      ['Recording rows lost', s.recordingDropped],
    ]));
    // With the network: the radios, and the card when the device has none (the card's size comes
    // with the network's own answer, loadNet).
    this.radios = ['Radios', 'Wi-Fi ' + (s.wifiOn ? 'on' : 'off') + ', Bluetooth ' + btText(s), s.btOn && s.btRunning === false ? 'warn-text' : null];
    this.renderNet();
  },
  async resetGap() {
    await conn.request('getState', { resetControlGap: true });
    toast('Control gap measurement restarted.', 'ok');
    await refreshState();
  },
  async loadClients() {
    const r = await conn.request('clientList');
    const list = r.clients || [];
    clear(this.clients, h('ul.files', null, list.map((c) => h('li', null,
      h('div.grow', null,
        h('div.fname', { text: (c.transport === 'ble' ? 'Phone, over Bluetooth' : (c.ip || '?') + ':' + c.port) + (c.you ? ' \u00b7 this page' : '') }),
        h('div.small.muted', { text: 'Open for ' + fmtDur(c.connectedMs) + ' \u00b7 readings ' + (c.readingsHz ? c.readingsHz + '/s' : 'off') + (c.readingsDropped ? ', ' + c.readingsDropped + ' dropped' : '') +
          ' \u00b7 events ' + (c.events ? 'on' : 'off') + ' \u00b7 last command ' + (c.lastCommandAgoMs != null ? fmtMs(c.lastCommandAgoMs) + ' ago' : 'none') }))))));
  },
  async loadNet() {
    this.wifi = await conn.request('getWiFiStatus');
    this.sd = await conn.request('getSDStatus');
    this.renderNet();
  },
  // The network's own answers (loadNet) and, from the state, the radios.
  renderNet() {
    const w = this.wifi;
    const sd = this.sd;
    if (!w || !sd) return;
    clear(this.net, kv([
      ['Wi-Fi network', w.ssid],
      ['Address', w.ip],
      ['Signal', w.connected ? w.rssi + ' dBm' : 'not connected'],
      this.radios,
      ['SD card', sd.sizeBytes ? fmtBytes(sd.sizeBytes) : 'none (read at power-on)'],
    ]));
  },
  async loadClock() {
    const t = await conn.request('time');
    const skew = Math.round(Date.now() / 1000 - t.time);
    const mine = browserTz();
    const here = !!mine && (t.timeZone === mine.tz || (mine.tz === '<+00>0' && t.timeZone === 'UTC0'));
    const rows = [
      ['Device time', t.timeValid ? t.local.slice(0, 19).replace('T', ' ') : 'not set'],
      t.timeValid ? ['Set by', t.synced ? 'time server' : 'an app (setTime)'] : null,
      ['Time zone', here ? mine.zone : tzWords(t.timeZone)],
      t.timeValid && Math.abs(skew) >= 2 ? ['Off from this browser', skew + ' s'] : null,
    ];
    const kids = [kv(rows)];
    // Both name the recordings. Without a time server the time is set from here too.
    const button = (text, title, zone, primary) => h('button.small' + (primary ? '.primary' : ''), { type: 'button', text, title,
      onclick: (e) => busy(e.currentTarget, () => this.setTime(!t.synced, zone), 'Clock') });
    if (!t.synced) kids.push(button('Set from this browser', 'Recordings get dates in their names once the clock is set', here ? null : mine, !t.timeValid));
    else if (mine && !here) kids.push(button('Use my time zone: ' + mine.zone, 'Recordings are named in local time', mine, t.timeZone === 'UTC0'));
    clear(this.clock, kids);
  },
  async setTime(clock, zone) {
    const r = await conn.request('setTime', Object.assign(clock ? { time: Math.floor(Date.now() / 1000) } : {}, zone ? { timeZone: zone.tz } : {}));
    const set = [r.timeSet ? 'Clock set.' : '', zone ? 'Time zone set to ' + zone.zone + '.' : ''].filter(Boolean).join(' ');
    toast((set || (r.synced ? 'The device has set its clock from a time server; it keeps that time.' : 'Clock not set.')) +
      (zone && !zone.exact ? ' Set it again after the next change to or from summer time: this zone has no fixed rule for it.' : ''), set && !(zone && !zone.exact) ? 'ok' : 'warn');
    await sleep(100); // the device takes a new zone at its next control step
    await this.loadClock();
  },
  async configSave() {
    const r = await conn.request('configSave');
    setNotSaved(null);
    toast('Settings written to ' + (r.path || 'the card') + '.', 'ok');
  },
};

pages.push(pageDevice);
