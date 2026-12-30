// fake_bluetooth.js: a pretend Edge-o-Matic with Phone Link, behind a pretend navigator.bluetooth,
// for testing the Bluetooth (GitHub Pages) build of the page without a phone or a device.
//
// Development only: never in any build. The tests (web/ui/tests/ble_page_test.js) put it into the
// browser with Playwright's addInitScript, together with web/ui/dev/demo_device.js, which is the
// device's brain (its WebSocket stand-in, DemoSocket). This file is the Bluetooth side in front of
// it, written from doc/BLE.md on its own (it shares no code with the page's js/ble_*.js):
//   - GATT: the service and its five characteristics, one GATT operation at a time (a second one
//     while one runs is refused, as Chrome does), notifications only after startNotifications;
//   - link states and pairing: an unpaired phone's Info read fails while "the system pairs", then
//     link state 1 until the knob (allow, refuse or no click), then 0 or 2 (section 12);
//   - frames both ways with counters, the 5 s timeout, the error replies (section 6);
//   - Live readings at the rate written, the extra one after a stop (section 9);
//   - the Stop characteristic, and the lease: a stop with source "link" after the lease time
//     without a write while the phone drives, or at once on a link loss (section 10);
//   - JSON as over Bluetooth: not_over_ble, info and getState additions, readings at most 2 Hz,
//     no configList broadcast (section 11).
// In Node (no window) it only defines FakeBleProto, the device side of the formats, which
// web/ui/tests/ble_proto_test.js checks against test/ble_vectors/vectors.json.
//
// Test controls: window.__fakeBle (see the end of this file).

