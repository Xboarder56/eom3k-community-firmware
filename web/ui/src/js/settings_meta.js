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
  od_series_min_rise: 'Series Min Rise',
  od_series_max_width_ms: 'Series Max Width',
  od_series_context_gate: 'Series Gate',
  od_clench_arousal_boost: 'Clench Boost',
  od_clench_arousal_boost_amount: 'Boost Amount',
  record_auto_sessions: 'Auto CSV Record',
  record_knob_marks: 'Knob Marks',
  led_brightness: 'LED Brightness',
  screen_dim_seconds: 'Screen Dim Delay',
  screen_timeout_seconds: 'Screen Timeout',
  enable_screensaver: 'Screensaver',
  reverse_menu_scroll: 'Reverse Scroll',
  denial_count_mode: 'Denial Display',
  language_file_name: 'Language',
  wifi_on: 'Enable WiFi',
  wifi_ssid: 'WiFi Network',
  wifi_key: 'WiFi Password',
  hostname: 'Host Name',
  mdns_enabled: 'mDNS',
  websocket_port: 'WebSocket Port',
  bt_on: 'Enable Bluetooth',
  bt_display_name: 'Bluetooth Name',
  force_bt_coex: 'Bluetooth With WiFi',
  phone_link_on: 'Enable Bluetooth Remote',
  phone_link_lease_ms: 'Bluetooth Remote Lease',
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
  od_mode: ['Auto', 'Rhythmic Only', 'Sustained Only', 'Series (exp.)'],
  vibration_mode: ['Global Sync (runs as Depletion)', 'Ramp / Stop', 'Depletion', 'Enhancement', 'Pattern', 'Tide', 'Staircase',
    'Heartbeat', 'Surge'],
  denial_count_mode: ['Decimal', '8-Bit', 'Hex'],
};

