// ble_proto.js: the Phone Link wire format (doc/BLE.md, protocol 1.0): frames, the Info value and
// the Live reading. Plain functions with no page state, so web/ui/tests/ble_proto_test.js runs
// them in Node against test/ble_vectors/vectors.json. Only in the Bluetooth (GitHub Pages) build.

const BLE_UUID = {
  service: 'e9f90001-8f0e-417a-b652-5e3dd62d6f63',
  info: 'e9f90002-8f0e-417a-b652-5e3dd62d6f63',
  rx: 'e9f90003-8f0e-417a-b652-5e3dd62d6f63',
  tx: 'e9f90004-8f0e-417a-b652-5e3dd62d6f63',
  stop: 'e9f90005-8f0e-417a-b652-5e3dd62d6f63',
  live: 'e9f90006-8f0e-417a-b652-5e3dd62d6f63',
};
const BLE_MAJOR = 1;
const BLE_FRAME_TIMEOUT_MS = 5000;
// Largest frame by direction: phone to device ("in", the ATT value limit) and device to phone.
const BLE_CAP = { in: 512, out: 244 };

// F, the largest frame for an ATT MTU (section 6, "Frame size").
function bleFrameSize(mtu, dir) {
  return Math.min(mtu - 3, BLE_CAP[dir]);
}

/*
 * One message (bytes, 1 or more) as frames of at most size bytes, starting at counter (0-63):
 * the first frame carries size - 3 message bytes, each further one size - 1. Returns
 * { frames, counter } with the counter for the next message.
 */
function bleEncode(bytes, size, counter) {
  const frames = [];
  let pos = 0;
  let first = true;
  while (first || pos < bytes.length) {
    const head = first ? 3 : 1;
    const n = Math.min(size - head, bytes.length - pos);
    const last = pos + n >= bytes.length;
    const f = new Uint8Array(head + n);
    f[0] = (first ? 0x80 : 0) | (last ? 0x40 : 0) | (counter & 63);
    if (first) {
      f[1] = bytes.length & 255;
      f[2] = bytes.length >> 8;
    }
    f.set(bytes.subarray(pos, pos + n), head);
    frames.push(f);
    pos += n;
    counter = (counter + 1) & 63;
    first = false;
  }
  return { frames, counter };
}

/*
 * The receiver of section 6.1, for one direction. push() takes one frame (a notification) and
 * the time in ms; tick() checks the 5 s timeout. Both return what came out, in order:
 * { message: text }, { error: code } or { keepalive: true }. The bytes of a message are decoded
 * as UTF-8 only once it is complete (a character can be split between frames).
 */
class BleRx {
  constructor(max) {
    this.max = max;
    this.cur = null;
  }

  _drop(out) {
    this.cur = null;
    out.push({ error: 'ble_frame_error' });
  }

  tick(now, out) {
    out = out || [];
    if (this.cur && now - this.cur.at >= BLE_FRAME_TIMEOUT_MS) this._drop(out);
    return out;
  }

  push(b, now) {
    const out = this.tick(now);
    if (b.length === 0) return out;
    if (b.length === 1) {
      out.push({ keepalive: true });
      return out;
    }
    const c = b[0] & 63;
    if (b[0] & 0x80) {
      if (this.cur) this._drop(out);
      const len = b.length >= 4 ? b[1] | (b[2] << 8) : 0;
      if (len === 0) {
        out.push({ error: 'ble_frame_error' });
        return out;
      }
      if (len > this.max) {
        out.push({ error: 'frame_too_large' });
        return out;
      }
      const n = b.length - 3;
      if (n > len) {
        out.push({ error: 'ble_frame_error' });
        return out;
      }
      if (b[0] & 0x40) {
        out.push(n === len ? { message: bleText(b.subarray(3)) } : { error: 'ble_frame_error' });
        return out;
      }
      this.cur = { len, buf: new Uint8Array(len), got: n, next: (c + 1) & 63, at: now };
      this.cur.buf.set(b.subarray(3), 0);
      return out;
    }
    const m = this.cur;
    if (!m) return out;
    if (c !== m.next || m.got + b.length - 1 > m.len) {
      this._drop(out);
      return out;
    }
    m.buf.set(b.subarray(1), m.got);
    m.got += b.length - 1;
    m.next = (c + 1) & 63;
    m.at = now;
    if (b[0] & 0x40) {
      this.cur = null;
      out.push(m.got === m.len ? { message: bleText(m.buf) } : { error: 'ble_frame_error' });
    }
    return out;
  }
}

