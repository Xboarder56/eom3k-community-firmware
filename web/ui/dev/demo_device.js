// demo_device.js: a pretend device for the standalone demo page (build_page.py --demo).
//
// Never part of the firmware's page: build_page.py adds it only to web/ui/dist/demo.html, as a
// script that runs before the page's own and puts DemoSocket in place of WebSocket. The page
// then talks to this the way it talks to a device (doc/WebSocket.md), with nothing on the network.
// A port of the essentials of web/ui/dev/mock_device.py, all data synthetic:
//   - an automatic session that starts by itself a few seconds after the page opens: the motor
//     ramps up, the limit stops it (a denial) and the cooldown passes, a few times, with a mark,
//     then one orgasm and the return to manual; the session is recorded to a new recording;
//   - two older recordings for the Recordings page;
//   - a working pressure calibration (Limit Scaling): the pretend user rests and then clenches;
//   - a pretend list for Browse plugins; plugin install (loaded at once), remove, settings, plugin settings (pluginConfig), lock,
//     restart.
// The Bluetooth tests (web/ui/tests/ble_page_test.js) also use it as the device behind their
// fake Bluetooth device (fake_bluetooth.js): window.DemoSocket, window.DEMO_NO_AUTOSTART (no
// session by itself) and stop's _source (the source of its user_stop event) are for them.
// The fixture (configSchema and configList) is set into FIXTURE by build_page.py.