// One plain line per setting, for the settings search. The help its "?" opens is the device's own
// help, which says more; the line only where the device's is missing or misleading (PAGE_HELP).
const HINTS = {
  record_knob_marks: 'During a recording, a click of the knob writes a mark instead of opening the menu.',
  classic_serial: 'Sends arousal data over the serial port, for other software. The first column of 0.x, the raw pressure, is not sent.',
  time_zone: 'Time zone of the clock that names recordings (a POSIX TZ string). The Device page sets it from your browser.',
  bt_on: 'Bluetooth, for toys. While WiFi is on, the device turns it off again unless Bluetooth With WiFi (under Advanced) is on too.',
  remote_console_enabled: 'Lets programs on your network run read-only console commands.',
  arousal_drift_follow_s: 'Lets the resting level follow a slow pressure drift, so it is not counted as arousal. 0 is off.',
  motor_max_speed: 'The fastest the motor goes in automatic mode (255 is full speed).',
  sensitivity_threshold: 'The motor stops when arousal reaches this (not in Vibration Mode Enhancement). Lower stops sooner.',
  arousal_holdoff_ms: 'After the motor restarts, wait this long before a stop can happen again.',
  cooldown_delay_ms: 'How long the motor stays off after a stop.',
  cooldown_random_ms: 'Up to this much extra, picked at random, is added to each cooldown.',
  arousal_limit_floor_percent: 'A plugin cannot lower the limit below this share of it. 0 is off.',
  calibrate_limit_percent: 'Calibrate Limit suggests this share of your measured squeeze as the limit.',
  inflation_target_percent: 'The resting pressure you inflate to. The device shows a check when it is within 2 points, an arrow to pump or let out air. 0 is off.',
  cal_enabled: 'Scale the limit by today\'s clench against a reference clench. Calibrate on the Live page or on the device.',
  cal_ref_clench: 'The clench the Arousal Limit was set for. 0: the next calibration becomes it.',
  cal_clench: 'Measured by the last calibration applied.',
  cal_rest: 'Resting pressure at the last calibration.',
  cal_noise: 'Sensor noise at rest at the last calibration.',
  sensor_sensitivity: 'Gain of the pressure sensor. Raise it if squeezes read small.',
  pressure_smoothing: 'Readings averaged together. More is smoother but slower. With averaged values used for arousal, 30 or more hides squeezes: the motor may not stop.',
  arousal_decay_rate: 'How slowly arousal fades between squeezes. Higher fades more slowly.',
  arousal_peak_min_amplitude: 'Smallest pressure rise that adds to arousal. 0: a tenth of the limit.',
  od_detection_armed: 'Report what the detector sees (events for recordings, plugins and apps).',
  od_mode: 'Which rules may report an orgasm: both (Auto), rhythm only, long clench only, or the experimental Series rule alone (its settings are under Series).',
  od_arousal_gate_percent: 'The detector only wakes, and only reports a long clench, while arousal is this share of the Arousal Limit (half of it for a rhythm).',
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
  od_sustained_fallback_ms: 'A clench held this long is reported as an orgasm, if arousal is still at Arousal Gate. At the default gate a steady hold is not.',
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
 * The Settings page follows the device's menus: one section per menu, in the order and with the
 * names of the device's Main Menu, after the Edging Menu (the left button). In a section the
 * menu's own rows come first, in the device's order, then its submenus, folded. A row is a
 * setting's key, or a device row with no setting of its own: {row: the device's name for it,
 * name: what the page calls it (row if left out), text, btn: the button, go: a page to open, or
 * act: 'cal' (Live's Calibrate Limit section), 'ref' (the same, for Set Reference) or 'reset' (the denial count, as on Live)}; the button
 * names where it goes, and text is its tooltip and what the search finds. web: settings
 * the device's menus do not have, after them. Device rows the page has nothing for (Plugin
 * Settings, Accessory Port, Accessories, Check for Updates) are left out. shared: the section's
 * settings are the same ones as elsewhere on the page (the device's Edging Menu repeats rows of
 * Edging Settings), and a change in one place shows in the other.
 * The tests compare this with the device's menus as tools/ui-render draws them.
 */
const TREE = [
  {
    title: 'Edging Menu',
    shared: true,
    rows: ['sensitivity_threshold', 'motor_max_speed', 'cooldown_delay_ms',
      { row: 'Start Recording', name: 'Start/Stop Recording', text: 'On the Recordings page.', btn: 'Recordings', go: 'recordings' },
      { row: 'Arousal Chart', text: 'The chart on the Live page.', btn: 'Live', go: 'live' },
      { row: 'Reset Denial Count', text: 'Sets the count on the device\'s screen to 0, after asking.', btn: 'Reset', act: 'reset' },
      'record_auto_sessions', 'record_knob_marks'],
  },
  {
    title: 'Edging Settings',
    rows: ['sensitivity_threshold', 'motor_max_speed',
      { row: 'Calibrate Limit', text: 'Measures your clench for the Arousal Limit: on the Live page.', btn: 'Live', act: 'cal' },
      'cooldown_delay_ms', 'vibration_mode', 'inflation_target_percent'],
    subs: [
      { title: 'Motor & Cooldown', rows: ['motor_min_speed', 'motor_ramp_time_s', 'cooldown_random_ms', 'arousal_holdoff_ms'] },
      {
        title: 'Arousal Tuning',
        rows: ['arousal_early_stop', 'od_clench_arousal_boost', 'od_clench_arousal_boost_amount', 'arousal_decay_rate', 'arousal_limit_floor_percent'],
        web: ['arousal_decay_mode', 'arousal_peak_min_amplitude', 'arousal_drift_follow_s'],
      },
      {
        title: 'Sensor & Scaling',
        rows: ['cal_enabled', { row: 'Set Reference', text: 'Make today\'s clench your reference: on the Live page.', btn: 'Live', act: 'ref' }, 'sensor_sensitivity'],
        web: ['calibrate_limit_percent', 'cal_ref_clench', 'cal_clench', 'cal_rest', 'cal_noise', 'pressure_smoothing', 'use_average_values', 'update_frequency_hz'],
      },
    ],
  },
  {
    title: 'Orgasm Detection',
    detect: true,
    rows: ['od_detection_armed', 'od_mode', 'od_sustained_threshold', 'od_arousal_gate_percent'],
    subs: [
      { title: 'Rhythm Rule',
        rows: ['od_rhythmic_min_peaks', 'od_peak_min_amplitude', 'od_rhythmic_interval_min_ms', 'od_rhythmic_interval_max_ms',
          'od_rhythmic_interval_variance_ms', 'od_rhythmic_timeout_ms'] },
      { title: 'Long Clench Rule',
        rows: ['od_sustained_fallback_ms', 'od_sustained_dropout_ms'] },
      { title: 'Extras',
        rows: ['od_recovery_ms', 'od_auto_rezero_ms', 'od_relax_gate', 'od_relax_gate_counts', 'od_episode_tracking'],
        web: ['od_auto_rezero_before_orgasm'] },
      { title: 'Series (exp.)',
        rows: ['od_series_min_rise', 'od_series_max_width_ms', 'od_series_context_gate'] },
    ],
  },
  {
    title: 'UI Settings',
    rows: ['language_file_name', 'screen_dim_seconds', 'screen_timeout_seconds', 'led_brightness', 'denial_count_mode', 'enable_screensaver', 'reverse_menu_scroll'],
  },
  {
    title: 'Networking',
    rows: ['bt_on', 'wifi_on', { row: 'Connection Status', text: 'Wi-Fi network and signal: on the Device page.', btn: 'Device', go: 'device' }, 'remote_console_enabled'],
    web: ['wifi_ssid', 'wifi_key', 'hostname', 'mdns_enabled', 'websocket_port', 'time_zone', 'bt_display_name', 'force_bt_coex', 'use_ssl',
      'ssl_cacert_path', 'ssl_prvtkey_path'],
    subs: [{ title: 'Bluetooth Remote', rows: ['phone_link_on'], web: ['phone_link_lease_ms'] }],
  },
  {
    title: 'Update',
    rows: [
      // Not in the Bluetooth build: its Device page has no updates.
      // @ws-begin
      { row: 'Beta Updates', text: 'Also offers versions that are still being tested: on the Device page.', btn: 'Device', go: 'device' },
      // @ws-end
    ],
    web: ['remote_update_url'],
  },
  {
    title: 'System Info',
    rows: [{ row: 'System Info', name: 'Firmware and device', text: 'Version, memory, card and clock: on the Device page.', btn: 'Device', go: 'device' }],
    web: ['store_command_history', 'console_basic_mode', 'classic_serial', 'log_ws_commands'],
  },
];

const LOCAL_HINT = {
  remote_console_enabled: 'Change it on the device: Networking > Remote Console.',
};

// The Live page's quick settings, applied as soon as they change. Steps for the - and + buttons.
// QUICK_SHOWN are in view; the rest of QUICK folds away.
const QUICK_SHOWN = ['sensitivity_threshold', 'motor_max_speed'];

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

// The settings whose "?" shows the line above instead of the device's help: there the device's help
// names the wrong thing (motor_max_speed: "auto-ramp mode"; sensitivity_threshold: "orgasm
// detection"), sends to the manual, or uses other names than this page's choices.
const PAGE_HELP = new Set(['motor_max_speed', 'sensitivity_threshold', 'sensor_sensitivity', 'pressure_smoothing',
  'classic_serial', 'bt_on', 'od_detection_armed', 'od_mode', 'od_clench_arousal_boost', 'od_sustained_dropout_ms']);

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
 * The "?" after a name: a small round button that opens the row's help in a popover (what the
 * setting does, its key, range and default). A click or a tap opens and closes it; a pointer
 * resting on it for 400 ms opens it until the pointer has left both for 150 ms, and a click then
 * keeps it open. A click anywhere else or Escape closes it. It sits under the button, or above it when there is no room:
 * the dock counts, and the popover is under the top bar and the dock in the stack, so STOP is
 * never covered. Not a <button>: the help also opens while the page's controls are off (locked,
 * or not connected), when a button would be off with them. The help's text stays in the row,
 * hidden: the popover shows a copy, and a screen reader reads it as the button's description.
 * Returns [button, hidden help].
 */
