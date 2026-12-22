// ble_conn.js: the page's connection over Bluetooth ("Phone Link", doc/BLE.md), in place of the
// WebSocket in the Bluetooth build (build_page.py --pages). Same interface as Conn (conn.js), so
// the rest of the page does not know which one it has:
//   state ('idle', 'connecting', 'open', 'waiting', 'paused'), url (here the device's name),
//   on/emit, connect, now, pause, restart, waitOpen, send, request, lastMsgAt, maxFrame.
// What differs, and why:
// - One GATT operation at a time (Web Bluetooth), in one queue; a stop goes to its head and is a
//   write to the Stop characteristic, not a message (section 8).
// - Messages: one with a reply at a time, the next after its reply or 10 s (section 7.1). A
//   request's timeout counts from when it is written, not from when it was queued.
// - Readings come from the Live characteristic (up to 20 a second, 20 bytes each); the JSON
//   readings (2 a second at most over Bluetooth) only add what Live lacks (the detector's fields).
//   The page gets one merged reading per Live notification.
// - A keepalive every second while the page is shown; none while it is hidden, so a motor this
//   phone drives by hand stops within the lease time (section 10) when the page goes to the
//   background. Automatic and plugin sessions are not affected.
// - configList is not broadcast over Bluetooth: it is read again after config_changed.
// - The device's clock is set after every connect (no time server without Wi-Fi).
// - Pairing: link states from the Info characteristic, read again every second (section 12.3);
//   conn.link says where it stands, for the start screen (ble_ui.js).
// - The chooser (requestDevice) opens only from the Connect button (choose()); everything else
//   reconnects to the device this page already has, or one the browser remembers (getDevices).
// - One tab at a time holds the link (Web Locks): two would mix their frames on the device.

const BLE_KEEPALIVE_MS = 1000;
const BLE_OP_MS = 5000; // a GATT operation that takes longer: the link is given up and made again
const BLE_PAIR_MS = 60000; // reading Info while the system pairs, then waiting for the knob
const BLE_REPLY_WAIT_MS = 10000;
const BLE_CONNECT_MS = 20000;
const BLE_DISCOVER_MS = 15000; // finding the service and its characteristics
const BLE_BUSY_WAIT_MS = 1000; // polls wait this long after the device answered ble_busy
// Never written after a STOP that came after them (_stop()).
const BLE_STOP_DROPS = new Set(['setMotor', 'setMode', 'setLock']);
const BLE_KEEP = 'eom.ble.device';
const BLE_RUN_MODES = { manual: 'MANUAL_CONTROL', automatic: 'AUTOMAITC_CONTROL', plugin: 'PLUGIN_CONTROL' };

const bleAvailable = () => !!(window.isSecureContext && navigator.bluetooth);

class BleConn extends Conn {
  constructor() {
    super('');
    this.resendsStop = true;
    this.dev = null;
    this.ch = null;
    this.gen = 0; // one per link: what an old link's callbacks find changed
    this.ops = [];
    this.opBusy = false;
    this.msgs = [];
    this.awaiting = null; // the message whose reply is awaited: { cmd, nonce, guard }
    this.sending = false;
    this.cut = 0; // when STOP cut a message short: the device's ble_frame_error for it is expected
    this.preStop = []; // requests written before the last STOP and not answered (section 8)
    this.busyUntil = 0; // after a ble_busy reply: polls wait (busy())
    this.txCounter = 0;
    this.rx = null;
    this.frame = 20;
    this.info = null;
    this.liveHz = 10;
    this.jsonReadings = false;
    this.base = null; // the last JSON reading
    this.liveAt = 0;
    this.stopAt = 0; // when a Stop write went out: its Live reading becomes the "stop" reply
    this.drives = false;
    this.lastWrite = 0;
    this.blocked = false; // refused, or pairing failed: only the Connect button tries again
    this.everOpen = false;
    this.fromKept = false; // the device came from getDevices, not from the chooser
    this.unlock = null; // releases this tab's hold on the link (Web Locks)
    this.link = { phase: 'choose', text: '' };
    this.kept = null;
    try {
      this.kept = JSON.parse(localStorage.getItem(BLE_KEEP) || 'null');
    } catch (e) {
      this.kept = null;
    }
    this.url = (this.kept && this.kept.name) || '';
    this.onLost = () => this._lost();
    this.onTx = (ev) => this._tx(ev);
    this.onLive = (ev) => this._live(ev);
    setInterval(() => this._keepalive(), BLE_KEEPALIVE_MS);
  }