/* global DemoSocket */
(function (root) {
  'use strict';

  // ---- the device side of the formats ----

  const UUID = {
    service: 'e9f90001-8f0e-417a-b652-5e3dd62d6f63',
    info: 'e9f90002-8f0e-417a-b652-5e3dd62d6f63',
    rx: 'e9f90003-8f0e-417a-b652-5e3dd62d6f63',
    tx: 'e9f90004-8f0e-417a-b652-5e3dd62d6f63',
    stop: 'e9f90005-8f0e-417a-b652-5e3dd62d6f63',
    live: 'e9f90006-8f0e-417a-b652-5e3dd62d6f63',
  };
  const MAX_IN = 2048;
  const MAX_OUT = 4096;
  const ERRORS = {
    ble_frame_error: '{"error":"Bluetooth frame error","code":"ble_frame_error"}',
    frame_too_large: '{"error":"Frame too large","code":"frame_too_large"}',
    ble_busy: '{"error":"Busy","code":"ble_busy"}',
    reply_too_large: '{"error":"Reply too large for Bluetooth","code":"reply_too_large"}',
    no_memory: '{"error":"Out of memory","code":"no_memory"}',
    stopped: '{"error":"Stopped before it ran","code":"stopped"}',
  };
  const NOT_OVER_BLE = ['logGet', 'pluginInstall', 'pluginRemove', 'panicTest'];
  const RUN = { MANUAL_CONTROL: 0, AUTOMAITC_CONTROL: 1, PLUGIN_CONTROL: 2, manual: 0, automatic: 1, plugin: 2 };
  const CTL = { running: 0, cooldown: 1, resuming: 2 };
  const FLAGS = ['stopLatched', 'phoneDrives', 'recording', 'locked', 'rhythmic', 'broadcastDropped', 'linkStop', 'sensorFault'];

  const utf8 = (s) => new TextEncoder().encode(s);
  const sat16 = (v) => Math.max(0, Math.min(65535, Math.trunc(v)));

  function frameSize(mtu, dir) {
    return Math.min(mtu - 3, dir === 'in' ? 512 : 244);
  }

  function encode(bytes, mtu, dir, counter) {
    const size = frameSize(mtu, dir);
    const frames = [];
    let pos = 0;
    do {
      const first = pos === 0;
      const room = size - (first ? 3 : 1);
      const chunk = bytes.slice(pos, pos + room);
      pos += chunk.length;
      const head = (first ? 0x80 : 0) | (pos >= bytes.length ? 0x40 : 0) | (counter & 0x3f);
      frames.push(Uint8Array.from(first ? [head, bytes.length & 0xff, bytes.length >> 8, ...chunk] : [head, ...chunk]));
      counter = (counter + 1) & 0x3f;
    } while (pos < bytes.length);
    return { frames, counter };
  }

  // The device's RX receiver, a port of gen_vectors.py's Decoder: outputs ['message', text],
  // ['error', code] or ['keepalive'].
  class Decoder {
    constructor(limit) {
      this.limit = limit || MAX_IN;
      this.active = false;
      this.buf = [];
      this.length = 0;
      this.expected = 0;
      this.last = 0;
    }
    drop(out) {
      this.active = false;
      this.buf = [];
      out.push(['error', 'ble_frame_error']);
    }
    tick(now, out) {
      out = out || [];
      if (this.active && now - this.last >= 5000) this.drop(out);
      return out;
    }
    write(data, now) {
      const out = this.tick(now);
      const n = data.length;
      if (n === 0) return out;
      if (n === 1) {
        out.push(['keepalive']);
        return out;
      }
      const s = data[0] >> 7;
      const e = (data[0] >> 6) & 1;
      const c = data[0] & 0x3f;
      const text = (b) => new TextDecoder().decode(Uint8Array.from(b));
      if (s) {
        if (this.active) this.drop(out);
        if (n < 4) {
          out.push(['error', 'ble_frame_error']);
          return out;
        }
        const length = data[1] | (data[2] << 8);
        if (length === 0) {
          out.push(['error', 'ble_frame_error']);
          return out;
        }
        if (length > this.limit) {
          out.push(['error', 'frame_too_large']);
          return out;
        }
        const payload = Array.from(data.slice(3));
        if (payload.length > length) {
          out.push(['error', 'ble_frame_error']);
          return out;
        }
        if (e) {
          out.push(payload.length === length ? ['message', text(payload)] : ['error', 'ble_frame_error']);
          return out;
        }
        this.active = true;
        this.length = length;
        this.buf = payload;
        this.expected = (c + 1) & 0x3f;
        this.last = now;
        return out;
      }
      if (!this.active) return out;
      if (c !== this.expected) {
        this.drop(out);
        return out;
      }
      this.buf = this.buf.concat(Array.from(data.slice(1)));
      if (this.buf.length > this.length) {
        this.drop(out);
        return out;
      }
      this.expected = (c + 1) & 0x3f;
      this.last = now;
      if (e) {
        if (this.buf.length === this.length) {
          out.push(['message', text(this.buf)]);
          this.active = false;
          this.buf = [];
        } else this.drop(out);
      }
      return out;
    }
  }

  // A Live notification, format 1, from a reading in the shape of vectors.json's.
  function livePacket(r) {
    let flags = 0;
    FLAGS.forEach((name, i) => {
      if (r.flags && r.flags[name]) flags |= 1 << i;
    });
    const b = new Uint8Array(20);
    const put16 = (i, v) => {
      b[i] = v & 0xff;
      b[i + 1] = (v >> 8) & 0xff;
    };
    b[0] = 1;
    b[1] = flags;
    put16(2, r.seq & 0xffff);
    const t = r.sampleMs % 4294967296;
    b[4] = t & 0xff;
    b[5] = (t >>> 8) & 0xff;
    b[6] = (t >>> 16) & 0xff;
    b[7] = (t >>> 24) & 0xff;
    put16(8, sat16(r.pressure));
    put16(10, sat16(r.arousal));
    put16(12, sat16(r.threshold));
    b[14] = Math.max(0, Math.min(255, r.motor));
    b[15] = RUN[r.runMode] | (CTL[r.ctl] << 2);
    put16(16, sat16(r.denials));
    put16(18, sat16(Math.ceil(r.ctlLeftMs / 100)));
    return b;
  }

  function infoValue(f) {
    return Uint8Array.from([1, 0, f.mtu & 0xff, f.mtu >> 8, MAX_IN & 0xff, MAX_IN >> 8, MAX_OUT & 0xff, MAX_OUT >> 8,
      0x01, Math.floor(f.leaseMs / 100), 20, 0x01, f.linkState, 0, 0, 0]);
  }

  // A write to Live: the rate and format chosen, or the ATT error.
  function liveWrite(b) {
    if (b.length === 0 || b.length > 2) return { attError: '0x0d' };
    if (b.length === 2 && b[1] !== 1) return { attError: '0x13' };
    return { rateHz: b[0] === 0 ? 10 : Math.min(20, b[0]), format: 1 };
  }

  // A write to Stop in a link state: its ATT error and its effect.
  function stopWrite(b, linkState) {
    if (linkState === 1) return { attError: '0x80', effect: 'none' };
    if (linkState === 2) return { attError: '0x81', effect: 'none' };
    return { attError: null, effect: 'stop' };
  }

  /*
   * The lease (section 10). event(t, ev, arg) with the events of vectors.json's lease timelines;
   * check(t) runs every 250 ms. A stop is reported to onStop(t).
   */
  class Lease {
    constructor(leaseMs, onStop) {
      this.leaseMs = leaseMs;
      this.onStop = onStop;
      this.drives = false;
      this.last = 0;
    }
    stop(t) {
      this.drives = false;
      this.onStop(t);
    }
    event(t, ev, arg) {
      if (ev === 'phoneSetMotor' || ev === 'phoneSetMode' || ev === 'write') this.last = t;
      if (ev === 'phoneSetMotor') this.drives = arg > 0;
      else if (ev === 'phoneSetMode') {
        if (arg !== 'manual') this.drives = false;
      } else if (ev === 'linkLost') {
        if (this.drives) this.stop(t);
      } else if (ev === 'deviceSetMotor' || ev === 'deviceSetMode' || ev === 'otherSetMotor' || ev === 'otherSetMode' || ev === 'stop') this.drives = false;
    }
    check(t) {
      if (this.drives && t - this.last >= this.leaseMs) this.stop(t);
    }
  }

  // The reply to the commands of a message that are not offered over Bluetooth, and the message
  // without them (null if nothing is left to run).
  function notOverBle(msg) {
    const reply = {};
    const rest = {};
    let left = false;
    for (const k in msg) {
      if (NOT_OVER_BLE.indexOf(k) >= 0) {
        const a = msg[k];
        const r = {};
        if (a && typeof a === 'object' && 'nonce' in a) r.nonce = a.nonce;
        r.error = 'Not available over Bluetooth';
        r.code = 'not_over_ble';
        reply[k] = r;
      } else {
        rest[k] = msg[k];
        left = true;
      }
    }
    return { reply: Object.keys(reply).length ? reply : null, rest: left ? rest : null };
  }

  const P = { UUID, MAX_IN, MAX_OUT, ERRORS, encode, Decoder, livePacket, infoValue, liveWrite, stopWrite, Lease, notOverBle, frameSize };
  root.FakeBleProto = P;
  if (typeof root.document === 'undefined' || !root.navigator) return;

  // ---- the pretend device and browser ----

  const DEV_NAME = 'Edge-o-Matic 3000';
  const INTERNAL = 1e9; // nonces of the fake's own requests to the demo device: never forwarded
  const store = root.localStorage;
  const kept = (k, d) => {
    try {
      const v = JSON.parse(store.getItem('fakeble.' + k));
      return v === null ? d : v;
    } catch (e) {
      return d;
    }
  };
  const keep = (k, v) => store.setItem('fakeble.' + k, JSON.stringify(v));
  const domErr = (name, text) => new DOMException(text, name);
  const later = (ms) => new Promise((r) => setTimeout(r, ms));

  const S = {
    mtu: 256,
    leaseMs: 3000,
    phoneName: true, // firmware that takes the phone's name (false: older)
    name: '', // the name it got
    pairWindow: true, // the device's Pair a Phone screen is open
    knob: 'allow', // what the wearer does at "Allow this phone?": allow, refuse or wait (no click)
    knobMs: 1500,
    pairMs: 600, // the system's pairing dialog
    chooser: 'pick', // pick or cancel
    available: true,
    inRange: true,
    opMs: 6, // one GATT operation
    runMs: 0, // how long the device takes to run each message (0: at once)
    connectHang: false, // connecting never ends (until disconnect() gives it up)
    connectMs: 120,
    discoverHang: false, // looking for the service never ends
    stopLost: false, // the link drops with the next write to the Stop characteristic, which is lost
    stopIgnored: false, // writes to the Stop characteristic do nothing
    log: [],
    forgot: 0,
  };
  // What the device and the phone keep across page loads (the bond, the list, the permission).
  let bonded = kept('bonded', false);
  let allowed = kept('allowed', false);
  let permitted = kept('permitted', false);

  function logIt(kind, extra) {
    S.log.push(Object.assign({ t: Math.round(performance.now()), kind }, extra || {}));
    if (S.log.length > 2000) S.log.splice(0, 500);
  }

  // One connection's state on the device.
  let L = null;

  function linkState() {
    if (!L) return 2;
    return L.state;
  }

  class FakeChar extends EventTarget {
    constructor(uuid, props, dev) {
      super();
      this.uuid = uuid;
      this.properties = props;
      this.dev = dev;
      this.value = null;
      this.notifying = false;
    }
    readValue() {
      return this.dev.op(() => this.dev.read(this));
    }
    writeValueWithResponse(v) {
      return this.dev.op(() => this.dev.write(this, bytesOf(v), true));
    }
    writeValueWithoutResponse(v) {
      return this.dev.op(() => this.dev.write(this, bytesOf(v), false));
    }
    writeValue(v) {
      return this.writeValueWithResponse(v);
    }
    startNotifications() {
      return this.dev.op(() => {
        if (!this.properties.notify) throw domErr('NotSupportedError', 'GATT operation not permitted.');
        this.notifying = true;
        this.dev.touch('subscribe');
        return this;
      });
    }
    stopNotifications() {
      return this.dev.op(() => {
        this.notifying = false;
        return this;
      });
    }
    notify(bytes) {
      if (!this.notifying || !L || L.state !== 0) return;
      this.value = new DataView(Uint8Array.from(bytes).buffer);
      this.dispatchEvent(new Event('characteristicvaluechanged'));
    }
  }

  function bytesOf(v) {
    if (v instanceof DataView) return new Uint8Array(v.buffer.slice(v.byteOffset, v.byteOffset + v.byteLength));
    if (ArrayBuffer.isView(v)) return new Uint8Array(v.buffer.slice(v.byteOffset, v.byteOffset + v.byteLength));
    return new Uint8Array(v);
  }

  class FakeDevice extends EventTarget {
    constructor() {
      super();
      this.id = 'fake-eom3k';
      this.name = DEV_NAME;
      this.busy = false;
      const dev = this;
      this.chars = {
        info: new FakeChar(UUID.info, { read: true }, this),
        rx: new FakeChar(UUID.rx, { write: true, writeWithoutResponse: true }, this),
        tx: new FakeChar(UUID.tx, { notify: true }, this),
        stop: new FakeChar(UUID.stop, { write: true, writeWithoutResponse: true }, this),
        live: new FakeChar(UUID.live, { notify: true, write: true }, this),
      };
      const service = {
        uuid: UUID.service,
        isPrimary: true,
        getCharacteristic(u) {
          for (const k in dev.chars) if (dev.chars[k].uuid === String(u).toLowerCase()) return Promise.resolve(dev.chars[k]);
          return Promise.reject(domErr('NotFoundError', 'No Characteristics matching UUID ' + u + ' found in Service.'));
        },
      };
      this.gatt = {
        device: this,
        connected: false,
        connect: () => dev.connect().then(() => dev.gatt),
        // As in the browsers: also ends an attempt to connect that is still under way.
        disconnect: () => {
          if (dev.attempt) {
            logIt('connectAborted');
            dev.attempt.reject(domErr('AbortError', 'Connection attempt aborted.'));
            dev.attempt = null;
          }
          dev.lose('phone');
        },
        getPrimaryService(u) {
          if (!dev.gatt.connected) return Promise.reject(domErr('NetworkError', 'GATT Server is disconnected. Cannot retrieve services.'));
          if (String(u).toLowerCase() !== UUID.service) return Promise.reject(domErr('NotFoundError', 'No Services matching UUID ' + u + ' found in Device.'));
          return S.discoverHang ? new Promise(() => undefined) : Promise.resolve(service);
        },
      };
    }
    forget() {
      permitted = false;
      keep('permitted', false);
      S.forgot++;
      logIt('forget');
      if (this.gatt.connected) this.lose('phone');
      return Promise.resolve();
    }
    // One GATT operation at a time, as Chrome: a second one while one runs fails.
    op(fn) {
      if (!this.gatt.connected) return Promise.reject(domErr('NetworkError', 'GATT Server is disconnected. Cannot perform GATT operations.'));
      if (this.busy) {
        logIt('gattBusy');
        return Promise.reject(domErr('NetworkError', 'GATT operation already in progress.'));
      }
      this.busy = true;
      return later(S.opMs).then(() => {
        if (!this.gatt.connected) throw domErr('NetworkError', 'GATT Server is disconnected. Cannot perform GATT operations.');
        return fn();
      }).finally(() => {
        this.busy = false;
      });
    }
    async connect() {
      if (this.gatt.connected) return;
      await new Promise((resolve, reject) => {
        this.attempt = { reject };
        const go = () => (S.connectHang ? setTimeout(go, 50) : resolve());
        setTimeout(go, S.connectMs);
      });
      this.attempt = null;
      if (!S.inRange) throw domErr('NetworkError', 'Bluetooth Device is no longer in range.');
      this.gatt.connected = true;
      L = {
        state: bonded ? (allowed ? 0 : 2) : -1, // -1: not encrypted yet
        dec: new Decoder(MAX_IN),
        txCounter: 0,
        liveHz: 10,
        nextLive: 0,
        liveNow: false,
        jsonReadings: false,
        nextJson: 0,
        lease: new Lease(S.leaseMs, (t) => this.leaseStop(t)),
        txQueue: [],
        txBusy: false,
        sock: null,
        pairing: false,
      };
      logIt('connect', { state: L.state });
      // A phone the device does not know (forgotten there, or refused): it closes the link.
      if (L.state === 2) setTimeout(() => this.lose('device'), 300);
      this.openDevice();
      this.leaseTimer = setInterval(() => {
        if (!L) return;
        L.dec.tick(performance.now()).forEach((o) => this.rxOut(o));
        L.lease.check(performance.now());
      }, 250);
    }
    // The link is gone: by the phone (disconnect, forget), the device or the radio.
    lose(who) {
      if (!this.gatt.connected) return;
      logIt('lose', { who });
      if (L) L.lease.event(performance.now(), 'linkLost');
      this.gatt.connected = false;
      this.busy = false;
      clearInterval(this.leaseTimer);
      for (const k in this.chars) this.chars[k].notifying = false;
      const sock = L && L.sock;
      L = null;
      // The device side keeps running: a stop from the lease is sent before the socket closes.
      if (sock) setTimeout(() => sock.close(), 50);
      setTimeout(() => this.dispatchEvent(new Event('gattserverdisconnected')), 0);
    }
    touch(what) {
      if (L) L.lease.event(performance.now(), 'write');
      if (what !== 'subscribe') logIt(what);
    }
    leaseStop(t) {
      logIt('leaseStop');
      S.linkStop = true;
      // The demo's stop reports user_stop with this source (dev-only argument).
      this.internal({ stop: { _source: 'link' } });
      if (L) L.liveNow = true;
    }
    // ---- reads and writes ----
    read(ch) {
      if (ch !== this.chars.info) throw domErr('NotSupportedError', 'GATT operation not permitted.');
      if (L.state === -1) {
        // Not encrypted: the device answers 0x05, the system starts pairing (the page retries).
        this.pair();
        throw domErr('NetworkError', 'GATT operation failed for unknown reason.');
      }
      logIt('infoRead', { state: L.state });
      return new DataView(infoValue({ mtu: S.mtu, leaseMs: S.leaseMs, linkState: L.state }).buffer);
    }
    pair() {
      if (L.pairing) return;
      L.pairing = true;
      const my = L;
      setTimeout(() => {
        if (L !== my) return;
        bonded = true;
        keep('bonded', true);
        if (!S.pairWindow) {
          // Outside Pair a Phone: link state 2, the link closes and the device deletes the bond.
          my.state = 2;
          logIt('paired', { state: 2 });
          setTimeout(() => this.lose('device'), 400);
          return;
        }
        my.state = 1;
        logIt('paired', { state: 1 });
        if (S.knob !== 'wait') setTimeout(() => this.knob(S.knob === 'allow'), S.knobMs);
      }, S.pairMs);
    }
    knob(allow) {
      if (!L || L.state !== 1) return;
      if (allow) {
        allowed = true;
        keep('allowed', true);
        L.state = 0;
        logIt('allowed');
      } else {
        L.state = 2;
        logIt('refused');
        setTimeout(() => this.lose('device'), 1000);
      }
    }
    write(ch, b, withResponse) {
      const now = performance.now();
      // Every write refreshes the lease, whatever the outcome.
      L.lease.event(now, 'write');
      if (L.state === -1) throw domErr('NetworkError', 'GATT operation failed for unknown reason.');
      if (L.state !== 0) throw domErr('NotSupportedError', 'GATT Error Unknown.');
      if (ch === this.chars.stop && S.stopLost) {
        S.stopLost = false;
        logIt('stopLost');
        this.lose('radio');
        throw domErr('NetworkError', 'GATT Server is disconnected.');
      }
      if (ch === this.chars.stop && S.stopIgnored) return undefined;
      if (ch === this.chars.stop) {
        logIt('stopChar', { withResponse, bytes: b.length });
        // Section 8: what is waiting to run is dropped, one top-level "stopped" for each. (Here
        // every message of a slow device waits; none counts as already running.)
        for (const j of L.jobs || []) {
          j.dropped = true;
          logIt('dropped', { text: JSON.stringify(j.msg) });
          this.tx(ERRORS.stopped);
        }
        L.jobs = [];
        L.lease.event(now, 'stop');
        this.internal({ stop: {} });
        L.liveNow = true;
        return undefined;
      }
      if (ch === this.chars.live) {
        const r = liveWrite(b);
        logIt('liveWrite', { rate: r.rateHz, err: r.attError });
        if (r.attError) throw domErr(r.attError === '0x0d' ? 'InvalidModificationError' : 'NotSupportedError', 'GATT Error Unknown.');
        L.liveHz = r.rateHz;
        return undefined;
      }
      if (ch !== this.chars.rx) throw domErr('NotSupportedError', 'GATT operation not permitted.');
      if (b.length > 512) throw domErr('InvalidModificationError', 'Value is too long.');
      if (b.length > 1) logIt('frame', { len: b.length, head: b[0], withResponse });
      L.dec.write(b, now).forEach((o) => this.rxOut(o));
      return undefined;
    }
    rxOut(o) {
      if (o[0] === 'keepalive') logIt('keepalive');
      else if (o[0] === 'error') {
        logIt('frameError', { code: o[1] });
        this.tx(ERRORS[o[1]]);
      } else this.message(o[1]);
    }
    // ---- JSON from the phone ----
    message(text) {
      logIt('message', { text });
      let msg;
      try {
        msg = JSON.parse(text);
      } catch (e) {
        msg = null;
      }
      if (!msg || typeof msg !== 'object' || Array.isArray(msg)) {
        this.forward(text);
        return;
      }
      const now = performance.now();
      if (typeof msg.setMotor === 'number') L.lease.event(now, 'phoneSetMotor', msg.setMotor);
      if ('setMode' in msg) L.lease.event(now, 'phoneSetMode', String(msg.setMode).toLowerCase().indexOf('manual') >= 0 ? 'manual' : 'other');
      if ('stop' in msg) {
        L.lease.event(now, 'stop');
        L.liveNow = true;
      }
      // A slow device (runMs): one message waiting and one running at most, otherwise ble_busy
      // (section 7.1).
      if (S.runMs) {
        const my = L;
        if ((my.running || 0) >= 2) {
          logIt('bleBusy');
          this.tx(ERRORS.ble_busy);
          return;
        }
        my.running = (my.running || 0) + 1;
        const job = { msg };
        my.jobs = (my.jobs || []).concat([job]);
        setTimeout(() => {
          my.running--;
          my.jobs = my.jobs.filter((j) => j !== job);
          if (L === my && !job.dropped) this.run(msg);
        }, S.runMs * my.running);
        return;
      }
      this.run(msg);
    }
    run(msg) {
      const split = notOverBle(msg);
      if (split.reply) this.tx(JSON.stringify(split.reply));
      if (!split.rest) return;
      msg = split.rest;
      if ('streamReadings' in msg) {
        // At most 2 a second over Bluetooth; the reply says the rate used.
        const a = msg.streamReadings;
        delete msg.streamReadings;
        L.jsonReadings = a !== false;
        const r = {};
        if (a && typeof a === 'object') {
          if ('hz' in a) r.hz = Math.min(2, a.hz);
          if ('nonce' in a) r.nonce = a.nonce;
        }
        if (Object.keys(r).length) this.tx(JSON.stringify({ streamReadings: r }));
        if (!Object.keys(msg).length) return;
      }
      if ('phoneName' in msg && S.phoneName) {
        const a = msg.phoneName;
        delete msg.phoneName;
        S.name = String(a.name);
        this.tx(JSON.stringify({ phoneName: { nonce: a.nonce, name: S.name } }));
        if (!Object.keys(msg).length) return;
      }
      this.forward(JSON.stringify(msg));
    }
    forward(text) {
      if (L && L.sock && L.sock.readyState === 1) L.sock.send(text);
      else if (L) L.backlog = (L.backlog || []).concat([text]);
    }
    internal(obj) {
      const k = Object.keys(obj)[0];
      const v = obj[k] && typeof obj[k] === 'object' ? Object.assign({}, obj[k], { nonce: INTERNAL + (++S.nonce || (S.nonce = 1)) }) : obj[k];
      const text = JSON.stringify({ [k]: v });
      if (L && L.sock && L.sock.readyState === 1) L.sock.send(text);
      else if (L) L.backlog = (L.backlog || []).concat([text]);
      else if (this.lastSock && this.lastSock.readyState === 1) this.lastSock.send(text);
    }
    // ---- the device's brain: a DemoSocket ----
    openDevice() {
      const sock = new DemoSocket('ble');
      const my = L;
      my.sock = sock;
      this.lastSock = sock;
      sock.onopen = () => {
        sock.send(JSON.stringify({ streamReadings: { hz: 50, nonce: INTERNAL } }));
        for (const t of my.backlog || []) sock.send(t);
        my.backlog = [];
        this.poll(my);
      };
      sock.onmessage = (ev) => this.fromDevice(my, ev.data);
    }
    poll(my) {
      if (L !== my) return;
      if (my.sock.readyState === 1) my.sock.send(JSON.stringify({ getState: { nonce: INTERNAL - 1 } }));
      setTimeout(() => this.poll(my), 1000);
    }
    fromDevice(my, text) {
      let msg;
      try {
        msg = JSON.parse(text);
      } catch (e) {
        return;
      }
      if (L !== my) return;
      const now = performance.now();
      if (msg.readings) {
        this.reading(msg.readings, now);
        delete msg.readings;
      }
      for (const k of Object.keys(msg)) {
        const v = msg[k];
        if (v && typeof v === 'object' && typeof v.nonce === 'number' && v.nonce >= INTERNAL - 1) {
          if (k === 'getState') my.state0 = v;
          delete msg[k];
        }
      }
      // configList after a save is not sent over Bluetooth; wifiStatus only to a subscriber.
      if (msg.configList && !('nonce' in msg.configList)) delete msg.configList;
      if (msg.wifiStatus && !my.jsonReadings) delete msg.wifiStatus;
      if (msg.info && !msg.info.error) {
        const i = msg.info;
        i.transport = 'ble';
        i.maxFrame = MAX_IN;
        i.readingsMaxHz = 2;
        i.features = (i.features || []).filter((f) => NOT_OVER_BLE.indexOf(f) < 0).concat(S.phoneName ? ['phoneLink', 'phoneName'] : ['phoneLink']);
        i.ble = { proto: '1.0', mtu: S.mtu, maxReply: MAX_OUT, liveMaxHz: 20, leaseMs: S.leaseMs };
      }
      if (msg.getState && !msg.getState.error) {
        msg.getState.phoneLink = { on: true, running: true, connected: true, drives: my.lease.drives, paired: allowed ? 1 : 0 };
      }
      if (msg.clientList && Array.isArray(msg.clientList.clients)) {
        msg.clientList.clients = msg.clientList.clients.filter((c) => c.ip !== '192.0.2.20' || c.id !== my.sock.id)
          .map((c) => Object.assign({ transport: 'ws' }, c));
        msg.clientList.clients.unshift({ id: 99, you: true, transport: 'ble', ip: '', port: 0, connectedMs: 1000, readingsHz: my.jsonReadings ? 2 : 0, events: true, readingsDropped: 0 });
      }
      if (Object.keys(msg).length) this.tx(JSON.stringify(msg));
    }
    reading(r, now) {
      const my = L;
      if (r.stopLatched === false) S.linkStop = false;
      // A stop, or a mode other than manual, ends "the phone drives": seen as a change in the
      // readings (one already on its way when the phone's setMotor arrived does not count).
      const was = my.prev;
      if (was && ((r.stopLatched && !was.stopLatched) || (r.runMode !== 'MANUAL_CONTROL' && was.runMode === 'MANUAL_CONTROL'))) my.lease.drives = false;
      my.prev = { stopLatched: r.stopLatched, runMode: r.runMode };
      const st = my.state0 || {};
      if (my.liveNow || now >= my.nextLive) {
        my.liveNow = false;
        my.nextLive = now + 1000 / my.liveHz - 5;
        const flags = {
          stopLatched: !!r.stopLatched, phoneDrives: my.lease.drives, recording: !!st.recording,
          locked: !!(st.lock && st.lock.locked), rhythmic: r.detectMode === 'R', linkStop: !!S.linkStop && !!r.stopLatched,
          sensorFault: !!st.sensorFault,
        };
        S.lives = (S.lives || 0) + 1;
        this.chars.live.notify(livePacket(Object.assign({}, r, { runMode: r.runMode, flags })));
      }
      if (my.jsonReadings && now >= my.nextJson) {
        my.nextJson = now + 500;
        this.tx(JSON.stringify({ readings: r }));
      }
    }
    // A message to the phone: frames on TX, one message after another.
    tx(text) {
      if (!L) return;
      let bytes = utf8(text);
      if (bytes.length > MAX_OUT) bytes = utf8(ERRORS.reply_too_large);
      L.txQueue.push(bytes);
      this.pumpTx(L);
    }
    async pumpTx(my) {
      if (my.txBusy) return;
      my.txBusy = true;
      while (my.txQueue.length && L === my) {
        const bytes = my.txQueue.shift();
        const r = encode(bytes, S.mtu, 'out', my.txCounter);
        my.txCounter = r.counter;
        for (const f of r.frames) {
          if (L !== my) break;
          this.chars.tx.notify(f);
          if (r.frames.length > 1) await later(2);
        }
        await later(1);
      }
      my.txBusy = false;
    }
  }

  const device = new FakeDevice();

  const bluetooth = {
    getAvailability: () => Promise.resolve(S.available),
    requestDevice(opts) {
      logIt('requestDevice');
      const ok = opts && Array.isArray(opts.filters) && opts.filters.some((f) => (f.services || []).map((s) => String(s).toLowerCase()).indexOf(UUID.service) >= 0);
      if (!ok) return Promise.reject(new TypeError('the filter must name the Phone Link service'));
      return later(80).then(() => {
        if (S.chooser === 'cancel') throw domErr('NotFoundError', 'User cancelled the requestDevice() chooser.');
        permitted = true;
        keep('permitted', true);
        return device;
      });
    },
    getDevices: () => Promise.resolve(permitted ? [device] : []),
  };
  Object.defineProperty(Navigator.prototype, 'bluetooth', { configurable: true, get: () => bluetooth });

  // ---- test controls ----
  root.__fakeBle = {
    S,
    set(o) {
      Object.assign(S, o);
    },
    state: () => ({
      connected: device.gatt.connected, linkState: linkState(), drives: !!(L && L.lease.drives), liveHz: L && L.liveHz,
      bonded, allowed, permitted, linkStop: !!S.linkStop, forgot: S.forgot, lives: S.lives || 0, name: S.name,
    }),
    log: (kind) => S.log.filter((e) => !kind || e.kind === kind),
    messages: () => S.log.filter((e) => e.kind === 'message').map((e) => e.text),
    knob: (allow) => device.knob(allow !== false),
    // A message from the device to the phone, as it is.
    inject: (obj) => device.tx(JSON.stringify(obj)),
    // The link drops (out of range, the device's Bluetooth paused): as seen by the device.
    dropLink: () => device.lose('radio'),
    // A command from another client (a WebSocket app) to the device.
    other(obj) {
      const k = Object.keys(obj)[0];
      if (L && (k === 'setMotor' || k === 'setMode')) L.lease.event(performance.now(), k === 'setMotor' ? 'otherSetMotor' : 'otherSetMode');
      const s = new DemoSocket('other');
      s.onopen = () => {
        s.send(JSON.stringify(obj));
        setTimeout(() => s.close(), 300);
      };
    },
    reset() {
      for (const k of ['bonded', 'allowed', 'permitted']) store.removeItem('fakeble.' + k);
      bonded = allowed = permitted = false;
    },
  };
})(typeof window !== 'undefined' ? window : globalThis);
