// page_device.js: firmware, the device buttons' lock (setLock), diagnostics (getState),
// connections (clientList), Wi-Fi, SD card, the clock (time, setTime), saving the settings file,
// restart. Not off while the device's buttons are locked: Unlock is here.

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
    add(fs,
      h('div.card', null, h('h2', { text: 'Firmware' }), this.infoBox),
      h('div.card', { id: 'device-lock' }, h('h2', { text: 'Device buttons' }), this.lockBox),
      h('div.card', null,
        h('div.row', null, h('h2.grow', { text: 'Diagnostics' }),
          h('button.small', { type: 'button', text: 'Reset control gap', title: 'Start measuring the longest control-loop gap afresh', onclick: (e) => busy(e.currentTarget, () => this.resetGap(), 'Reset') })),
        this.diag),
      h('div.card', null,
        h('div.row', null, h('h2.grow', { text: 'Connections' }), h('button.small', { type: 'button', text: 'Refresh', onclick: (e) => busy(e.currentTarget, () => this.loadClients(), 'Connections') })),
        h('p.small.muted', { text: 'Every WebSocket connection to the device. It has four sockets in all; this page uses one.' }),
        this.clients),
      h('div.card', null, h('h2', { text: 'Network and SD card' }), this.net),
      h('div.card', null, h('h2', { text: 'Clock' }), this.clock),
      h('div.card', null, h('h2', { text: 'Settings file and restart' }),
        h('p.small.muted', { text: 'Settings are saved to the card by themselves a moment after a change. Save now writes the file at once.' }),
        h('div.row', null,
          h('button', { type: 'button', text: 'Save settings to the card now', onclick: (e) => busy(e.currentTarget, () => this.configSave(), 'Save') }),
          h('button.danger', { type: 'button', text: 'Restart the device', onclick: (e) => busy(e.currentTarget, restartDevice, 'Restart') }))));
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
      ? [h('p', null, h('b', { text: 'Locked' + (l.reason ? ': ' + l.reason : '') + '.' }),
        ' The device\'s buttons and knob do nothing, its STOP button included. STOP on this page works. This page\'s controls that change the device are off until you unlock.'),
        h('button.primary', { type: 'button', text: 'Unlock', onclick: (e) => busy(e.currentTarget, () => setDeviceLock(false), 'Unlock') })]
      : [h('p', null, h('b', { text: 'Unlocked.' }), ' The device\'s buttons and knob work.'),
        h('button', { type: 'button', text: 'Lock', onclick: (e) => busy(e.currentTarget, () => this.lock(), 'Lock') })]);
  },
  async lock() {
    const ok = await confirmDialog('Lock the device buttons?', 'The buttons and the knob on the device then do nothing, its STOP button included, and this page\'s controls that change the device are off. STOP on this page keeps working. To undo: Unlock here, or hold BACK and OK on the device for 5 seconds.', 'Lock');
    if (ok) await setDeviceLock(true);
  },
  renderDiag(s) {
    const st = s.stacks || {};
    clear(this.diag, kv([
      ['Free heap', fmtBytes(s.freeHeap)],
      ['Least free heap', s.minFreeHeap != null ? fmtBytes(s.minFreeHeap) : null],
      ['Largest free block', s.largestFreeBlock != null ? fmtBytes(s.largestFreeBlock) : null],
      ['Wi-Fi signal', s.wifiRssi != null ? s.wifiRssi + ' dBm' : 'not connected'],
      ['Last start', s.resetReason ? RESET_REASONS[s.resetReason] || s.resetReason : null, s.resetReason === 'panic' || /wdt|brownout/.test(s.resetReason || '') ? 'warn-text' : null],
      ['Running for', fmtDur(s.millis)],
      ['Longest control gap', s.controlGapMaxMs != null ? s.controlGapMaxMs + ' ms' + (s.controlGapMaxAt ? ' (at ' + fmtDur(s.controlGapMaxAt) + ')' : '') : null, s.controlGapMaxMs > 200 ? 'warn-text' : null],
      ['Least free stack: control', stackText(st.main), st.main != null && st.main < 512 ? 'warn-text' : null],
      ['Least free stack: plugins', stackText(st.plugin), st.plugin != null && st.plugin < 512 ? 'warn-text' : null],
      ['Least free stack: web', stackText(st.httpd), st.httpd != null && st.httpd < 512 ? 'warn-text' : null],
      ['Connections', s.clients != null ? s.clients + ' (' + s.readingsSubscribers + ' with readings)' : null],
      ['Readings dropped (this page)', s.readingsDropped],
      ['Readings skipped (all)', s.readingsSkipped],
      ['Recording rows lost', s.recordingDropped],
      ['Least free stack: recorder', s.recordingWriterStackMin ? s.recordingWriterStackMin + ' B' : null],
      ['SD card', s.sdCard === false ? 'none (read at power-on)' : 'present'],
      ['Detection', s.detection ? (s.detection.armed ? 'armed, ' : 'not armed, ') + (DETECT_NAMES[s.detection.state] || s.detection.state).toLowerCase() : null],
      ['Radios', 'Wi-Fi ' + (s.wifiOn ? 'on' : 'off') + ', Bluetooth ' + btText(s), s.btOn && s.btRunning === false ? 'warn-text' : null],
      ['Limit Scaling', s.calScale ? (s.calScale.enabled ? 'on, x' + (s.calScale.scalePermille / 1000).toFixed(2) : 'off') + (s.calScale.clench ? '; clench ' + s.calScale.clench + ', reference ' + s.calScale.ref : '; not calibrated') : null],
    ]));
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
        h('div.fname', { text: (c.ip || '?') + ':' + c.port + (c.you ? ' (this page)' : '') }),
        h('div.small.muted', { text: 'Open for ' + fmtDur(c.connectedMs) + ' \u00b7 readings ' + (c.readingsHz ? c.readingsHz + '/s' : 'off') + (c.readingsDropped ? ', ' + c.readingsDropped + ' dropped' : '') +
          ' \u00b7 events ' + (c.events ? 'on' : 'off') + ' \u00b7 last command ' + (c.lastCommandAgoMs != null ? fmtMs(c.lastCommandAgoMs) + ' ago' : 'none') }))))));
  },
  async loadNet() {
    const w = await conn.request('getWiFiStatus');
    const sd = await conn.request('getSDStatus');
    clear(this.net, kv([
      ['Wi-Fi network', w.ssid],
      ['Address', w.ip],
      ['Signal', w.connected ? w.rssi + ' dBm' : 'not connected'],
      ['SD card', sd.sizeBytes ? fmtBytes(sd.sizeBytes) : 'none'],
    ]));
  },
  async loadClock() {
    const t = await conn.request('time');
    const skew = Math.round(Date.now() / 1000 - t.time);
    const rows = [
      ['Device time', t.timeValid ? t.local : 'not set (recordings are named by start count)'],
      ['Set by', t.synced ? 'time server' : t.timeValid ? 'an app (setTime)' : '-'],
      ['Time zone', t.timeZone],
      t.timeValid ? ['Difference to this browser', Math.abs(skew) < 2 ? 'none' : skew + ' s'] : null,
    ];
    const kids = [kv(rows)];
    if (!t.synced) {
      kids.push(h('p.small.muted', { text: t.timeValid
        ? 'The device has no time server. You can set its clock from this browser again.'
        : 'The device has no time server, so its clock is not set. Set it from this browser so recordings get dates in their names.' }));
      kids.push(h(t.timeValid ? 'button' : 'button.primary', { type: 'button', text: 'Set the clock from this browser', onclick: (e) => busy(e.currentTarget, () => this.setTime(), 'Clock') }));
    }
    clear(this.clock, kids);
  },
  async setTime() {
    // The time only: the browser's zone is not a POSIX TZ string; the time zone setting stays.
    const r = await conn.request('setTime', { time: Math.floor(Date.now() / 1000) });
    toast(r.timeSet ? 'Clock set.' : r.synced ? 'The device has set its clock from a time server; it keeps that time.' : 'Clock not set.', r.timeSet ? 'ok' : 'warn');
    await this.loadClock();
  },
  async configSave() {
    const r = await conn.request('configSave');
    toast('Settings written to ' + (r.path || 'the card') + '.', 'ok');
  },
};

pages.push(pageDevice);
