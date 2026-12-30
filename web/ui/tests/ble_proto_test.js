// ble_proto_test.js: the page's Phone Link codec (src/js/ble_proto.js) and the fake device's
// (dev/fake_bluetooth.js, FakeBleProto) against test/ble_vectors/vectors.json, in Node.
//   node web/ui/tests/ble_proto_test.js
// No packages needed. Exit status 1 if a check fails.
'use strict';

const fs = require('fs');
const path = require('path');
const vm = require('vm');

const UI = path.join(__dirname, '..');
// BLE_VECTORS: another vectors.json (for example a firmware branch's).
const V = JSON.parse(fs.readFileSync(process.env.BLE_VECTORS || path.join(UI, '..', '..', 'test', 'ble_vectors', 'vectors.json'), 'utf8'));

// The page's file as the build has it (plain declarations), with its names handed out.
const page = (() => {
  const src = fs.readFileSync(path.join(UI, 'src', 'js', 'ble_proto.js'), 'utf8');
  const ctx = vm.createContext({ TextEncoder, TextDecoder });
  vm.runInContext(src + '\n;this.out = { BLE_UUID, BLE_FRAME_TIMEOUT_MS, bleFrameSize, bleEncode, BleRx, bleParseInfo, bleParseLive, bleLiveWrite, bleUtf8, blePhoneName };', ctx);
  return ctx.out;
})();
const fake = (() => {
  const ctx = vm.createContext({ TextEncoder, TextDecoder, Math, JSON });
  ctx.globalThis = ctx;
  vm.runInContext(fs.readFileSync(path.join(UI, 'dev', 'fake_bluetooth.js'), 'utf8'), ctx);
  return ctx.FakeBleProto;
})();

let pass = 0;
let fail = 0;
function check(name, ok, detail) {
  if (ok) pass++;
  else {
    fail++;
    console.log('FAIL ' + name + (detail === undefined ? '' : ' -> ' + JSON.stringify(detail)));
  }
}
const hex = (b) => Buffer.from(b).toString('hex');
const unhex = (s) => Uint8Array.from(Buffer.from(s, 'hex'));
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

// ---- constants ----
check('UUIDs (page)', same(page.BLE_UUID, V.uuids), page.BLE_UUID);
check('UUIDs (fake)', same(Object.assign({}, fake.UUID), V.uuids));
check('frame timeout', page.BLE_FRAME_TIMEOUT_MS === V.limits.frameTimeoutMs);
check('limits (fake)', fake.MAX_IN === V.limits.maxMessageIn && fake.MAX_OUT === V.limits.maxMessageOut);
check('frame caps', page.bleFrameSize(1000, 'in') === V.limits.maxFrameIn && page.bleFrameSize(1000, 'out') === V.limits.maxFrameOut);

// ---- encode: both codecs, both directions ----
for (const e of V.framing.encode) {
  const bytes = page.bleUtf8(e.message);
  const r = page.bleEncode(bytes, page.bleFrameSize(e.mtu, e.direction), e.counterStart);
  check('encode (page): ' + e.name, same(r.frames.map(hex), e.frames) && r.counter === e.counterNext, { got: r.frames.map(hex).slice(0, 3), n: r.frames.length, c: r.counter });
  const f = fake.encode(bytes, e.mtu, e.direction, e.counterStart);
  check('encode (fake): ' + e.name, same(f.frames.map(hex), e.frames) && f.counter === e.counterNext);
  // What the other side makes of it.
  const out = [];
  const rx = new page.BleRx(e.direction === 'in' ? V.limits.maxMessageIn : V.limits.maxMessageOut);
  r.frames.forEach((fr) => out.push(...rx.push(fr, 0)));
  check('round trip: ' + e.name, same(out, [{ message: e.message }]), out);
}

// ---- decode: steps with a virtual clock ----
function runDecode(d, make, push, tick, norm) {
  const rx = make(d.maxMessage);
  let now = 0;
  const got = [];
  const want = [];
  for (const s of d.steps) {
    let out;
    if ('waitMs' in s) {
      now += s.waitMs;
      out = tick(rx, now);
    } else out = push(rx, unhex(s.write), now);
    got.push(out.map(norm));
    want.push(s.out);
  }
  return { ok: same(got, want), got, want };
}
for (const d of V.framing.decode) {
  const p = runDecode(d, (m) => new page.BleRx(m), (rx, b, t) => rx.push(b, t), (rx, t) => rx.tick(t), (o) => o);
  check('decode (page): ' + d.name, p.ok, p.got);
  const f = runDecode(d, (m) => new fake.Decoder(m), (rx, b, t) => rx.write(b, t), (rx, t) => rx.tick(t),
    (o) => (o[0] === 'message' ? { message: o[1] } : o[0] === 'error' ? { error: o[1] } : { keepalive: true }));
  check('decode (fake): ' + d.name, f.ok, f.got);
}

// ---- keepalive ----
check('keepalive is one byte', V.keepalive.write === '00' && same(new page.BleRx(2048).push(unhex('00'), 0), [{ keepalive: true }]));

// ---- error replies: the fake's texts; the page parses them as JSON with a code ----
for (const e of V.errors) {
  check('error text (fake): ' + e.code, fake.ERRORS[e.code] === e.json);
  check('error parses: ' + e.code, JSON.parse(e.json).code === e.code);
}

// ---- Info ----
for (const i of V.info) {
  const p = page.bleParseInfo(unhex(i.hex));
  check('info (page): ' + i.name, p && p.major === 1 && p.minor === 0 && p.mtu === i.fields.mtu && p.leaseMs === i.fields.leaseMs &&
    p.linkState === i.fields.linkState && p.maxIn === 2048 && p.maxOut === 4096 && p.liveMaxHz === 20 && p.liveFormats === 1, p);
  check('info (fake): ' + i.name, hex(fake.infoValue(i.fields)) === i.hex);
}
check('info: short value refused', page.bleParseInfo(new Uint8Array(12)) === null);