const bleUtf8 = (s) => new TextEncoder().encode(s);
const bleText = (b) => new TextDecoder().decode(b);

// A DataView (Web Bluetooth) as a copy of its bytes: the browser may reuse the buffer.
function bleBytes(dv) {
  return new Uint8Array(dv.buffer.slice(dv.byteOffset, dv.byteOffset + dv.byteLength));
}

const bleU16 = (b, i) => b[i] | (b[i + 1] << 8);

// The Info characteristic (section 5); null if it is too short to be one.
function bleParseInfo(b) {
  if (b.length < 13) return null;
  return {
    major: b[0],
    minor: b[1],
    mtu: bleU16(b, 2),
    maxIn: bleU16(b, 4),
    maxOut: bleU16(b, 6),
    liveFormats: b[8],
    leaseMs: b[9] * 100,
    liveMaxHz: b[10],
    caps: b[11],
    linkState: b[12],
  };
}

const BLE_FLAGS = ['stopLatched', 'phoneDrives', 'recording', 'locked', 'rhythmic', 'broadcastDropped', 'linkStop', 'sensorFault'];
const BLE_RUN = ['manual', 'automatic', 'plugin'];
const BLE_CTL = ['running', 'cooldown', 'resuming'];

/*
 * A Live notification, format 1 (section 9.1), as in vectors.json: the fields as sent (seq is
 * its low 16 bits, ctlLeftMs in whole 100 ms) and flags by name. null for another format, a
 * short value, or a run mode or automatic state this page does not know.
 */
function bleParseLive(b) {
  if (b.length < 20 || b[0] !== 1) return null;
  const runMode = BLE_RUN[b[15] & 3];
  const ctl = BLE_CTL[(b[15] >> 2) & 3];
  if (!runMode || !ctl) return null;
  const flags = {};
  BLE_FLAGS.forEach((name, i) => {
    if (b[1] & (1 << i)) flags[name] = true;
  });
  return {
    seq: bleU16(b, 2),
    sampleMs: (b[4] | (b[5] << 8) | (b[6] << 16) | (b[7] << 24)) >>> 0,
    pressure: bleU16(b, 8),
    arousal: bleU16(b, 10),
    threshold: bleU16(b, 12),
    motor: b[14],
    runMode,
    ctl,
    denials: bleU16(b, 16),
    ctlLeftMs: bleU16(b, 18) * 100,
    flags,
  };
}

// The Live write (section 9.2): rate in Hz, format 1.
function bleLiveWrite(hz) {
  return new Uint8Array([Math.max(1, Math.min(255, Math.round(hz))), 1]);
}

/*
 * What this phone or computer is, for the device's Paired Devices menu (phoneName, section 11.3):
 * "Mac", "Windows PC", an Android phone's model. platform and model: from navigator.userAgentData,
 * '' where the browser has none; ua: navigator.userAgent. '' if it cannot be told. Browsers do not
 * give a page the computer's or the user's name.
 */
function blePhoneName(platform, model, ua) {
  const s = platform && platform !== 'Unknown' ? platform : ua;
  if (/Android/i.test(s)) {
    if (model) return model;
    // "(Linux; Android 13; Pixel 7 Build/...)"; Chrome now writes "K" there for every phone.
    const m = /Android [^;)]*; ([^;)]+?)(?: Build\/[^;)]*)?[;)]/.exec(ua);
    return m && !/^(K|Mobile|Tablet)$/.test(m[1]) ? m[1] : 'Android phone';
  }
  const ios = /iPhone|iPad/.exec(s);
  if (ios) return ios[0];
  if (/Chrom(e|ium) ?OS|CrOS/.test(s)) return 'Chromebook';
  if (/Windows/.test(s)) return 'Windows PC';
  if (/mac ?OS|Macintosh/i.test(s)) return 'Mac';
  return /Linux/.test(s) ? 'Linux PC' : '';
}
