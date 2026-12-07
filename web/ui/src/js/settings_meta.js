// settings_meta.js: names and groups for the settings configSchema describes, and one control per
// setting. Ranges, types, help, "restart" and "localOnly" come from the device (configSchema);
// only the names people know from the device's menus and the grouping are kept here.

const LABELS = {
  sensitivity_threshold: 'Arousal Limit',
  motor_max_speed: 'Motor Max Speed',
  motor_min_speed: 'Motor Min Speed',
  motor_ramp_time_s: 'Motor Ramp Time',
  cooldown_delay_ms: 'Cooldown Delay',
  cooldown_random_ms: 'Cooldown Jitter',
  arousal_holdoff_ms: 'Arousal Hold-Off',
  arousal_early_stop: 'Early Stop',
  arousal_limit_floor_percent: 'Limit Floor',
  calibrate_limit_percent: 'Calibrate Limit Percent',
  inflation_target_percent: 'Inflation Target',
  cal_enabled: 'Limit Scaling',
  cal_ref_clench: 'Reference Clench',
  cal_clench: 'Calibrated Clench',
  cal_rest: 'Calibrated Rest',
  cal_noise: 'Calibrated Noise',
  vibration_mode: 'Vibration Mode',
  sensor_sensitivity: 'Sensor Sensitivity',
  pressure_smoothing: 'Pressure Smoothing',
  use_average_values: 'Use Average Values',
  update_frequency_hz: 'Update Frequency',
  arousal_decay_rate: 'Arousal Decay Rate',
  arousal_decay_mode: 'Arousal Decay Mode',
  arousal_peak_min_amplitude: 'Arousal Peak Min',
  arousal_drift_follow_s: 'Drift Follow',
  od_detection_armed: 'Detection Armed',
  od_mode: 'Detection Mode',
  od_arousal_gate_percent: 'Arousal Gate',
  od_sustained_threshold: 'Sustained Threshold',
  od_peak_min_amplitude: 'Peak Min Amplitude',
  od_rhythmic_min_peaks: 'Rhythmic Min Peaks',
  od_rhythmic_interval_min_ms: 'Rhythm Interval Min',
  od_rhythmic_interval_max_ms: 'Rhythm Interval Max',
  od_rhythmic_interval_variance_ms: 'Rhythm Variance',
  od_rhythmic_timeout_ms: 'Rhythm Timeout',
  od_relax_gate: 'Relax Gate',
  od_relax_gate_counts: 'Relax Gate Level',
  od_episode_tracking: 'Episode Tracking',
  od_sustained_fallback_ms: 'Sustained Fallback',
  od_sustained_dropout_ms: 'Sustained Dropout',
  od_recovery_ms: 'Recovery Time',
  od_auto_rezero_ms: 'Auto Re-zero',
  od_auto_rezero_before_orgasm: 'Re-zero Before Orgasm',
  od_clench_arousal_boost: 'Clench Arousal Boost',
  od_clench_arousal_boost_amount: 'Boost Amount',
  record_auto_sessions: 'Auto CSV Record',
  record_knob_marks: 'Knob Marks',
  led_brightness: 'LED Brightness',
  screen_dim_seconds: 'Screen Dim Delay',
  screen_timeout_seconds: 'Screen Timeout',
  enable_screensaver: 'Screensaver',
  reverse_menu_scroll: 'Reverse Menu Scroll',
  denial_count_mode: 'Denial Count Display',
  language_file_name: 'Language File',
  wifi_on: 'Enable WiFi',
  wifi_ssid: 'WiFi Network',
  wifi_key: 'WiFi Password',
  hostname: 'Host Name',
  mdns_enabled: 'mDNS',
  websocket_port: 'WebSocket Port',
  bt_on: 'Enable Bluetooth',
  bt_display_name: 'Bluetooth Name',
  force_bt_coex: 'Bluetooth With WiFi',
  use_ssl: 'Use SSL',
  ssl_cacert_path: 'SSL Certificate File',
  ssl_prvtkey_path: 'SSL Key File',
  time_zone: 'Time Zone',
  remote_console_enabled: 'Remote Console',
  store_command_history: 'Store Command History',
  console_basic_mode: 'Console Basic Mode',
  classic_serial: 'Classic Serial Output',
  log_ws_commands: 'Log WebSocket Commands',
  remote_update_url: 'Update Channel URL',
};