  get open() {
    return this.state === 'open';
  }

  _phase(phase, text) {
    this.link = { phase, text: text || '' };
    this.emit('link', this.link);
  }

  // ---- connecting ----

  // From the Connect button only: the browser's chooser needs the user's click.
  choose() {
    if (!bleAvailable()) return Promise.resolve(false);
    this.blocked = false;
    this.paused = false;
    return navigator.bluetooth.requestDevice({ filters: [{ services: [BLE_UUID.service] }] }).then((dev) => {
      this._use(dev);
      this.fromKept = false;
      this.attempt = 0;
      this._start();
      return true;
    }, (e) => {
      // The chooser closed without a device: nothing to say.
      if (e && e.name !== 'NotFoundError') this._phase('error', BLE_TEXT.chooser + ' (' + e.message + ')');
      return false;
    });
  }

  _use(dev) {
    if (this.dev && this.dev !== dev) this.dev.removeEventListener('gattserverdisconnected', this.onLost);
    this.dev = dev;
    dev.removeEventListener('gattserverdisconnected', this.onLost);
    dev.addEventListener('gattserverdisconnected', this.onLost);
    this.url = dev.name || 'Edge-o-Matic 3000';
    this.kept = { id: dev.id, name: this.url };
    try {
      localStorage.setItem(BLE_KEEP, JSON.stringify(this.kept));
    } catch (e) {
      // not kept: the chooser again next time
    }
  }

  // The device the browser still allows this page, without the chooser (getDevices: Chrome on
  // Android and desktop; behind a flag on some versions, then null).
  async _known() {
    if (this.dev) return this.dev;
    if (!bleAvailable() || !this.kept || !navigator.bluetooth.getDevices) return null;
    try {
      const all = await navigator.bluetooth.getDevices();
      return all.find((d) => d.id === this.kept.id) || null;
    } catch (e) {
      return null;
    }
  }

  connect() {
    clearTimeout(this.timer);
    if (this.paused || this.blocked || this.state === 'open' || this.state === 'connecting') return;
    if (!bleAvailable()) {
      this._state('idle');
      return;
    }
    this._state('connecting');
    this._known().then((dev) => {
      if (this.state !== 'connecting' || this.paused) return;
      if (!dev) {
        this._phase('choose');
        this._state('idle');
        return;
      }
      this._use(dev);
      this.fromKept = !this.everOpen;
      this._start();
    });
  }

  // This tab's hold on the link: false if another tab of this page has it.
  _lock() {
    if (this.unlock || !navigator.locks) return Promise.resolve(true);
    return new Promise((resolve) => {
      navigator.locks.request('eom-phone-link', { ifAvailable: true }, (lock) => {
        if (!lock) {
          resolve(false);
          return undefined;
        }
        resolve(true);
        return new Promise((r) => {
          this.unlock = r;
        });
      }).catch(() => resolve(true));
    });
  }

  _unlock() {
    if (this.unlock) this.unlock();
    this.unlock = null;
  }

  now() {
    this.paused = false;
    if (this.blocked) return;
    if (this.state === 'waiting' || this.state === 'paused' || this.state === 'idle') {
      this.attempt = 0;
      this.connect();
    }
  }

  pause() {
    this.paused = true;
    this._unlock();
    clearTimeout(this.timer);
    if (this.dev && this.dev.gatt.connected) this.dev.gatt.disconnect();
    else this._state('paused');
  }

  restart() {
    if (this.dev && this.dev.gatt.connected) this.dev.gatt.disconnect();
  }

