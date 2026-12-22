// store.js: what the page knows about the device, and who to tell when it changes.

const store = {
  subs: {},
  info: null, // info reply
  state: null, // last getState reply
  reading: null, // last readings frame (with .at, the page's clock when it came)
  config: null, // configList without the Wi-Fi password
  schema: null, // configSchema items, by key
  schemaOrder: [],
  notSaved: null, // why the settings in use are not on the card: 'no_sd', 'save_failed'
  updating: false, // a firmware update runs, and this page follows it (page_update.js)
  restartKeys: [], // settings (and plugins) waiting for a restart
  events: [], // last device events, newest first

  on(key, fn) {
    (this.subs[key] = this.subs[key] || []).push(fn);
  },
  emit(key, v) {
    for (const fn of this.subs[key] || []) {
      try {
        fn(v);
      } catch (e) {
        console.error(e);
      }
    }
  },
  set(key, v) {
    this[key] = v;
    this.emit(key, v);
  },
};

const MODE_NAMES = { MANUAL_CONTROL: 'Manual', AUTOMAITC_CONTROL: 'Automatic', PLUGIN_CONTROL: 'Plugin' };
const modeName = (m) => MODE_NAMES[m] || m || '-';
const isManualStopped = (r) => !!r && r.runMode === 'MANUAL_CONTROL' && r.motor === 0;

// ---- are the settings on the card? (info.features configResult; older firmware does not say) ----

const NOT_SAVED = { no_sd: 'there is no SD card', save_failed: 'the SD card could not be written' };
const notSavedText = () => (NOT_SAVED[store.notSaved] || store.notSaved) + '. They are lost at the next restart.';
const saveWaits = [];

function setNotSaved(why) {
  if (why !== store.notSaved) store.set('notSaved', why);
}

// Resolves when the device has tried to save (its config_changed event), or after 5 s: whether it
// said so. The save comes a moment after configSet's reply: ask before sending that.
function saveTried() {
  return new Promise((resolve) => {
    saveWaits.push(resolve);
    setTimeout(() => resolve(false), 5000);
  });
}

// With Wi-Fi off in the settings a page that came over Wi-Fi cannot connect after the restart.
const WIFI_OFF_TEXT = 'After the restart this page cannot connect, until Wi-Fi is turned on again at the device (Networking > Enable WiFi).';
const overWifi = () => /^wss?:/.test(conn.url);

// ---- restart marker ----
// Kept in sessionStorage with the device's start time (page clock minus its millis), so a page
// reload keeps it and a device restart clears it.

const RESTART_STORE = 'eom.restart';

function bootTime(millis) {
  return Date.now() - millis;
}

function restartLoad() {
  try {
    const v = JSON.parse(sessionStorage.getItem(RESTART_STORE) || 'null');
    if (v && Array.isArray(v.keys)) {
      store.restartKeys = v.keys;
      store.restartBoot = v.boot;
    }
  } catch (e) {
    // nothing kept
  }
}

function restartSave() {
  try {
    if (store.restartKeys.length) {
      sessionStorage.setItem(RESTART_STORE, JSON.stringify({ keys: store.restartKeys, boot: store.restartBoot }));
    } else {
      sessionStorage.removeItem(RESTART_STORE);
    }
  } catch (e) {
    // nothing kept
  }
}

function markRestart(keys) {
  const set = new Set(store.restartKeys);
  for (const k of keys && keys.length ? keys : ['?']) set.add(k);
  if (store.state) store.restartBoot = bootTime(store.state.millis);
  store.set('restartKeys', Array.from(set));
  restartSave();
}

// Called with every getState: a device that started since the marker was set has applied it.
function restartCheck(state) {
  if (!store.restartKeys.length) return false;
  if (store.restartBoot == null) {
    store.restartBoot = bootTime(state.millis);
    restartSave();
    return false;
  }
  if (Math.abs(bootTime(state.millis) - store.restartBoot) < 15000) return false;
  store.restartBoot = null;
  store.set('restartKeys', []);
  restartSave();
  return true;
}

// ---- ingest ----

function ingestReading(r) {
  r.at = performance.now();
  store.set('reading', r);
}

function ingestState(s) {
  s.at = Date.now();
  const restarted = store.state && s.millis < store.state.millis;
  store.set('state', s);
  if (restartCheck(s) || restarted) store.emit('deviceRestarted', s);
}

function ingestConfig(c) {
  if (!c || typeof c !== 'object') return;
  const copy = Object.assign({}, c);
  // The message after a save has it, a reply never.
  if (copy.notSaved) setNotSaved(copy.notSaved);
  delete copy.notSaved;
  delete copy.nonce;
  for (const k of SECRET_KEYS) delete copy[k];
  store.set('config', copy);
}

function ingestEvent(e) {
  // The knob light's colour (up to 5 a second in automatic mode): not a device event to list.
  if (e.name === 'knob_light') {
    if (store.state && e.knobLight) store.state.knobLight = e.knobLight;
    store.emit('knobLight', e.knobLight);
    return;
  }
  if (e.name === 'config_changed') {
    setNotSaved(e.notSaved || null);
    for (const done of saveWaits.splice(0)) done(true);
  }
  e.at = Date.now();
  store.events.unshift(e);
  if (store.events.length > 40) store.events.length = 40;
  store.emit('event', e);
}