const ENUM_LABELS = {
  od_mode: ['Auto', 'Rhythmic Only', 'Sustained Only'],
  vibration_mode: ['Global Sync', 'Ramp / Stop', 'Depletion', 'Enhancement', 'Pattern'],
  denial_count_mode: ['Decimal', '8-Bit', 'Hex'],
};

// One plain line per setting where the device's help starts with jargon. It shows under the
// name; the device's own help opens below it.
const HINTS = {
  record_knob_marks: 'During a recording, a click of the knob writes a mark instead of opening the menu.',
  classic_serial: 'Sends arousal data over the serial port, for older software.',
  time_zone: 'Time zone of the clock that names recordings (a POSIX TZ string).',
  remote_console_enabled: 'Lets programs on your network run read-only console commands.',
  arousal_drift_follow_s: 'Lets the resting level follow a slow pressure drift, so it is not counted as arousal. 0 is off.',
  motor_max_speed: 'The fastest the motor goes in automatic mode (255 is full speed).',
  sensitivity_threshold: 'The motor stops when arousal reaches this. Lower stops sooner.',
  arousal_holdoff_ms: 'After the motor restarts, wait this long before a stop can happen again.',
  cooldown_delay_ms: 'How long the motor stays off after a stop.',
  cooldown_random_ms: 'Up to this much extra, picked at random, is added to each cooldown.',
  arousal_limit_floor_percent: 'A plugin cannot lower the limit below this share of it. 0 is off.',
  calibrate_limit_percent: 'Calibrate Limit suggests this share of your measured squeeze as the limit.',
  inflation_target_percent: 'The resting pressure you inflate to. The device shows a check when it is within 2 points, an arrow to pump or let out air. 0 is off.',
  cal_enabled: 'Scale the limit by today\'s clench against a reference clench. Calibrate on the device.',
  cal_ref_clench: 'The clench the Arousal Limit was set for. 0: the next calibration becomes it.',
  cal_clench: 'Measured by the last calibration applied.',
  cal_rest: 'Resting pressure at the last calibration.',
  cal_noise: 'Sensor noise at rest at the last calibration.',
  sensor_sensitivity: 'Gain of the pressure sensor. Raise it if squeezes read small.',
  pressure_smoothing: 'Readings averaged together. More is smoother but slower.',
  arousal_decay_rate: 'How slowly arousal fades between squeezes. Higher fades more slowly.',
  arousal_peak_min_amplitude: 'Smallest pressure rise that adds to arousal. 0: a tenth of the limit.',
  od_detection_armed: 'Report what the detector sees (events for recordings, plugins and apps).',
  od_mode: 'Which rules may report an orgasm: both, rhythm only, or long clench only.',
  od_arousal_gate_percent: 'The detector only wakes once arousal is this share of the Arousal Limit.',
  od_sustained_threshold: 'How far pressure must rise above rest to count as a clench.',
  od_peak_min_amplitude: 'Smallest contraction (rise and fall) that counts toward a rhythm.',
  od_rhythmic_min_peaks: 'Contractions in a row needed to report an orgasm.',
  od_rhythmic_interval_min_ms: 'Contractions closer together than this do not count.',
  od_rhythmic_interval_max_ms: 'Contractions further apart than this do not count.',
  od_rhythmic_interval_variance_ms: 'How uneven the spacing may be. Lower needs a steadier rhythm.',
  od_rhythmic_timeout_ms: 'No contraction for this long: the rhythm is lost.',
  od_relax_gate: 'A contraction counts only if the pressure came back down since the last one.',
  od_relax_gate_counts: 'How close to rest "back down" is, for Relax Gate.',
  od_episode_tracking: 'Keep following a series of contractions that stay under the clench level.',
  od_sustained_fallback_ms: 'A clench held this long is reported as an orgasm.',
  od_sustained_dropout_ms: 'The clench may let go for up to this long without starting again.',
  od_recovery_ms: 'After a report, pressure must stay near rest this long before the next one.',
  od_auto_rezero_ms: 'Un-stick the detector when your resting pressure has moved. 0 is off.',
  od_auto_rezero_before_orgasm: 'Also re-zero before an orgasm was reported.',
  od_clench_arousal_boost: 'A clench adds arousal, so it brings the stop sooner.',
  od_clench_arousal_boost_amount: 'Arousal added per step while clenching.',
};