  // The link is closed and this browser forgets the device (forget(): Chrome 101+).
  async forget() {
    const dev = this.dev;
    this.blocked = true;
    clearTimeout(this.timer);
    this.dev = null;
    this.kept = null;
    this.url = '';
    try {
      localStorage.removeItem(BLE_KEEP);
    } catch (e) {
      // nothing kept
    }
    if (dev) {
      dev.removeEventListener('gattserverdisconnected', this.onLost);
      if (dev.gatt.connected) dev.gatt.disconnect();
      if (dev.forget) await dev.forget().catch(() => undefined);
    }
    this._down();
    this._unlock();
    this._phase('forgotten');
    this._state('idle');
  }

  async _start() {
    const gen = ++this.gen;
    const dev = this.dev;
    this.ops = [];
    this.opBusy = false;
    this._state('connecting');
    this._phase('connecting');
    const gone = () => gen !== this.gen;
    if (!(await this._lock())) {
      if (gone()) return;
      this._phase('otherTab');
      this._state('idle');
      return;
    }
    if (gone()) return;
    try {
      const server = await this._timed(dev.gatt.connect(), BLE_CONNECT_MS);
      if (gone()) return;
      const ch = await this._timed(this._discover(server), BLE_DISCOVER_MS);
      if (gone()) return;
      this.ch = ch;
      const info = await this._pairing(gen);
      if (gone() || !info) return;
      if (info.major !== BLE_MAJOR) {
        this.blocked = true;
        this._phase('error', BLE_TEXT.version);
        dev.gatt.disconnect();
        return;
      }
      this._takeInfo(info);
      this.rx = new BleRx(info.maxOut);
      this.txCounter = 0;
      this.base = null;
      this.jsonReadings = false;
      this.liveHz = 10;
      ch.tx.removeEventListener('characteristicvaluechanged', this.onTx);
      ch.tx.addEventListener('characteristicvaluechanged', this.onTx);
      ch.live.removeEventListener('characteristicvaluechanged', this.onLive);
      ch.live.addEventListener('characteristicvaluechanged', this.onLive);
      await this._op(() => ch.tx.startNotifications());
      await this._op(() => ch.live.startNotifications());
      await this._write(ch.live, bleLiveWrite(this.liveHz), true);
      if (gone()) return;
      this.attempt = 0;
      this.everOpen = true;
      this.lastMsgAt = Date.now();
      this._phase('open');
      this._state('open');
      this.emit('open');
      // After app.js's info (queued by 'open'): the device has no time server without Wi-Fi.
      this.request('setTime', { time: Math.floor(Date.now() / 1000) }, { timeout: 5000 }).catch(() => undefined);
      // The MTU can be agreed after the first read: Info says the one in use.
      setTimeout(() => this._rereadInfo(gen), 2000);
    } catch (e) {
      if (gone()) return;
      this._failed(e);
    }
  }

  async _discover(server) {
    const svc = await server.getPrimaryService(BLE_UUID.service);
    const ch = {};
    for (const k of ['info', 'rx', 'tx', 'stop', 'live']) ch[k] = await svc.getCharacteristic(BLE_UUID[k]);
    return ch;
  }

  _takeInfo(info) {
    this.info = info;
    this.frame = Math.max(20, bleFrameSize(info.mtu, 'in'));
    this.maxFrame = info.maxIn;
  }

  async _rereadInfo(gen) {
    if (gen !== this.gen || !this.open) return;
    try {
      const info = bleParseInfo(bleBytes(await this._op(() => this.ch.info.readValue())));
      if (info && gen === this.gen) this._takeInfo(info);
    } catch (e) {
      // the old frame size stays: it was right for the MTU then
    }
  }