let tipShut = null;
function infoBtn(id, name, kids) {
  const src = h('div', { id: id + 'h', hidden: true }, kids);
  const btn = h('span.info-btn', { role: 'button', tabindex: '0', 'aria-label': 'About ' + name, 'aria-expanded': 'false', 'aria-describedby': id + 'h', text: '?' });
  let pop = null;
  let leaving = 0;
  let hover = 0;
  // Opened by a click or a key: stays until a click elsewhere or Escape. Opened by the pointer
  // resting on the "?": goes when it leaves, and a click then keeps it (it does not close it).
  let pinned = false;
  const away = (e) => {
    if (pop && !pop.contains(e.target) && !btn.contains(e.target)) shut();
  };
  const esc = (e) => {
    if (e.key === 'Escape') shut();
  };
  function shut() {
    clearTimeout(leaving);
    clearTimeout(hover);
    if (!pop) return;
    pop.remove();
    pop = null;
    pinned = false;
    tipShut = null;
    btn.setAttribute('aria-expanded', 'false');
    document.removeEventListener('click', away, true);
    document.removeEventListener('input', shut, true);
    document.removeEventListener('keydown', esc, true);
    window.removeEventListener('resize', shut);
    window.removeEventListener('hashchange', shut);
  }
  const later = () => {
    clearTimeout(hover);
    if (!pinned) leaving = setTimeout(shut, 150);
  };
  function show() {
    clearTimeout(leaving);
    clearTimeout(hover);
    if (pop || !btn.offsetWidth) return;
    if (tipShut) tipShut();
    tipShut = shut;
    pop = h('div.tip', { role: 'tooltip' }, Array.from(src.childNodes).map((n) => n.cloneNode(true)));
    pop.addEventListener('mouseenter', () => clearTimeout(leaving));
    pop.addEventListener('mouseleave', later);
    document.body.appendChild(pop);
    const r = btn.getBoundingClientRect();
    const dock = $('.bottom').getBoundingClientRect();
    // The room under the button, down to the dock, and over it, up to the top bar.
    const under = (dock.height ? dock.top : innerHeight) - r.bottom - 12;
    const over = r.top - $('.top').getBoundingClientRect().bottom - 12;
    const below = pop.offsetHeight <= under || over <= under;
    // A long help that fits neither way scrolls in the larger of the two.
    pop.style.maxHeight = Math.max(80, below ? under : over) + 'px';
    pop.style.left = Math.max(8, Math.min(r.left, document.documentElement.clientWidth - pop.offsetWidth - 8)) + scrollX + 'px';
    pop.style.top = (below ? r.bottom + 6 : r.top - 6 - pop.offsetHeight) + scrollY + 'px';
    btn.setAttribute('aria-expanded', 'true');
    document.addEventListener('click', away, true);
    document.addEventListener('input', shut, true);
    document.addEventListener('keydown', esc, true);
    window.addEventListener('resize', shut);
    window.addEventListener('hashchange', shut);
  }
  const flip = (e) => {
    e.preventDefault();
    if (pop && pinned) return shut();
    show();
    pinned = !!pop;
  };
  btn.addEventListener('mouseenter', () => (hover = setTimeout(show, 400)));
  btn.addEventListener('mouseleave', later);
  btn.addEventListener('click', flip);
  btn.addEventListener('keydown', (e) => (e.key === 'Enter' || e.key === ' ') && flip(e));
  return [btn, src];
}