// Values the device measures; shown, not edited.
const MEASURED = { cal_clench: 1, cal_rest: 1, cal_noise: 1 };

/*
 * Groups of the Settings page. A group has parts: {title, intro, keys, fold}; a part with fold
 * starts closed. The orgasm-detection parts follow doc/UserGuide.md, "How orgasm detection works".
 */
const GROUPS = [
  {
    title: 'Edging',
    short: 'Edging',
    parts: [
      { keys: ['sensitivity_threshold', 'motor_max_speed', 'motor_min_speed', 'motor_ramp_time_s', 'cooldown_delay_ms',
        'cooldown_random_ms', 'arousal_holdoff_ms', 'arousal_early_stop', 'vibration_mode', 'arousal_limit_floor_percent'] },
    ],
  },
  {
    title: 'Limit calibration',
    short: 'Calibration',
    intro: 'Calibrate Limit (on the device: Edging Settings) measures your squeeze. Plain, it suggests an Arousal Limit. With Limit Scaling on, it keeps your limit and adjusts it to today\'s clench: lower when you clench weaker than your reference, higher when stronger.',
    parts: [{ keys: ['inflation_target_percent', 'calibrate_limit_percent', 'cal_enabled', 'cal_ref_clench', 'cal_clench', 'cal_rest', 'cal_noise'] }],
  },
  {
    title: 'Arousal and sensor',
    short: 'Sensor',
    parts: [{ keys: ['sensor_sensitivity', 'pressure_smoothing', 'use_average_values', 'update_frequency_hz', 'arousal_decay_rate',
      'arousal_decay_mode', 'arousal_peak_min_amplitude', 'arousal_drift_follow_s'] }],
  },
  {
    title: 'Orgasm detection',
    short: 'Detection',
    detect: true,
    intro: 'The detector reports an orgasm, by one of two rules, once a clench has woken it. The motor stops when arousal reaches the Arousal Limit, not on a report; but Clench Arousal Boost (at the end) adds arousal during a clench, which brings that stop sooner, and a plugin can act on a report.',
    parts: [
      { title: '1. A clench wakes it', intro: 'Pressure rises Sustained Threshold above rest, with arousal at the Arousal Gate or higher.',
        keys: ['od_detection_armed', 'od_mode', 'od_sustained_threshold', 'od_arousal_gate_percent'] },
      { title: '2. Rhythm rule', intro: 'Reports after Rhythmic Min Peaks contractions in a row, each Interval Min to Max after the one before, evenly spaced.',
        keys: ['od_rhythmic_min_peaks', 'od_peak_min_amplitude', 'od_rhythmic_interval_min_ms', 'od_rhythmic_interval_max_ms',
          'od_rhythmic_interval_variance_ms', 'od_rhythmic_timeout_ms'] },
      { title: '3. Long-clench rule', intro: 'Reports when one clench lasts Sustained Fallback, not counting gaps shorter than Sustained Dropout.',
        keys: ['od_sustained_fallback_ms', 'od_sustained_dropout_ms'] },
      { title: 'After a report, and extras', fold: true, intro: 'Leave these alone unless the guide sends you here. The first three are off by default and for testing.',
        keys: ['od_relax_gate', 'od_relax_gate_counts', 'od_episode_tracking', 'od_recovery_ms', 'od_auto_rezero_ms',
          'od_auto_rezero_before_orgasm', 'od_clench_arousal_boost', 'od_clench_arousal_boost_amount'] },
    ],
  },
  { title: 'Recording', short: 'Recording', parts: [{ keys: ['record_auto_sessions', 'record_knob_marks'] }] },
  {
    title: 'Display and buttons',
    short: 'Display',
    parts: [{ keys: ['led_brightness', 'screen_dim_seconds', 'screen_timeout_seconds', 'enable_screensaver', 'reverse_menu_scroll',
      'denial_count_mode', 'language_file_name'] }],
  },
  {
    title: 'Network',
    short: 'Network',
    intro: 'Most of these take effect only after a restart. A changed network or host name can move the device to another address: this page may not find it again.',
    parts: [{ keys: ['wifi_on', 'wifi_ssid', 'wifi_key', 'hostname', 'mdns_enabled', 'websocket_port', 'time_zone', 'bt_on',
      'bt_display_name', 'force_bt_coex', 'use_ssl', 'ssl_cacert_path', 'ssl_prvtkey_path', 'remote_console_enabled'] }],
  },
  { title: 'Console and system', short: 'System', parts: [{ keys: ['store_command_history', 'console_basic_mode', 'classic_serial', 'log_ws_commands', 'remote_update_url'] }] },
];