  /*
   * Read Info until the link state is 0 (section 12.3): it fails while the system pairs (Info
   * needs an encrypted link), then says 1 until the knob is clicked, 2 if not allowed. Returns
   * the Info, or null when the link is no longer this one's.
   */
  async _pairing(gen) {
    const t0 = Date.now();
    let tries = 0;
    for (;;) {
      let info = null;
      try {
        info = bleParseInfo(bleBytes(await this._op(() => this.ch.info.readValue(), BLE_PAIR_MS)));
      } catch (e) {
        if (gen !== this.gen) return null;
        if (!this.dev.gatt.connected) throw e;
      }
      if (gen !== this.gen) return null;
      if (info && info.linkState === 0) return info;
      if (info && info.linkState === 2) {
        this.blocked = true;
        this._unlock();
        this._phase('refused', BLE_TEXT.refused);
        this.dev.gatt.disconnect();
        return null;
      }
      tries++;
      if (info && info.linkState === 1) this._phase('knob');
      else if (tries > 1) this._phase('pairing');
      if (Date.now() - t0 > BLE_PAIR_MS) {
        this.blocked = true;
        this._phase('error', info ? BLE_TEXT.knobTimeout : BLE_TEXT.pairFailed);
        this.dev.gatt.disconnect();
        return null;
      }
      await sleep(1000);
    }
  }

  // A connect that failed before the link was up.
  _failed(e) {
    const phase = this.link.phase;
    this.gen++;
    this._down();
    if (this.dev) {
      // Also when not connected: it ends an attempt still under way, which would otherwise come up
      // later, unseen, and hold the one phone connection the device has. What it sends of its own
      // end is not a lost link (_use listens again at the next attempt).
      this.dev.removeEventListener('gattserverdisconnected', this.onLost);
      this.dev.gatt.disconnect();
    }
    if (this.paused) {
      this._state('paused');
      return;
    }
    if (phase === 'pairing' || phase === 'knob') {
      this._unlock();
      this.blocked = true;
      this._phase('error', BLE_TEXT.pairFailed);
      this._state('idle');
      return;
    }
    // A device that worked before: out of range or off for now, tried again and again.
    if (this.everOpen) {
      this._phase('lost');
      this._retry();
      return;
    }
    // The device this browser remembers did not answer (off, or out of range): Connect again.
    if (this.fromKept) {
      this._unlock();
      this._phase('notFound');
      this._state('idle');
      return;
    }
    this._unlock();
    this.blocked = true;
    this._phase('error', BLE_TEXT.connectFailed + (e && e.message ? ' (' + e.message + ')' : ''));
    this._state('idle');
  }

  // The link is gone (gattserverdisconnected).
  _lost() {
    const was = this.state;
    const phase = this.link.phase;
    this.gen++;
    this._down();
    if (was === 'connecting') {
      // Closed by the device while pairing or before it allowed this phone (section 12.3).
      if (this.blocked) {
        this._unlock();
        this._state('idle');
        return;
      }
      if (phase === 'connecting' && !this.everOpen && this.fromKept) {
        this._unlock();
        this._phase('notFound');
        this._state('idle');
        return;
      }
      if (phase === 'pairing' || phase === 'knob' || (phase === 'connecting' && !this.everOpen)) {
        this._unlock();
        this.blocked = true;
        this._phase('error', BLE_TEXT.pairFailed);
        this._state('idle');
        return;
      }
    }
    if (this.paused) this._state('paused');
    else if (this.blocked) {
      this._unlock();
      this._state('idle');
    } else {
      this._phase('lost');
      this._retry();
    }
  }

  // Everything of the link that was: waiting requests fail, nothing is sent again.
  _down() {
    for (const o of this.ops) o.reject(new DeviceError('disconnected'));
    this.ops = [];
    this.opBusy = false;
    this.cut = 0;
    this.preStop = [];
    this.msgs = [];
    if (this.awaiting) clearTimeout(this.awaiting.guard);
    this.awaiting = null;
    this.sending = false;
    this.rx = null;
    this.base = null;
    this.stopAt = 0;
    const had = this.state === 'open';
    for (const p of this.pending.slice()) this._settle(p, new DeviceError('disconnected'));
    if (this.drives) {
      this.drives = false;
      this.emit('drives', false);
    }
    if (had) this.emit('close');
  }