/* global DEMO_FIXTURE */
(function () {
  'use strict';
  const FIXTURE = DEMO_FIXTURE;
  const FEATURES = ['readingsHz', 'errorCodes', 'getWiFiStatus', 'getSDStatus', 'getState', 'streamEvents',
    'recordingState', 'mark', 'calibration', 'configSchema', 'readingsFull', 'denialReason',
    'pluginInstall', 'logGet', 'serialCmd', 'readingsDropped', 'recordingControl', 'clientList',
    'pluginRemove', 'setTime', 'configSave', 'timeQuery', 'restartReply', 'configRestart', 'stop',
    'calibrate', 'inflation', 'knobLight', 'statePlugins', 'pluginConfig',
    'calibrateLimit'];
  const CSV_HEADER = 'millis,pressure,avg_pressure,arousal,motor_speed,sensitivity_threshold,detect_state,' +
    'detect_mode_used,baseline,sustained_ms,peak_count,last_interval_ms,events\n';
  const MODES = ['MANUAL_CONTROL', 'AUTOMAITC_CONTROL', 'PLUGIN_CONTROL'];
  const DETECT = ['IDLE', 'SUSTAINED', 'RHYTHMIC', 'DETECTED'];
  const PLUGIN_MAX = 49152;
  const STEP_MS = 1000 / 35;
  const REST = 3150; // resting pressure, 77 % of the sensor's range
  const FW = '2.1.1-dev.17+demo';
  // The pretend session: this many denials, then the orgasm.
  const DENIALS_BEFORE_ORGASM = 4;
  const AUTOSTART_MS = 4000;

  // ---- small helpers ----
  function prng(seed) {
    let a = seed >>> 0;
    return function () {
      a = (a + 0x6d2b79f5) >>> 0;
      let t = a;
      t = Math.imul(t ^ (t >>> 15), t | 1);
      t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
      return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    };
  }
  let rnd = prng(20261206);
  const randint = (lo, hi) => lo + Math.floor(rnd() * (hi - lo + 1));
  function gauss(r, sd) {
    const u = Math.max(1e-9, r());
    return Math.sqrt(-2 * Math.log(u)) * Math.cos(2 * Math.PI * r()) * sd;
  }
  const CRC_TABLE = (function () {
    const t = new Uint32Array(256);
    for (let n = 0; n < 256; n++) {
      let c = n;
      for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
      t[n] = c >>> 0;
    }
    return t;
  })();
  // CRC-32 of a byte string (one character per byte).
  function crc32(s) {
    let c = 0xffffffff;
    for (let i = 0; i < s.length; i++) c = CRC_TABLE[(c ^ s.charCodeAt(i)) & 0xff] ^ (c >>> 8);
    return (c ^ 0xffffffff) >>> 0;
  }
  function pad(n) {
    return (n < 10 ? '0' : '') + n;
  }
  function logName(d) {
    return 'log-' + d.getFullYear() + pad(d.getMonth() + 1) + pad(d.getDate()) + '-' + pad(d.getHours()) + pad(d.getMinutes()) + pad(d.getSeconds()) + '.csv';
  }
  function row(t, p, pavg, arousal, motor, limit, detect, baseline, sustained, ev) {
    return Math.round(t) + ',' + Math.round(p) + ',' + Math.round(pavg) + ',' + Math.floor(arousal) + ',' + motor + ',' + limit + ',' + detect + ',S,' + baseline + ',' + sustained + ',0,0,' + ev + '\n';
  }

  // An older recording as the device writes it (mock_device.py synthetic_csv): squeezes, denials,
  // marks, and in a long one an applied calibration, an orgasm and the return to manual.
  function syntheticCsv(rows, seed) {
    const r = prng(seed);
    const out = [CSV_HEADER];
    let arousal = 0;
    let motor = 20;
    const limit = 600;
    let lastP = REST;
    let sq = null;
    let t = 0;
    for (let i = 0; i < rows; i++) {
      t += 29;
      if (sq === null && r() < 0.02) sq = [t, 500 + Math.floor(r() * 700), 80 + Math.floor(r() * 320)];
      let p = REST + gauss(r, 3);
      if (sq) {
        const k = (t - sq[0]) / sq[1];
        if (k >= 1) sq = null;
        else p += sq[2] * Math.sin(Math.PI * k);
      }
      arousal = Math.max(0, arousal * 0.995 + Math.max(0, p - lastP) * 0.8);
      lastP = p;
      const ev = [];
      const over = rows > 2000 && i >= rows - 300;
      if (i === 0) ev.push('mode_auto');
      if (sq && sq[0] === t) ev.push('edge');
      if (over) {
        motor = 0;
        if (i === rows - 300) ev.push('orgasm', 'mode_manual');
      } else if (arousal >= limit) {
        ev.push('denial');
        motor = 0;
        arousal *= 0.9;
      } else if (motor < 180) {
        motor += 1;
      }
      if (i % 2000 === 1000) ev.push('mark' + (1 + (Math.floor(i / 2000) % 9)));
      if (i === 400 && rows > 2000) ev.push('calibration');
      out.push(row(t, p, p, arousal, motor, limit, 0, REST, 0, ev.join('|')));
    }
    return out.join('');
  }

  class Refused extends Error {
    constructor(code, extra) {
      super(code);
      this.reply = Object.assign({ code }, extra || {});
    }
  }

  // ---- the device ----
  const D = {
    clients: [],
    nextId: 1,
    downUntil: 0,
    boots: 0,
    autostarted: false,
    logs: {},
    plugins: [
      { name: 'smart-lock', displayName: 'Smart Lock', version: '0.2.0', type: 'feature', description: 'Locks the device buttons during a session', hasSettings: true, permissions: ['ui:lock'], warningId: '' },
      { name: 'sensitivity-per-denial', displayName: 'Sensitivity Per Denial', version: '0.1.0', type: 'feature', description: 'Lowers the limit a little after each denial', hasSettings: true, permissions: ['arousal:read', 'arousal:write', 'ui:notify'], warningId: '' },
    ],
    // pluginConfig: the settings as the firmware describes them (as mock_device.py).
    pluginSettings: {
      'smart-lock': [
        { key: 'enabled', label: 'Enable Smart Lock', type: 'bool', value: true, default: false },
        { key: 'host', label: 'Timer Address', type: 'string', value: 'smarttimer.local', default: 'smarttimer.local', maxLength: 128 },
        { key: 'game_goal', label: 'Edge Goal (0=off)', type: 'int', value: 0, default: 0, min: 0, max: 100 },
        { key: 'lock_min', label: 'Lock Time min (0=no)', type: 'int', value: 30, default: 30, min: 0, max: 240 },
        { key: 'orgasm_unlock', label: 'Unlock After Orgasm', type: 'bool', value: false, default: false },
        { key: 'show_toasts', label: 'Show Messages', type: 'bool', value: true, default: true },
      ],
      'sensitivity-per-denial': [
        { key: 'enabled', label: 'Enable Sensitivity Per Denial', type: 'bool', value: true, default: false },
        { key: 'step_pct', label: 'Lower Per Denial %', type: 'int', value: 5, default: 5, min: 1, max: 25 },
        { key: 'max_pct', label: 'Max Total Lower %', type: 'int', value: 30, default: 30, min: 1, max: 80 },
        { key: 'use_device_count', label: 'Use Device Denial Count', type: 'bool', value: false, default: false },
      ],
    },
    skipped: [],
    removed: new Set(),
    t0: 0,
    timer: 0,
  };
  const schemaHelp = [];
  const schemaNoHelp = [];
  for (const p of FIXTURE.schemaPagesHelp) for (const it of p.items) schemaHelp.push(it);
  for (const p of FIXTURE.schemaPagesNoHelp) for (const it of p.items) schemaNoHelp.push(it);
  const byKey = {};
  for (const it of schemaHelp) byKey[it.key] = it;
  D.config = Object.assign({}, FIXTURE.configList, {
    wifi_on: true, wifi_ssid: 'DemoNet', wifi_key: '',
    // Limit Scaling on and calibrated, so the calibration and the scale can be tried.
    cal_enabled: true, cal_ref_clench: 285, cal_clench: 285, cal_rest: REST, cal_noise: 6,
    // Inflation check on: the pretend plug rests at 77 %, a point under the target.
    inflation_target_percent: 78,
  });
  (function () {
    const now = Date.now();
    D.logs[logName(new Date(now - 26 * 3600e3))] = syntheticCsv(7000, 3);
    D.logs[logName(new Date(now - 50 * 3600e3))] = syntheticCsv(900, 2);
  })();

  function millis() {
    return Math.round(performance.now() - D.t0);
  }

  function boot() {
    D.t0 = performance.now();
    D.boots++;
    Object.assign(D, {
      mode: 0, motor: 0, motorF: 0, stopLatched: false, arousal: 0, pressure: REST, pavg: REST,
      baseline: REST, lastP: REST, trough: REST, inflLevel: null, inflStill: 0, inflResting: false, denials: 0, seq: 0, ctl: 'running', cooldownUntil: 0,
      holdoffUntil: 0, ctlLeft: 0, detect: 0, sustainedMs: 0, squeeze: null, nextSqueeze: 2000,
      recording: null, savingUntil: 0, savingName: null, lock: { locked: false, reason: '' },
      upload: null, restarting: false, orgasmAt: 0, sessionDenials: 0, gapMax: 31,
    });
    D.cal = { phase: 'off', scaleRun: false, pending: false, squeezes: 0, stepStart: 0, result: null, failure: '', want: null, sizes: [], peak: 0, max: 0, restSum: 0, restSq: 0, restN: 0, nextClench: 0 };
    D.knob = 0x0000ff; // the manual mode colour
    D.knobSent = null;
  }
  boot();

  const sessionActive = () => D.mode !== 0 || D.motor > 0;

  function scalePermille() {
    const c = D.config.cal_clench || 0;
    const ref = D.config.cal_ref_clench || 0;
    if (!D.config.cal_enabled || c <= 0 || ref <= 0) return 1000;
    return Math.max(500, Math.min(2000, Math.floor((c * 1000 + Math.floor(ref / 2)) / ref)));
  }
  const inForce = () => Math.floor((D.config.sensitivity_threshold * scalePermille() + 500) / 1000);
  const threshold = () => Math.max(10, inForce());

  function emitEvent(name, value, extra) {
    const ev = Object.assign({ name, value, millis: millis() }, extra || {});
    for (const c of D.clients) if (c.events) c.deliver({ event: ev });
  }
  function broadcastSystem(msg) {
    for (const c of D.clients) if (c.system) c.deliver(msg);
  }
  function markRow(name) {
    if (D.recording) D.recording.pending.push(name);
  }
  // The knob light (ui/knob_light.c): the mode colour, the arousal colour in automatic mode; the
  // knob_light event on a change, at most every 200 ms, the latest always following.
  function knobReport(now) {
    if (D.knobSent && (D.knobSent[0] === D.knob || now - D.knobSent[1] < 200)) return;
    D.knobSent = [D.knob, now];
    emitEvent('knob_light', D.knob, { knobLight: knobText() });
  }
  const knobText = () => '#' + (D.config.led_brightness ? D.knob : 0).toString(16).padStart(6, '0');
  function setMode(m) {
    if (m === D.mode) return;
    D.mode = m;
    D.knob = ((m + 1) & 4 ? 0xff0000 : 0) | ((m + 1) & 2 ? 0xff00 : 0) | ((m + 1) & 1 ? 0xff : 0);
    if (m === 1) {
      D.ctl = 'running';
      D.motorF = D.config.motor_min_speed;
      D.sessionDenials = 0;
      D.orgasmAt = 0;
    }
    emitEvent('mode_set', m, { runMode: MODES[m] });
    markRow(['mode_manual', 'mode_auto', 'mode_plugin'][m]);
  }

  // ---- calibration, as on the device: 20 s at rest (8 s without Limit Scaling), then three clenches ----
  const calRestMs = () => (D.cal.scaleRun ? 20000 : 8000);
  const CAL_SQUEEZE_MS = 15000;
  const calMeasuring = () => D.cal.phase === 'rest' || D.cal.phase === 'squeeze';
  function calFail(why) {
    D.cal.phase = 'failed';
    D.cal.failure = why;
  }
  function calStep(now, p) {
    const c = D.cal;
    if (c.want) {
      const w = c.want;
      c.want = null;
      c.pending = false;
      if (w === 'start' || w === 'startPlain') {
        Object.assign(c, { phase: 'rest', scaleRun: w === 'start', squeezes: 0, stepStart: now, result: null, failure: '', sizes: [], peak: 0, max: 0, restSum: 0, restSq: 0, restN: 0, rise: 0, lastEnd: 0 });
      } else if (w === 'abort') {
        if (calMeasuring()) calFail('aborted');
        else c.phase = 'off';
      } else if (w === 'applyLimit' && c.phase === 'result') {
        D.config.sensitivity_threshold = c.result.suggested;
        c.phase = 'off';
        setTimeout(saved, 300);
      } else if (w === 'apply' && c.result && !c.result.reject && !c.result.applied) {
        D.config.cal_clench = c.result.squeeze;
        D.config.cal_rest = c.result.rest;
        D.config.cal_noise = c.result.noise;
        if (!D.config.cal_ref_clench) D.config.cal_ref_clench = c.result.squeeze;
        c.result.applied = true;
        markRow('calibration');
        setTimeout(saved, 300);
      }
    }
    if (!calMeasuring()) return;
    if (D.mode !== 0) return calFail('not_manual');
    if (D.motor > 0) return calFail('motor_on');
    if (D.lock.locked) return calFail('locked');
    if (c.phase === 'rest') {
      c.restSum += p;
      c.restSq += p * p;
      c.restN++;
      if (now - c.stepStart >= calRestMs()) {
        c.phase = 'squeeze';
        c.stepStart = now;
        c.nextClench = now + 1500;
      }
      return;
    }
    // The squeezes: the pretend user clenches about every 2.5 s.
    const rest = c.restSum / c.restN;
    const above = p - rest;
    c.rise = Math.max(0, Math.round(above));
    if (above > 50) {
      c.peak = Math.max(c.peak, above);
      c.max = Math.max(c.max, p);
    } else if (c.peak) {
      c.sizes.push(Math.round(c.peak));
      c.peak = 0;
      c.squeezes = c.sizes.length;
      c.lastEnd = now;
    }
    if (c.sizes.length >= 3) {
      const s = c.sizes.slice().sort((a, b) => a - b);
      const noise = Math.max(1, Math.round(Math.sqrt(Math.max(0, c.restSq / c.restN - rest * rest)) * 2));
      const ref = D.config.cal_ref_clench || s[1];
      c.result = {
        rest: Math.round(rest), noise, squeeze: s[1], smallest: s[0], largest: s[2], maxReading: Math.round(c.max),
        applied: false, scalePermille: Math.round((s[1] * 1000) / ref), reject: '',
      };
      if (s[2] > 2 * s[0]) c.result.reject = 'uneven';
      if (!c.scaleRun) {
        const pct = D.config.calibrate_limit_percent || 100;
        c.result = { rest: c.result.rest, noise, squeeze: s[1], smallest: 0, largest: 0, maxReading: 0, applied: false,
          suggested: Math.max(10, Math.min(2048, Math.floor((s[1] * pct) / 100))), warnings: [] };
      }
      c.phase = 'result';
    } else if (now - c.stepStart >= CAL_SQUEEZE_MS) {
      calFail('no_squeeze');
    }
  }
  function calStatus() {
    const c = D.cal;
    const out = { phase: c.phase, scaleRun: c.scaleRun, pending: c.pending, enabled: !!D.config.cal_enabled, scalePermille: scalePermille() };
    if (calMeasuring()) {
      out.squeezes = c.squeezes;
      out.remainingMs = Math.max(0, (c.phase === 'rest' ? calRestMs() : CAL_SQUEEZE_MS) - (millis() - c.stepStart));
    }
    if (c.phase === 'squeeze') {
      // As the device: the latest rise over rest, the rise that counts, and the screen's prompt.
      out.rise = c.rise || 0;
      out.riseNeeded = 50;
      if (c.scaleRun) out.prompt = c.peak ? 'hold' : millis() - (c.lastEnd || 0) < 2000 ? 'relax' : 'clench';
    }
    if (c.phase === 'failed') out.failure = c.failure;
    if (c.phase === 'result') out.result = Object.assign({}, c.result, c.scaleRun ? null : { limit: D.config.sensitivity_threshold });
    return out;
  }

  // ---- the simulation, 35 steps a second ----
  function inflation() {
    const pct = D.inflLevel == null ? null : Math.min(100, Math.max(0, Math.floor((Math.max(0, D.inflLevel) * 100 + 2047) / 4095)));
    const target = D.config.inflation_target_percent || 0;
    let status = 'off';
    if (target) status = !D.inflResting || pct == null ? 'motor' : pct < target - 2 ? 'low' : pct > target + 2 ? 'high' : 'ok';
    return { percent: pct, target, status };
  }

  function step() {
    D.seq++;
    const now = millis();
    const cfg = D.config;
    const maxSpeed = Math.max(1, cfg.motor_max_speed);
    const drive = D.motor / maxSpeed;
    const cal = calMeasuring();
    if (cal) {
      // The pretend user keeps still, then clenches firmly about every 2.5 s.
      if (D.cal.phase === 'squeeze' && !D.squeeze && now >= D.cal.nextClench) {
        D.squeeze = [now, 900, 270 + randint(0, 30)];
        D.cal.nextClench = now + 2500;
      } else if (D.cal.phase === 'rest') {
        D.squeeze = null;
      }
    } else if (!D.squeeze && now >= D.nextSqueeze) {
      // Squeezes come more often and harder as the motor speeds up.
      D.squeeze = [now, randint(500, 1300), randint(60, 300) * (0.5 + 1.1 * drive)];
      D.nextSqueeze = now + randint(1200, 4200) / (0.5 + drive);
    }
    let p = D.baseline + gauss(rnd, 3);
    if (D.squeeze) {
      const k = (now - D.squeeze[0]) / D.squeeze[1];
      if (k >= 1) D.squeeze = null;
      else p += D.squeeze[2] * Math.sin(Math.PI * k);
    }
    // After the orgasm: strong rhythmic contractions for a few seconds.
    if (D.orgasmAt && now - D.orgasmAt < 6000) p += 260 * Math.max(0, Math.sin(((now - D.orgasmAt) / 800) * 2 * Math.PI));
    D.pressure = p;
    D.pavg = D.pavg * 0.8 + p * 0.2;
    // Inflation check, as util/inflation.c: motor off for 1 s, then smoothed over 2 s.
    if (D.motor > 0) {
      D.inflResting = false;
      D.inflStill = now;
    } else if (now - D.inflStill >= 1000) {
      D.inflLevel = !D.inflResting || D.inflLevel == null ? D.pavg : D.inflLevel + (1 - Math.exp(-STEP_MS / 2000)) * (D.pavg - D.inflLevel);
      D.inflResting = true;
    } else D.inflResting = false;
    const rise = p - D.lastP;
    D.lastP = p;
    D.trough = Math.min(D.trough + 0.2, p);
    D.arousal = Math.max(0, D.arousal * (D.mode !== 0 || D.motor ? 0.9935 : 0.99) + Math.max(0, rise) * (0.7 + drive * 0.6));
    if (D.mode === 1) {
      const perc = Math.floor(Math.min(255, (D.arousal / Math.max(1, threshold())) * 255));
      D.knob = (perc << 16) | ((255 - perc) << 8);
    }
    knobReport(now);
    calStep(now, p);
    // Detection: a clench well above rest while arousal is high.
    const above = p - D.baseline > (cfg.od_sustained_threshold || 200) * 0.5;
    if (D.detect === 3) {
      D.sustainedMs += 29;
      if (now - D.orgasmAt > 6000) {
        D.detect = 0;
        D.sustainedMs = 0;
      }
    } else if (above && D.arousal >= threshold() * (cfg.od_arousal_gate_percent || 70) / 100) {
      if (D.detect === 0) {
        D.detect = 1;
        emitEvent('edge_start', Math.floor(D.arousal));
        markRow('edge');
      }
      D.sustainedMs += 29;
    } else if (D.detect === 1 || D.detect === 2) {
      D.detect = 0;
      D.sustainedMs = 0;
    }
    if (D.mode === 1) autoStep(now, cfg);
    else if (D.mode === 2) D.motor = 100;
    if (D.recording) {
      const r = D.recording;
      const ev = r.pending.join('|');
      r.pending = [];
      r.rows.push(row(now - r.t0, D.pressure, D.pavg, D.arousal, D.motor, threshold(), D.detect, D.baseline, D.sustainedMs, ev));
    }
    return now;
  }

  function autoStep(now, cfg) {
    if (D.orgasmAt) {
      // The motor runs on for 8 s after the orgasm, then the session ends in manual.
      if (now - D.orgasmAt > 8000) {
        D.motor = 0;
        D.motorF = 0;
        setMode(0);
        setTimeout(() => D.recording && D.recording.auto && recordingStop(), 5000);
      }
      return;
    }
    if (D.ctl === 'cooldown') {
      D.motor = 0;
      D.motorF = 0;
      D.ctlLeft = Math.max(0, D.cooldownUntil - now);
      if (now >= D.cooldownUntil) {
        D.ctl = 'resuming';
        D.holdoffUntil = now + (cfg.arousal_holdoff_ms || 1000);
        D.motorF = cfg.motor_min_speed;
      }
      return;
    }
    const ramp = Math.max(1, cfg.motor_ramp_time_s || 30) * 35;
    D.motorF = Math.min(cfg.motor_max_speed, Math.max(D.motorF, cfg.motor_min_speed) + (cfg.motor_max_speed - cfg.motor_min_speed) / ramp);
    D.motor = Math.floor(D.motorF);
    if (D.ctl === 'resuming' && now >= D.holdoffUntil) D.ctl = 'running';
    if (D.ctl === 'running' && D.arousal >= threshold()) {
      if (D.sessionDenials >= DENIALS_BEFORE_ORGASM) {
        D.orgasmAt = now;
        D.detect = 3;
        D.sustainedMs = 0;
        emitEvent('orgasm_start', Math.floor(D.arousal));
        markRow('orgasm');
        return;
      }
      D.denials++;
      D.sessionDenials++;
      D.ctl = 'cooldown';
      // Cooldowns long enough to see on the chart.
      D.cooldownUntil = now + Math.max(4000, cfg.cooldown_delay_ms || 1000) + randint(0, 3000);
      D.motor = 0;
      D.motorF = 0;
      emitEvent('orgasm_denial', Math.floor(D.arousal), { reason: 'limit' });
      markRow('denial');
      if (D.sessionDenials === 2) {
        // As if the user pressed the knob: a mark in the recording.
        setTimeout(() => {
          markRow('mark1');
          emitEvent('mark', 1, { recording: !!D.recording });
        }, 1500);
      }
    }
  }

  function reading(now) {
    return { readings: {
      pressure: Math.round(D.pressure), pavg: Math.round(D.pavg), motor: D.motor, arousal: Math.floor(D.arousal),
      denials: D.denials, millis: now + 1, runMode: MODES[D.mode], detectState: DETECT[D.detect],
      detectBaseline: D.baseline, detectPeakCount: D.detect === 3 ? 4 : 0, detectSustainedMs: D.sustainedMs,
      detectLastIntervalMs: D.detect === 3 ? 800 : 0, threshold: threshold(), detectMode: D.detect === 3 ? 'R' : 'S', seq: D.seq,
      sampleMs: now, ctl: D.ctl, ctlLeftMs: D.mode === 1 && D.ctl === 'cooldown' ? D.ctlLeft : 0,
      trough: Math.round(D.trough), stopLatched: D.stopLatched,
    } };
  }

  function tick() {
    if (performance.now() < D.downUntil) return;
    const now = step();
    let frame = null;
    for (const c of D.clients) {
      if (!c.readingsMs || now < c.nextDue) continue;
      c.nextDue = now + c.readingsMs - 5;
      if (!frame) frame = reading(now);
      c.deliver(frame);
    }
    if (Math.floor(now / 10000) !== Math.floor((now - 29) / 10000)) broadcastSystem({ wifiStatus: { ssid: D.config.wifi_ssid, ip: '192.0.2.10', rssi: -58, connected: true } });
    // The demo session starts by itself once, a few seconds after the page connects.
    if (!D.autostarted && !window.DEMO_NO_AUTOSTART && D.clients.length && now > AUTOSTART_MS) {
      D.autostarted = true;
      autoStart();
    }
  }

  function autoStart() {
    if (sessionActive() || calMeasuring()) return;
    if (!D.recording) {
      recordingStart();
      D.recording.auto = true;
    }
    setMode(1);
  }

  function saved() {
    broadcastSystem({ configList: Object.assign({}, D.config) });
    emitEvent('config_changed', 0);
  }

  function recordingStart() {
    if (D.recording) return { recording: true, name: D.recording.name };
    if (performance.now() < D.savingUntil) throw new Refused('saving');
    const name = logName(new Date());
    D.recording = { name, t0: millis(), rows: [CSV_HEADER], pending: [] };
    return { recording: true, name };
  }
  function recordingStop() {
    if (!D.recording) return { recording: false };
    const r = D.recording;
    D.recording = null;
    D.logs[r.name] = r.rows.join('');
    D.savingName = r.name;
    return { recording: false, name: r.name, dropped: 0, writerStackFree: 3480 };
  }
  function openName() {
    if (D.recording) return D.recording.name;
    if (performance.now() < D.savingUntil) return D.savingName;
    return null;
  }

  function coerce(key, v) {
    const it = byKey[key];
    if (!it) return undefined;
    if (it.type === 'bool') {
      if (typeof v !== 'boolean') throw new Refused('invalid_argument', { errno: 1 });
      return v;
    }
    if (it.type === 'int' || it.type === 'enum') {
      if (typeof v !== 'number') throw new Refused('invalid_argument', { errno: 1 });
      v = Math.trunc(v);
      let hi = it.max;
      if (key === 'motor_min_speed') hi = D.config.motor_max_speed;
      if (it.min != null && v < it.min) v = it.min;
      if (hi != null && v > hi) v = hi;
      if (it.minNonZero && v > 0 && v < it.minNonZero) v = it.minNonZero;
      return v;
    }
    if (typeof v !== 'string') throw new Refused('invalid_argument', { errno: 1 });
    return v.slice(0, it.maxLen || 255);
  }

  function schemaItems(help) {
    return (help ? schemaHelp : schemaNoHelp).map((it) => {
      const o = Object.assign({}, it);
      if (o.key === 'motor_min_speed') o.max = D.config.motor_max_speed;
      if (o.key === 'od_rhythmic_interval_max_ms') o.min = D.config.od_rhythmic_interval_min_ms;
      return o;
    });
  }

  function pluginSettingsOf(arg) {
    const name = arg && typeof arg === 'object' ? arg.name : undefined;
    if (typeof name !== 'string' || !name || name.length > 32) throw new Refused('invalid_argument', { error: "name must be a plugin's name" });
    const settings = D.pluginSettings[name];
    if (!settings || !D.plugins.some((p) => p.name === name)) throw new Refused('not_found', { name });
    return [name, settings];
  }

  function pluginGuard() {
    if (sessionActive()) throw new Refused('session_active');
  }
  const NAME_RE = /^[A-Za-z0-9_-]{1,32}$/;

  const CMD = {
    info: () => ({ device: 'Edge-o-Matic 3000', serial: 'DEMO0001', hwVersion: '2.4.1', fwVersion: FW, apiLevel: 1, features: FEATURES, readingsMaxHz: 50, maxFrame: 4096, maxDepth: 8 }),
    // The page says that the demo cannot update anything.
    firmwareInfo: () => ({ allowed: false, address: '', state: 'idle' }),
    getState: (arg, c) => ({
      runMode: MODES[D.mode], mode: D.mode, motor: D.motor, motorMax: D.config.motor_max_speed, arousal: Math.floor(D.arousal),
      threshold: inForce(), pressure: Math.round(D.pressure), denials: D.denials, pluginControl: D.mode === 2,
      recording: !!D.recording, recordingDropped: 0, recordingWriterStackMin: 3480, sdCard: true,
      recordingName: D.recording ? D.recording.name : performance.now() < D.savingUntil ? D.savingName : null,
      recordingElapsedMs: D.recording ? millis() - D.recording.t0 : null, timeValid: true, timeSynced: true,
      lock: Object.assign({}, D.lock), detection: { armed: D.config.od_detection_armed !== false, state: DETECT[D.detect] },
      inflation: inflation(),
      knobLight: knobText(),
      calScale: { enabled: !!D.config.cal_enabled, scalePermille: scalePermille(), clench: D.config.cal_clench || 0, ref: D.config.cal_ref_clench || 0, rest: D.config.cal_rest || 0, noise: D.config.cal_noise || 0 },
      wifiOn: true, btOn: false, btRunning: false, freeHeap: 61234, minFreeHeap: 38211, largestFreeBlock: 30708, wifiRssi: -58,
      resetReason: D.boots > 1 ? 'sw' : 'poweron', controlGapMaxMs: D.gapMax, controlGapMaxAt: 0, pluginGapMaxMs: 30, pluginGapMaxAt: 0,
      stacks: { main: 1840, plugin: null, httpd: 1210 }, cores: { main: 1, plugin: 1, httpd: 0 },
      cpu: { core0: 12, core0Max: 20, core1: 34, core1Max: 41, main: 28, mainMax: 33, plugin: 4, pluginMax: 9 }, readingsDropped: 0, readingsSkipped: 0,
      clients: D.clients.length, readingsSubscribers: D.clients.filter((x) => x.readingsMs).length, fwVersion: FW,
      millis: millis(), stopLatched: D.stopLatched,
      // The names of the plugins loaded; no plugin takes the motor in the demo.
      plugins: D.plugins.map((p) => p.name).slice(0, 16), pluginControlBy: null,
    }),
    configList: () => Object.assign({}, D.config, { _filename: '/config.json', $version: 1 }),
    configSchema: (arg) => {
      arg = arg && typeof arg === 'object' ? arg : {};
      const help = arg.help === undefined ? true : arg.help;
      if (typeof help !== 'boolean') throw new Refused('invalid_argument', { errno: 1 });
      const items = schemaItems(help);
      if ('key' in arg) {
        const i = items.findIndex((it) => it.key.toLowerCase() === String(arg.key).toLowerCase());
        if (i < 0) throw new Refused('not_found', { errno: 255 });
        return { total: items.length, offset: i, count: 1, items: [items[i]] };
      }
      const offset = arg.offset || 0;
      if (typeof offset !== 'number' || offset < 0 || offset > items.length) throw new Refused('invalid_argument', { errno: 1 });
      const page = [];
      let size = 0;
      for (const it of items.slice(offset)) {
        const n = JSON.stringify(it).length;
        if (page.length && size + n > 2900) break;
        page.push(it);
        size += n;
      }
      const out = { total: items.length, offset, count: page.length, items: page };
      if (offset + page.length < items.length) out.next = offset + page.length;
      return out;
    },
    configSet: (arg) => {
      if (!arg || typeof arg !== 'object') throw new Refused('invalid_argument', { errno: 1 });
      if ('remote_console_enabled' in arg && arg.remote_console_enabled !== D.config.remote_console_enabled) {
        throw new Refused('local_only', { error: 'remote_console_enabled can only be changed on the device' });
      }
      const next = {};
      for (const k in arg) {
        if (k === 'nonce') continue;
        const v = coerce(k, arg[k]);
        if (v !== undefined) next[k] = v;
      }
      const changed = Object.keys(next).filter((k) => D.config[k] !== next[k]);
      const restart = changed.filter((k) => byKey[k].restart);
      Object.assign(D.config, next);
      if (changed.length) setTimeout(saved, 300);
      return restart.length ? { restartNeeded: true, restartKeys: restart } : {};
    },
    configSave: () => ({ saved: true, path: '/config.json' }),
    setMode: (arg) => {
      const names = { manual: 0, automatic: 1, manual_control: 0, automaitc_control: 1, plugin_control: 2 };
      if (typeof arg !== 'string' || !(arg.toLowerCase() in names)) throw new Refused('invalid_argument', { errno: 1 });
      const m = names[arg.toLowerCase()];
      if (m !== 0) D.stopLatched = false;
      if (m === 1 && !D.recording) {
        // A session started from the page is recorded too, so the demo always has one to show.
        recordingStart();
        D.recording.auto = true;
      }
      setMode(m);
      return { mode: MODES[D.mode] };
    },
    setMotor: (arg) => {
      if (typeof arg !== 'number') throw new Refused('invalid_argument', { errno: 1 });
      const speed = Math.max(0, Math.min(255, Math.trunc(arg)));
      if (speed > 0) D.stopLatched = false;
      const out = {};
      if (D.mode !== 0) {
        setMode(0);
        out.mode = MODES[0];
      }
      D.motor = speed;
      D.orgasmAt = 0;
      out.speed = speed;
      return out;
    },
    stop: (arg) => {
      // user_stop when something ran (doc/WebSocket.md); its source "remote", or the test's.
      if (sessionActive()) setTimeout(() => emitEvent('user_stop', 0, { source: (arg && arg._source) || 'remote' }), 30);
      D.stopLatched = true;
      if (D.mode !== 0) setMode(0);
      D.motor = 0;
      D.motorF = 0;
      D.orgasmAt = 0;
      return { mode: MODES[D.mode], motor: 0, stopLatched: true, millis: millis() };
    },
    streamReadings: (arg, c) => {
      if (arg === false) {
        c.readingsMs = 0;
        return null;
      }
      let hz = 15;
      const out = {};
      if (arg && typeof arg === 'object' && 'hz' in arg) {
        if (typeof arg.hz !== 'number') throw new Refused('invalid_argument', { errno: 1 });
        hz = Math.max(1, Math.min(50, arg.hz));
        out.hz = hz;
      }
      c.readingsMs = Math.round(1000 / hz);
      c.system = true;
      return out;
    },
    streamEvents: (arg, c) => {
      c.events = arg !== false;
      return null;
    },
    resetDenials: () => {
      D.denials = 0;
      return { denials: 0 };
    },
    setLock: (arg) => {
      if (!arg || typeof arg.locked !== 'boolean') throw new Refused('invalid_argument', { errno: 1 });
      D.lock = { locked: arg.locked, reason: arg.locked ? arg.reason || 'Remote lock' : '' };
      emitEvent('lock_changed', arg.locked ? 1 : 0, D.lock);
      return Object.assign({}, D.lock);
    },
    mark: (arg) => {
      let id = 1;
      if (arg && typeof arg === 'object') id = arg.id === undefined ? 1 : arg.id;
      else if (typeof arg === 'number') id = arg;
      if (!Number.isInteger(id) || id < 1 || id > 9) throw new Refused('invalid_argument', { errno: 1 });
      const rec = !!D.recording;
      markRow('mark' + id);
      emitEvent('mark', id, { recording: rec });
      return { id, recording: rec };
    },
    recordingStart: () => recordingStart(),
    recordingStop: () => recordingStop(),
    logList: (arg) => {
      const offset = (arg && arg.offset) || 0;
      const names = Object.keys(D.logs).sort();
      if (D.recording) names.push(D.recording.name);
      const page = names.slice(offset, offset + 60);
      const logs = page.map((n) => {
        const e = { name: n, size: n in D.logs ? D.logs[n].length : D.recording.rows.reduce((a, x) => a + x.length, 0) };
        if (n === openName()) e.recording = true;
        return e;
      });
      const out = { offset, count: logs.length, logs };
      if (offset + page.length < names.length) out.next = offset + page.length;
      return out;
    },
    // Only as the page asks: the bytes in a frame of their own, before the reply.
    logGet: (arg, client) => {
      if (!arg || typeof arg !== 'object') throw new Refused('invalid_argument', { errno: 1 });
      if (sessionActive()) throw new Refused('session_active');
      if (openName()) throw new Refused('recording_active');
      const name = arg.name;
      if (typeof name !== 'string' || !/^[A-Za-z0-9._-]+\.csv$/.test(name)) throw new Refused('invalid_argument', { errno: 1 });
      if (!(name in D.logs)) throw new Refused('not_found', { errno: 255 });
      const data = D.logs[name];
      const offset = arg.offset || 0;
      const length = arg.length;
      if (!Number.isInteger(offset) || offset < 0 || !Number.isInteger(length) || length < 1 || length > 4096) throw new Refused('invalid_argument', { errno: 1, chunk: 4096 });
      if (offset > data.length) throw new Refused('bad_offset', { size: data.length });
      const piece = data.slice(offset, offset + length);
      const next = offset + piece.length;
      client.deliver(Uint8Array.from(piece, (ch) => ch.charCodeAt(0)).buffer);
      return { name, size: data.length, offset, length: piece.length, crc32: crc32(piece), next, eof: next >= data.length, binary: true };
    },
    pluginList: () => ({ plugins: D.plugins, skipped: D.skipped }),
    pluginInstall: (arg) => {
      if (!arg || typeof arg.name !== 'string' || !NAME_RE.test(arg.name)) throw new Refused('invalid_argument', { errno: 1 });
      const name = arg.name;
      if (arg.abort === true) {
        const had = !!D.upload && D.upload.name === name;
        if (had) D.upload = null;
        return { aborted: had };
      }
      pluginGuard();
      if ('size' in arg) {
        if (!Number.isInteger(arg.size) || arg.size <= 0) throw new Refused('invalid_argument', { errno: 1 });
        if (arg.size > PLUGIN_MAX) throw new Refused('too_large', { maxSize: PLUGIN_MAX });
        D.upload = { name, size: arg.size, crc: arg.crc32, data: '' };
        return { chunk: 2048, next: 0, replaces: D.plugins.some((p) => p.name === name) };
      }
      const up = D.upload;
      if (!up || up.name !== name) throw new Refused('no_upload');
      if (arg.offset !== up.data.length) throw new Refused('bad_offset', { next: up.data.length });
      let piece;
      try {
        piece = atob(arg.data || '');
      } catch (e) {
        throw new Refused('invalid_argument', { errno: 1 });
      }
      if (piece.length > 2048 || up.data.length + piece.length > up.size) throw new Refused('invalid_argument', { errno: 1 });
      up.data += piece;
      if (up.data.length < up.size) return { next: up.data.length };
      D.upload = null;
      if (up.crc != null && crc32(up.data) !== up.crc) throw new Refused('crc_mismatch');
      let doc;
      try {
        const bytes = Uint8Array.from(up.data, (ch) => ch.charCodeAt(0));
        doc = JSON.parse(new TextDecoder().decode(bytes));
        if (!doc || typeof doc !== 'object' || Array.isArray(doc)) throw new Error('not an object');
      } catch (e) {
        throw new Refused('invalid_json');
      }
      if (doc.name !== name) throw new Refused('name_mismatch', { pluginName: doc.name });
      const unloaded = D.plugins.some((p) => p.name === name);
      D.removed.delete(name.toLowerCase());
      D.plugins = D.plugins.filter((p) => p.name !== name);
      D.plugins.push({ name, displayName: doc.display_name || name, version: String(doc.version || ''), type: doc.type || 'feature', description: doc.description || '', permissions: doc.permissions || [], warningId: doc.warning_id || '' });
      const version = String(doc.version || '');
      emitEvent('plugin_installed', up.data.length, { plugin: name, version, loaded: true });
      return { next: up.data.length, version, path: '/plugins/' + name + '/plugin.json', replaced: unloaded, restartNeeded: false, installed: true, loaded: true, unloaded };
    },
    pluginRemove: (arg) => {
      if (!arg || typeof arg.name !== 'string' || !NAME_RE.test(arg.name)) throw new Refused('invalid_argument', { errno: 1 });
      pluginGuard();
      const name = arg.name.toLowerCase();
      const loaded = D.plugins.some((p) => p.name.toLowerCase() === name);
      if (!loaded && !D.removed.has(name)) throw new Refused('not_found', { removed: false });
      D.removed.add(name);
      return { name: arg.name, paths: ['/plugins/' + name + '/plugin.off'], removed: true, restartNeeded: loaded };
    },
    clientList: (arg, c) => ({ clients: D.clients.map((x) => {
      const e = { id: x.id, ip: '192.0.2.20', port: 50000 + x.id, connectedMs: Math.round(performance.now() - x.connected), readingsHz: x.readingsMs ? Math.round(10000 / x.readingsMs) / 10 : 0, events: x.events, readingsDropped: 0 };
      if (x === c) e.you = true;
      return e;
    }) }),
    getWiFiStatus: () => ({ ssid: D.config.wifi_ssid, ip: '192.0.2.10', rssi: -58, connected: true }),
    getSDStatus: () => ({ size: 7948, sizeBytes: 7948206080, type: '' }),
    time: () => {
      const t = Math.floor(Date.now() / 1000);
      return { time: t, timeValid: true, synced: true, timeZone: D.config.time_zone, local: new Date(t * 1000).toISOString().slice(0, 19) + '+00:00' };
    },
    setTime: (arg) => {
      const t = Math.floor(Date.now() / 1000);
      if (arg && arg.timeZone) D.config.time_zone = arg.timeZone;
      return { time: t, timeValid: true, synced: true, timeZone: D.config.time_zone, timeSet: false };
    },
    restart: () => {
      if (sessionActive()) throw new Refused('session_active');
      const rec = !!D.recording;
      if (!D.restarting) {
        D.restarting = true;
        setTimeout(() => {
          if (D.recording) recordingStop();
          D.downUntil = performance.now() + 4000;
          for (const c of D.clients.slice()) c.drop();
          setTimeout(boot, 4000);
        }, 500);
      }
      return { restarting: true, recording: rec };
    },
    getDevices: () => ({ devices: [] }),
    pluginConfig: (arg) => {
      const [name, settings] = pluginSettingsOf(arg);
      const p = D.plugins.find((x) => x.name === name);
      return { name, displayName: p ? p.displayName : name, settings: settings.map((x) => Object.assign({}, x)) };
    },
    // As the firmware: every value checked first (all or nothing), the lock lets only enabled
    // true -> false through, a repeated value is no change.
    pluginConfigSet: (arg) => {
      const [name, settings] = pluginSettingsOf(arg);
      const values = arg.values;
      if (!values || typeof values !== 'object' || Array.isArray(values) || !Object.keys(values).length) throw new Refused('invalid_argument', { error: 'values must be an object of settings' });
      const changes = {};
      for (const k in values) {
        const s = settings.find((x) => x.key === k);
        let v = values[k];
        if (!s) throw new Refused('unknown_key', { name, key: k });
        if (s.type === 'bool' && typeof v !== 'boolean') throw new Refused('wrong_type', { name, key: k });
        if (s.type === 'int') {
          if (typeof v !== 'number' || v !== Math.trunc(v)) throw new Refused('wrong_type', { name, key: k });
          const lo = Math.min(s.min == null ? -2147483648 : s.min, s.default, s.value);
          const hi = Math.max(s.max == null ? 2147483647 : s.max, s.default, s.value);
          if (v < lo || v > hi) throw new Refused('out_of_range', { name, key: k, min: lo, max: hi, error: k + ' must be from ' + lo + ' to ' + hi });
        }
        if (s.type === 'string') {
          if (typeof v !== 'string') throw new Refused('wrong_type', { name, key: k });
          if (new TextEncoder().encode(v).length > 128) throw new Refused('too_long', { name, key: k });
        }
        const changed = v !== s.value;
        if (D.lock.locked && changed && !(k === 'enabled' && v === false)) throw new Refused('locked', { name, key: k });
        if (changed) changes[k] = v;
      }
      for (const k in changes) settings.find((x) => x.key === k).value = changes[k];
      return { name, changed: Object.keys(changes).length };
    },
    serialCmd: () => {
      throw new Refused('local_only', { error: 'Remote console is off' });
    },
    calibrate: (arg) => {
      const action = arg && typeof arg === 'object' ? arg.action : undefined;
      const c = D.cal;
      if (action === 'status') return calStatus();
      const limit = action === 'apply' ? arg.limit : undefined;
      const plain = limit !== undefined || (action === 'start' && arg.plain === true);
      if (plain && D.config.cal_enabled) throw new Refused('cal_enabled');
      if (action === 'start') {
        if (!plain && !D.config.cal_enabled) throw new Refused('cal_disabled');
        if (D.mode !== 0) throw new Refused('not_manual');
        if (D.motor > 0) throw new Refused('motor_on');
        if (D.lock.locked) throw new Refused('locked');
        if (D.upload) throw new Refused('installing');
        if (calMeasuring() || c.want) throw new Refused('busy');
      } else if (plain) {
        if (D.lock.locked) throw new Refused('locked');
        if (c.phase !== 'result' || c.scaleRun || c.result.suggested !== limit) throw new Refused('no_result');
      } else if (action === 'apply') {
        if (!D.config.cal_enabled) throw new Refused('cal_disabled');
        if (!c.result || c.result.reject || c.result.applied) throw new Refused('no_result');
      } else if (action === 'setReference') {
        if (!D.config.cal_enabled) throw new Refused('cal_disabled');
        if (!D.config.cal_clench) throw new Refused('no_calibration');
        D.config.cal_ref_clench = D.config.cal_clench;
        setTimeout(saved, 300);
        return calStatus();
      } else if (action !== 'abort') {
        throw new Refused('invalid_argument', { errno: 1 });
      }
      const before = calStatus();
      c.want = plain ? (action === 'start' ? 'startPlain' : 'applyLimit') : action;
      c.pending = true;
      before.pending = true;
      return before;
    },
  };

  function handle(client, text) {
    if (text.length > 4096) {
      client.deliver({ error: 'Frame too large', code: 'frame_too_large' });
      client.drop();
      return;
    }
    let msg;
    try {
      msg = JSON.parse(text);
    } catch (e) {
      client.deliver({ error: 'Parse error', code: 'parse_error' });
      return;
    }
    if (!msg || typeof msg !== 'object' || Array.isArray(msg)) {
      client.deliver({ error: 'Parse error', code: 'parse_error' });
      return;
    }
    const out = {};
    for (const cmd in msg) {
      const arg = msg[cmd];
      const nonce = arg && typeof arg === 'object' ? arg.nonce : undefined;
      let reply;
      try {
        const fn = CMD[cmd];
        if (!fn) throw new Refused('unknown_command', { error: 'NOT IMPLEMENTED' });
        reply = fn(arg, client);
      } catch (e) {
        if (!(e instanceof Refused)) console.error(e);
        reply = e instanceof Refused ? Object.assign({}, e.reply) : { code: 'internal' };
      }
      if (reply === null || reply === undefined) reply = {};
      if (nonce !== undefined) reply.nonce = nonce;
      if (Object.keys(reply).length) out[cmd] = reply;
    }
    if (Object.keys(out).length) client.deliver(out);
  }

  // ---- the stand-in for WebSocket ----
  // A few milliseconds each way, as on a home network; the order of frames is kept.
  const LATENCY_MS = 12;
  class DemoSocket {
    constructor(url) {
      this.url = url;
      this.readyState = 0;
      this.onopen = this.onmessage = this.onclose = this.onerror = null;
      this.readingsMs = 0;
      this.nextDue = 0;
      this.system = false;
      this.events = false;
      this.connected = performance.now();
      this.id = D.nextId++;
      setTimeout(() => {
        if (this.readyState !== 0) return;
        if (performance.now() < D.downUntil) {
          // Restarting: as a refused connection.
          this.readyState = 3;
          if (this.onclose) this.onclose({ code: 1006 });
          return;
        }
        this.readyState = 1;
        D.clients.push(this);
        if (!D.timer) D.timer = setInterval(tick, STEP_MS);
        if (this.onopen) this.onopen({});
      }, 120);
    }
    send(text) {
      if (this.readyState !== 1) throw new Error('not open');
      setTimeout(() => this.readyState === 1 && handle(this, String(text)), LATENCY_MS);
    }
    deliver(obj) {
      const text = obj instanceof ArrayBuffer ? obj : JSON.stringify(obj);
      setTimeout(() => {
        if (this.readyState === 1 && this.onmessage) this.onmessage({ data: text });
      }, LATENCY_MS);
    }
    drop() {
      if (this.readyState === 3) return;
      this.readyState = 3;
      const i = D.clients.indexOf(this);
      if (i >= 0) D.clients.splice(i, 1);
      setTimeout(() => this.onclose && this.onclose({ code: 1006 }), 0);
    }
    close() {
      this.drop();
    }
  }
  // ---- the plugin list on GitHub (plugin_store.js), pretended too: nothing is asked of the network ----
  const DEMO_PLUGINS = [
    ['Bluetooth toys', 'drivers/demo-toy', { name: 'demo-toy', display_name: 'Demo Toy', version: '1.0.0', type: 'ble_driver', description: 'A made-up toy with one motor', author: 'Demo', permissions: ['ble:write'] }, '2.0.2', ''],
    ['Other hardware', 'drivers/demo-lock', { name: 'demo-lock', display_name: 'Demo Lock', version: '0.3.0', type: 'feature', description: 'A made-up lock timer on your Wi-Fi', author: 'Demo', permissions: ['net:http', 'arousal:read', 'motor:write', 'ui:notify'] }, '2.1.0', 'Untested on real hardware.'],
    ['Features', 'features/sensitivity-per-denial', { name: 'sensitivity-per-denial', display_name: 'Sensitivity Per Denial', version: '0.2.0', type: 'feature', description: 'Lowers the limit a little after each denial', author: 'Demo', permissions: ['arousal:read', 'arousal:write', 'ui:notify'] }, '2.1.0', ''],
    ['Features', 'features/demo-new', { name: 'demo-new', display_name: 'Demo of Tomorrow', version: '0.1.0', type: 'feature', description: 'Uses what only newer firmware has', author: 'Demo', permissions: [] }, '9.0.0', ''],
    ['Features', 'features/smart-lock', { name: 'smart-lock', display_name: 'Smart Lock', version: '0.3.0', type: 'feature', description: 'Locks the device buttons during a session', author: 'Demo', permissions: ['ui:lock', 'net:http'] }, '2.1.0', ''],
  ].map(([group, path, doc, firmware, warning]) => {
    doc.warning_id = warning ? crc32(warning).toString(16).padStart(8, '0') : '';
    const text = JSON.stringify(doc);
    return { text, entry: { name: doc.name, title: doc.display_name, version: doc.version, group, description: doc.description, author: doc.author, warning, warning_id: doc.warning_id, firmware, permissions: doc.permissions, size: text.length, crc32: crc32(text), path, memory: { data: 2600 + 9 * text.length, code: 5 * text.length } } };
  });
  window.fetch = async (url) => {
    const file = String(url).split('/').pop();
    if (file === 'index.json') return new Response(JSON.stringify({ format: 1, plugins: DEMO_PLUGINS.map((p) => p.entry) }));
    const p = DEMO_PLUGINS.find((x) => x.entry.name + '.json' === file);
    return new Response(p ? p.text : '', { status: p ? 200 : 404 });
  };

  DemoSocket.CONNECTING = 0;
  DemoSocket.OPEN = 1;
  DemoSocket.CLOSING = 2;
  DemoSocket.CLOSED = 3;
  window.WebSocket = DemoSocket;
  window.DemoSocket = DemoSocket;
})();