const LOCAL_HINT = {
  remote_console_enabled: 'Change it on the device: Networking > Remote Console.',
};

// The Live page's quick settings, applied as soon as they change. Steps for the - and + buttons.
// The Basic view of the Settings page: the few settings most people ever change. Everything is
// under Advanced (these too, in their groups). Among the quick settings the first two are shown;
// the rest of QUICK folds away.
const BASIC = ['sensitivity_threshold', 'motor_max_speed', 'inflation_target_percent', 'record_auto_sessions', 'record_knob_marks'];

const QUICK = {
  sensitivity_threshold: 10,
  motor_max_speed: 5,
  motor_min_speed: 5,
  motor_ramp_time_s: 5,
  arousal_early_stop: 0,
  od_clench_arousal_boost: 0,
  od_clench_arousal_boost_amount: 1,
  od_detection_armed: 0,
  vibration_mode: 0,
};

function labelOf(key) {
  return LABELS[key] || key.replace(/_/g, ' ').replace(/\b\w/g, (c) => c.toUpperCase());
}

function enumLabel(key, i, raw) {
  const l = ENUM_LABELS[key];
  return l && l[i] ? l[i] : String(raw).replace(/_/g, ' ');
}

function rangeHint(it) {
  if (it.type !== 'int') return '';
  if (it.minNonZero) return '0 (off) or ' + it.minNonZero + (it.max != null ? ' to ' + it.max : ' or more');
  if (it.min != null && it.max != null) return it.min + ' to ' + it.max;
  if (it.min != null) return it.min + ' or more';
  return '';
}

function valueText(it, v) {
  if (it.type === 'bool') return v ? 'On' : 'Off';
  if (it.type === 'enum') return enumLabel(it.key, v, (it.values || [])[v]);
  return v == null ? '' : String(v);
}

// A time in ms or s said in a larger unit, when that reads better ("= 1.3 s", "= 2 min").
function unitNote(it, v) {
  if (!Number.isFinite(v)) return '';
  if (it.unit === 'ms' && v >= 1000) return '= ' + (v % 1000 ? (v / 1000).toFixed(v % 100 ? 2 : 1) : v / 1000) + ' s';
  if (it.unit === 's' && v >= 120) return '= ' + (v % 60 ? (v / 60).toFixed(1) : v / 60) + ' min';
  return '';
}

function metaText(it) {
  const hint = rangeHint(it);
  let def = '';
  if (it.default != null && !it.secret && it.type !== 'string') def = 'default ' + valueText(it, it.default);
  return [it.key, hint, def].filter(Boolean).join(' · ');
}

let fieldSeq = 0;

/*
 * The control for one setting. Returns a field: {key, item, el, input, set(v), get(), dirty()}.
 * One row with the name and the control; under it one plain line (HINTS, or the first sentence of
 * the device's help) that opens the full help, the key, the range and the default.
 * The Wi-Fi password (secret) is write-only: its box starts empty and is never filled.
 * A setting the device takes only from its own menu (localOnly), or one it measures (MEASURED), is
 * shown as text.
 * opts.event: the input event that calls onChange ('input' by default, 'change' to apply at once).
 * opts.step: adds - and + buttons to a number.
 */