  _timed(promise, ms) {
    let t;
    return Promise.race([promise, new Promise((resolve, reject) => {
      t = setTimeout(() => reject(new DeviceError('no_answer')), ms);
    })]).finally(() => clearTimeout(t));
  }

  // ---- the one GATT queue ----

  _op(fn, ms, head, tag) {
    return new Promise((resolve, reject) => {
      const o = { fn, ms: ms || BLE_OP_MS, resolve, reject, tag };
      if (head) this.ops.unshift(o);
      else this.ops.push(o);
      this._pump();
    });
  }

  async _pump() {
    if (this.opBusy || !this.ops.length) return;
    const gen = this.gen;
    const o = this.ops.shift();
    this.opBusy = true;
    try {
      o.resolve(await this._timed(Promise.resolve().then(o.fn), o.ms));
    } catch (e) {
      o.reject(e);
      // An operation that never ends leaves the queue stuck: the link is made again.
      if (e && e.code === 'no_answer' && gen === this.gen && this.dev && this.dev.gatt.connected) this.dev.gatt.disconnect();
    }
    if (gen !== this.gen) return;
    this.opBusy = false;
    this._pump();
  }

  _write(ch, bytes, withResponse, head, tag) {
    return this._op(() => (withResponse ? ch.writeValueWithResponse(bytes) : ch.writeValueWithoutResponse(bytes)), BLE_OP_MS, head, tag).then(() => {
      this.lastWrite = Date.now();
    });
  }

  _keepalive() {
    if (!this.open) return;
    if (this.rx) for (const o of this.rx.tick(Date.now())) this._rxOut(o);
    // None from a hidden page: the lease then stops a motor this phone drives (section 10).
    if (document.hidden || this.ops.length || this.opBusy) return;
    if (Date.now() - this.lastWrite < BLE_KEEPALIVE_MS - 100) return;
    this._write(this.ch.rx, new Uint8Array([0]), false).catch(() => undefined);
  }

  // ---- messages ----

  send(obj) {
    if (!this.open) return false;
    if (obj && typeof obj === 'object' && 'stop' in obj) {
      this._stop();
      return true;
    }
    if (obj && obj.streamReadings === false && Object.keys(obj).length === 1) {
      this._readings(false);
      return true;
    }
    this._queue(obj, null);
    return true;
  }

  // STOP: the Stop characteristic, at the head of the queue (section 8). Its result is the next
  // Live reading, which the device sends at once: that becomes the "stop" reply ui.js waits for.
  // A motor, mode or lock command this page queued before STOP is never written after it: those
  // still waiting are dropped, and so are the frames not yet written of one being written (its
  // request fails with "stopped"). One the device already has is the device's to drop.
  _stop() {
    this.stopAt = Date.now();
    this._write(this.ch.stop, new Uint8Array([1]), true, true).catch(() => undefined);
    const stopped = () => new DeviceError('stopped');
    // Those already written: the device answers each it dropped with a top-level "stopped".
    this.preStop = this.pending.filter((p) => p.written);
    this.msgs = this.msgs.filter((m) => {
      if (!BLE_STOP_DROPS.has(m.cmd)) return true;
      if (m.p) this._settle(m.p, stopped());
      return false;
    });
    const cut = this.ops.filter((o) => o.tag && BLE_STOP_DROPS.has(o.tag.cmd));
    if (!cut.length) return;
    this.ops = this.ops.filter((o) => cut.indexOf(o) < 0);
    // Some frames already written: the device drops the rest of that message with ble_frame_error.
    if (cut.some((o) => o.tag.written > 0)) this.cut = Date.now();
    for (const o of cut) o.reject(stopped());
  }

  // Something is waiting to be written or answered, or the device just said it was busy.
  busy() {
    return this.msgs.length > 0 || !!this.awaiting || this.sending || Date.now() < this.busyUntil;
  }