// ---- Live ----
for (const l of V.live) {
  const p = page.bleParseLive(unhex(l.hex));
  const want = Object.assign({}, l.reading, {
    seq: l.reading.seq & 0xffff,
    sampleMs: l.reading.sampleMs % 4294967296,
    pressure: Math.min(65535, l.reading.pressure),
    arousal: Math.min(65535, l.reading.arousal),
    threshold: Math.min(65535, l.reading.threshold),
    denials: Math.min(65535, l.reading.denials),
    ctlLeftMs: Math.min(65535, Math.ceil(l.reading.ctlLeftMs / 100)) * 100,
  });
  const keys = Object.keys(want).sort();
  const sortObj = (o) => Object.keys(o).sort().reduce((a, k) => ((a[k] = o[k]), a), {});
  const norm = (o) => keys.reduce((a, k) => ((a[k] = k === 'flags' ? sortObj(o[k]) : o[k]), a), {});
  check('live (page): ' + l.name, p && same(norm(p), norm(want)), { got: p, want });
  check('live (fake): ' + l.name, hex(fake.livePacket(l.reading)) === l.hex, hex(fake.livePacket(l.reading)));
}
check('live: other format refused', page.bleParseLive(Uint8Array.from([2].concat(new Array(19).fill(0)))) === null);

// ---- Live writes ----
for (const w of V.liveWrite) {
  const r = fake.liveWrite(unhex(w.write));
  check('liveWrite (fake): ' + w.write, w.attError ? r.attError === w.attError : same(r, w.result), r);
}
check('liveWrite (page): 10 Hz', hex(page.bleLiveWrite(10)) === '0a01');
check('liveWrite (page): 1 Hz', hex(page.bleLiveWrite(1)) === '0101');

// ---- Stop ----
for (const s of V.stop) {
  const r = fake.stopWrite(unhex(s.write), s.linkState === undefined ? 0 : s.linkState);
  check('stop (fake): ' + s.name, r.attError === s.attError && r.effect === s.effect, r);
}

// ---- lease: the fake's model on the vectors' timelines, checked every 250 ms ----
for (const l of V.lease) {
  const stops = [];
  const lease = new fake.Lease(l.leaseMs, (t) => stops.push(t));
  const end = 20000;
  let i = 0;
  for (let t = 0; t <= end; t += 50) {
    while (i < l.events.length && l.events[i].t <= t) {
      const e = l.events[i++];
      lease.event(e.t, e.ev, e.ev === 'phoneSetMotor' || e.ev === 'otherSetMotor' ? e.speed : e.mode);
    }
    if (t % 250 === 0) lease.check(t);
  }
  const x = l.expect;
  const ok = x.stop ? stops.length === 1 && stops[0] >= x.notBeforeMs && stops[0] <= x.notAfterMs : stops.length === 0;
  check('lease (fake): ' + l.name, ok, stops);
}

// ---- commands not offered over Bluetooth ----
for (const c of V.commands) {
  const r = fake.notOverBle(JSON.parse(c.request));
  if (JSON.parse(c.reply)[Object.keys(JSON.parse(c.reply))[0]].code === 'not_over_ble') {
    check('not_over_ble (fake): ' + c.name, r.reply && JSON.stringify(r.reply) === c.reply && r.rest === null, r.reply);
  } else check('passed on (fake): ' + c.name, r.reply === null && same(r.rest, JSON.parse(c.request)));
}

// ---- the name for Paired Devices ----
const CHROME = (os) => 'Mozilla/5.0 (' + os + ') AppleWebKit/537.36 (KHTML, like Gecko) Chrome/140.0.0.0 Safari/537.36';
for (const [platform, model, os, want] of [
  ['Android', 'Pixel 8', 'Linux; Android 10; K', 'Pixel 8'],
  ['Android', '', 'Linux; Android 10; K', 'Android phone'],
  ['macOS', '', 'Macintosh; Intel Mac OS X 10_15_7', 'Mac'],
  ['Windows', '', 'Windows NT 10.0; Win64; x64', 'Windows PC'],
  ['Linux', '', 'X11; Linux x86_64', 'Linux PC'],
  ['Chrome OS', '', 'X11; CrOS x86_64 14541.0.0', 'Chromebook'],
  ['Chromium OS', '', 'X11; CrOS x86_64 14541.0.0', 'Chromebook'],
  // No userAgentData: the user agent alone.
  ['', '', 'Linux; Android 13; Pixel 7 Build/TQ3A.230805.001', 'Pixel 7'],
  ['', '', 'Linux; Android 13; SM-S918B', 'SM-S918B'],
  ['', '', 'Linux; Android 10; K', 'Android phone'],
  ['', '', 'Macintosh; Intel Mac OS X 10_15_7', 'Mac'],
  ['', '', 'Windows NT 10.0; Win64; x64', 'Windows PC'],
  ['', '', 'X11; CrOS x86_64 14541.0.0', 'Chromebook'],
  ['Unknown', '', 'X11; Linux x86_64', 'Linux PC'],
  ['', '', 'iPhone; CPU iPhone OS 18_0 like Mac OS X', 'iPhone'],
  ['', '', 'PlayStation 5', ''],
]) {
  const got = page.blePhoneName(platform, model, CHROME(os));
  check('name: ' + [platform, model, os].join(' | '), got === want, got);
}

console.log(pass + '/' + (pass + fail) + ' passed');
process.exit(fail ? 1 : 0);