/*
 * The control for one setting. Returns a field: {key, item, el, input, set(v), get(), dirty()}.
 * One row with the name, a "?" and the control. The "?" opens the help (infoBtn): one text (the
 * device's help, or HINTS where PAGE_HELP says so), then the key, the range and the default. A tap
 * on the name goes to its field.
 * The Wi-Fi password (secret) is write-only: its box starts empty and is never filled. An empty box
 * is no change; "No password" next to it is the way to save an empty one (an open network).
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
    input = noWheel(h('input', { type: 'number', inputmode: 'numeric', step: 1, min: it.min, max: it.max, id }));
  } else if (it.secret) {
    input = h('input', { type: 'password', autocomplete: 'new-password', maxlength: it.maxLen, placeholder: 'Hidden: type to replace', id });
  } else {
    input = h('input', { type: 'text', autocomplete: 'off', spellcheck: 'false', maxlength: it.maxLen, id });
  }

  const f = { key, item: it, input, base: undefined };
  // "No password" pressed: the empty box is to be saved.
  let none = null;
  const setNone = (on) => {
    if (!none) return;
    none.setAttribute('aria-pressed', String(on));
    input.placeholder = on ? 'None: open network' : 'Hidden: type to replace';
  };
  const note = it.unit === 'ms' || it.unit === 's' ? h('span.unit.conv') : null;
  const renote = () => note && setText(note, unitNote(it, input ? f.get() : f.base));
  f.get = () => {
    if (it.type === 'bool') return input.checked;
    if (it.type === 'enum') return Number(input.value);
    if (it.type === 'int') return input.value.trim() === '' ? NaN : Number(input.value);
    return input.value;
  };
  // put: shows v without making it the saved value (a copy of this setting elsewhere changed).
  f.put = (v) => {
    f.shown = v; // what the page put there: another value in the box is the user's
    if (ro) setText(ro, valueText(it, v));
    else if (it.secret) {
      input.value = '';
      setNone(false);
    }
    else if (it.type === 'bool') input.checked = !!v;
    else input.value = v == null || Number.isNaN(v) ? '' : String(v);
    renote();
  };
  f.set = (v) => {
    f.base = v;
    f.put(v);
  };
  f.dirty = () => {
    if (!input) return false;
    if (it.secret) return input.value !== '' || none.getAttribute('aria-pressed') === 'true';
    const b = f.base == null && it.type === 'string' ? '' : f.base;
    return f.get() !== b;
  };
  f.valid = () => it.type !== 'int' || Number.isInteger(f.get());

  let ctl = input || ro;
  if (input) {
    input.addEventListener(opts.event || (it.type === 'bool' || it.type === 'enum' ? 'change' : 'input'), () => onChange(f));
    input.addEventListener('input', renote);
  }
  if (input && it.secret) {
    none = h('button.small', { type: 'button', text: 'No password', 'aria-pressed': 'false', onclick: () => {
      const on = none.getAttribute('aria-pressed') !== 'true';
      input.value = '';
      setNone(on);
      onChange(f);
    } });
    input.addEventListener('input', () => setNone(false));
    ctl = [input, none];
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

  // One help text, never two saying the same.
  const text = it.localOnly ? LOCAL_HINT[key] || 'Change it on the device.'
    : (PAGE_HELP.has(key) && HINTS[key]) || it.help || HINTS[key] || '';
  f.keyEl = h('p.key', { text: metaText(it) });
  f.meta = () => setText(f.keyEl, metaText(it));
  const [info, help] = infoBtn(id, name, [text ? h('p', { text }) : null, f.keyEl]);
  const wide = it.type === 'string' && !ro;
  f.el = h('div.field' + (wide ? '.wide' : ''), { 'data-key': key },
    h('div.frow', null,
      h('label.name', { for: input ? id : null }, name,
        it.restart ? h('span.badge', { text: 'restart', title: 'Takes effect after a restart' }) : null,
        it.localOnly ? h('span.badge', { text: 'device only' }) : null,
        MEASURED[key] ? h('span.badge', { text: 'measured' }) : null),
      info,
      h('div.ctl', null, ctl, it.unit ? h('span.unit', { text: it.unit }) : null, note)),
    help);
  return f;
}