  request(cmd, arg, opts) {
    if (cmd === 'streamReadings') return this._readings(arg);
    return new Promise((resolve, reject) => {
      if (!this.open) {
        reject(new DeviceError('disconnected'));
        return;
      }
      let value = arg === undefined ? {} : arg;
      let nonce = null;
      if (value && typeof value === 'object' && !Array.isArray(value)) {
        nonce = ++this.nonce;
        value = Object.assign({}, value, { nonce });
      }
      const p = { cmd, nonce, resolve, reject, ms: (opts && opts.timeout) || 8000 };
      // Until it is written it waits behind the others; from then on its own timeout counts.
      p.timer = setTimeout(() => this._settle(p, new DeviceError('no_answer')), p.ms + 30000);
      this.pending.push(p);
      try {
        this._queue({ [cmd]: value }, p);
      } catch (e) {
        this._settle(p, e);
      }
    });
  }

  // p: the request it answers; wait: the name of a reply to wait for without one.
  _queue(obj, p, wait) {
    const bytes = bleUtf8(JSON.stringify(obj));
    if (bytes.length > this.maxFrame) throw new DeviceError('frame_too_large');
    this.msgs.push({ bytes, p, wait, cmd: Object.keys(obj)[0], written: 0 });
    this._next();
  }

  _next() {
    if (this.awaiting || this.sending || !this.open) return;
    let m = this.msgs.shift();
    // A request that has already failed (its overall time) is not sent.
    while (m && m.p && this.pending.indexOf(m.p) < 0) m = this.msgs.shift();
    if (!m) return;
    const gen = this.gen;
    const r = bleEncode(m.bytes, this.frame, this.txCounter);
    this.txCounter = r.counter;
    this.sending = true;
    if (m.p) {
      const p = m.p;
      p.written = true;
      clearTimeout(p.timer);
      p.timer = setTimeout(() => this._settle(p, new DeviceError('no_answer')), p.ms);
      this.awaiting = { cmd: p.cmd, nonce: p.nonce, guard: setTimeout(() => this._release(), BLE_REPLY_WAIT_MS) };
    } else if (m.wait) this.awaiting = { cmd: m.wait, nonce: null, guard: setTimeout(() => this._release(), BLE_REPLY_WAIT_MS) };
    // Every frame with response: a message of several frames must be (section 7.1), and one
    // frame gains a check that it arrived.
    Promise.all(r.frames.map((f) => this._write(this.ch.rx, f, true, false, m).then(() => {
      m.written++;
    }))).then(() => {
      if (gen !== this.gen) return;
      this.sending = false;
      this._next();
    }, (e) => {
      if (gen !== this.gen) return;
      this.sending = false;
      if (m.p) {
        this._settle(m.p, e instanceof DeviceError ? e : new DeviceError('disconnected'));
        this._release();
      } else this._next();
    });
  }

  _release() {
    if (this.awaiting) clearTimeout(this.awaiting.guard);
    this.awaiting = null;
    this._next();
  }

  // Readings: Live at the rate asked for (up to Info's limit), 1 a second while hidden; JSON
  // readings at 2 a second for the detector's fields.
  _readings(arg) {
    const on = arg !== false;
    const hz = on ? Math.min((arg && arg.hz) || 10, (this.info && this.info.liveMaxHz) || 20) : 1;
    if (this.open && hz !== this.liveHz) {
      this.liveHz = hz;
      this._write(this.ch.live, bleLiveWrite(hz), true).catch(() => undefined);
    }
    if (this.open && on !== this.jsonReadings) {
      this.jsonReadings = on;
      this._queue({ streamReadings: on ? { hz: 2 } : false }, null, on ? 'streamReadings' : null);
    }
    return this.open ? Promise.resolve({ hz }) : Promise.reject(new DeviceError('disconnected'));
  }

  // ---- what comes in ----

  _tx(ev) {
    if (!this.rx) return;
    for (const o of this.rx.push(bleBytes(ev.target.value), Date.now())) this._rxOut(o);
  }

  _rxOut(o) {
    if (o.message !== undefined) this._message(o.message);
    else if (o.error) {
      // A message from the device was cut short: it may have been the reply awaited.
      this.lastMsgAt = Date.now();
      if (this.awaiting) {
        const p = this.pending.find((q) => q.cmd === this.awaiting.cmd && q.nonce === this.awaiting.nonce);
        if (p) this._settle(p, new DeviceError(o.error));
        this._release();
      }
    }
  }