function makeField(it, onChange, opts) {
  opts = opts || {};
  const key = it.key;
  const name = labelOf(key);
  const id = 'f' + ++fieldSeq;
  let input = null;
  let ro = null;
  if (it.localOnly || MEASURED[key]) {
    ro = h('span.ro');
  } else if (it.type === 'bool') {
    input = h('input.switch', { type: 'checkbox', role: 'switch', id });
  } else if (it.type === 'enum') {
    input = h('select', { id }, (it.values || []).map((v, i) => h('option', { value: String(i), text: enumLabel(key, i, v) })));
  } else if (it.type === 'int') {
    input = h('input', { type: 'number', inputmode: 'numeric', step: 1, min: it.min, max: it.max, id });
  } else if (it.secret) {
    input = h('input', { type: 'password', autocomplete: 'new-password', maxlength: it.maxLen, placeholder: 'Hidden: type to replace', id });
  } else {
    input = h('input', { type: 'text', autocomplete: 'off', spellcheck: 'false', maxlength: it.maxLen, id });
  }

  const f = { key, item: it, input, base: undefined };
  const note = it.unit === 'ms' || it.unit === 's' ? h('span.unit.conv') : null;
  const renote = () => note && setText(note, unitNote(it, input ? f.get() : f.base));
  f.get = () => {
    if (it.type === 'bool') return input.checked;
    if (it.type === 'enum') return Number(input.value);
    if (it.type === 'int') return input.value.trim() === '' ? NaN : Number(input.value);
    return input.value;
  };
  f.set = (v) => {
    f.base = v;
    if (ro) setText(ro, valueText(it, v));
    else if (it.secret) input.value = '';
    else if (it.type === 'bool') input.checked = !!v;
    else input.value = v == null ? '' : String(v);
    renote();
  };
  f.dirty = () => {
    if (!input) return false;
    if (it.secret) return input.value !== '';
    const b = f.base == null && it.type === 'string' ? '' : f.base;
    return f.get() !== b;
  };
  f.valid = () => it.type !== 'int' || Number.isInteger(f.get());

  let ctl = input || ro;
  if (input) {
    input.addEventListener(opts.event || (it.type === 'bool' || it.type === 'enum' ? 'change' : 'input'), () => onChange(f));
    input.addEventListener('input', renote);
  }
  if (input && it.type === 'int' && opts.step) {
    const bump = (d) => {
      const v = Number.isFinite(f.get()) ? f.get() : f.base || 0;
      let n = v + d;
      if (it.min != null) n = Math.max(it.min, n);
      if (it.max != null) n = Math.min(it.max, n);
      input.value = String(n);
      renote();
      onChange(f);
    };
    ctl = [h('button.small.step', { type: 'button', text: '−', 'aria-label': name + ' down', onclick: () => bump(-opts.step) }), input,
      h('button.small.step', { type: 'button', text: '+', 'aria-label': name + ' up', onclick: () => bump(opts.step) })];
  }

  // The line under the name: ours, or the first sentence of the device's help.
  const full = it.localOnly ? LOCAL_HINT[key] || 'Change it on the device.' : it.help || '';
  let line = HINTS[key];
  if (!line && full) {
    const cut = full.indexOf('. ');
    line = cut > 0 && cut < 100 ? full.slice(0, cut + 1) : full.length <= 100 ? full : full.slice(0, 90) + '...';
  }
  f.keyEl = h('p.key', { text: metaText(it) });
  f.meta = () => setText(f.keyEl, metaText(it));
  const help = h('details.fhelp', null, h('summary', { text: line || key }),
    full && full !== line ? h('p', { text: full }) : null, f.keyEl);
  const wide = it.type === 'string' && !ro;
  f.el = h('div.field' + (wide ? '.wide' : ''), { 'data-key': key },
    h('div.frow', null,
      h('label.name', { for: input ? id : null }, name,
        it.restart ? h('span.badge', { text: 'restart', title: 'Takes effect after a restart' }) : null,
        it.localOnly ? h('span.badge.local', { text: 'device only' }) : null,
        MEASURED[key] ? h('span.badge.local', { text: 'measured' }) : null),
      h('div.ctl', null, ctl, it.unit ? h('span.unit', { text: it.unit }) : null, note)),
    help);
  return f;
}