  _message(text) {
    let msg;
    try {
      msg = JSON.parse(text);
    } catch (e) {
      return;
    }
    if (!msg || typeof msg !== 'object' || Array.isArray(msg)) return;
    this.lastMsgAt = Date.now();
    if (msg.code === 'ble_busy') this.busyUntil = Date.now() + BLE_BUSY_WAIT_MS;
    // The answer to a message STOP cut short: "stopped" (section 8), or ble_frame_error from a
    // device that only saw it end early (section 6.1). Nothing awaits it.
    if (this.cut && (msg.code === 'stopped' || msg.code === 'ble_frame_error') && Date.now() - this.cut < BLE_FRAME_TIMEOUT_MS + 2000) {
      this.cut = 0;
      return;
    }
    // A message written before STOP and dropped by the device: "stopped" at the top level, without
    // its nonce. It answers the oldest request sent before STOP that has no reply yet.
    if (msg.code === 'stopped' && !('nonce' in msg)) {
      this.preStop = this.preStop.filter((q) => this.pending.indexOf(q) >= 0);
      const p = this.preStop.shift();
      if (p) {
        if (this.awaiting && this.awaiting.cmd === p.cmd && this.awaiting.nonce === p.nonce) this._release();
        this._settle(p, new DeviceError('stopped'));
      }
      return;
    }
    const a = this.awaiting;
    if (a) {
      const v = msg[a.cmd];
      const top = 'code' in msg || 'error' in msg;
      if (top || (v !== undefined && (a.nonce === null || (v && v.nonce === a.nonce)))) this._release();
    }
    let changed = false;
    if (msg.readings) {
      this.base = msg.readings;
      // Without Live for a while (it should not happen), the JSON reading is shown as it is.
      if (Date.now() - this.liveAt > 2000) this.emit('readings', Object.assign({}, msg.readings));
      delete msg.readings;
      changed = true;
    }
    if (msg.streamReadings && typeof msg.streamReadings === 'object' && msg.streamReadings.nonce === undefined) {
      delete msg.streamReadings;
      changed = true;
    }
    const ev = msg.event;
    if (ev && ev.name === 'config_changed') setTimeout(() => this._configAgain(), 0);
    if (ev && ev.name === 'user_stop' && ev.source === 'link') this.emit('linkStop', ev);
    if (!Object.keys(msg).length) return;
    super._message(changed ? JSON.stringify(msg) : text);
  }

  // Over Bluetooth the device does not send configList after a change: read it.
  _configAgain() {
    if (!this.open) return;
    this.request('configList').then((c) => this.emit('configList', c), () => undefined);
  }

  _live(ev) {
    const l = bleParseLive(bleBytes(ev.target.value));
    if (!l) return;
    const now = Date.now();
    this.lastMsgAt = now;
    this.liveAt = now;
    const f = l.flags;
    const r = Object.assign({}, this.base || {}, {
      pressure: l.pressure,
      arousal: l.arousal,
      threshold: l.threshold,
      motor: l.motor,
      runMode: BLE_RUN_MODES[l.runMode],
      ctl: l.ctl,
      ctlLeftMs: l.ctlLeftMs,
      denials: l.denials,
      stopLatched: !!f.stopLatched,
      millis: l.sampleMs,
      sampleMs: l.sampleMs,
      seq: l.seq,
      live: f,
    });
    this.emit('readings', r);
    if (this.stopAt && f.stopLatched) {
      this.stopAt = 0;
      this.emit('stop', { stopLatched: true, mode: r.runMode, motor: r.motor, millis: r.millis });
    } else if (this.stopAt && now - this.stopAt > 2000) this.stopAt = 0;
    if (!!f.phoneDrives !== this.drives) {
      this.drives = !!f.phoneDrives;
      this.emit('drives', this.drives);
    }
  }
}
