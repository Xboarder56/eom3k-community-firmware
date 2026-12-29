// page_plugins.js: the plugins installed, a fold each with its settings (pluginConfig, pluginConfigSet;
// firmware 2.1.3 and later) and Remove (pluginRemove, which takes effect at the next restart), those
// the start-up guard skipped, and installing a plugin file (pluginInstall, in pieces; firmware
// 2.1.1-dev.17 and later load it at once when they can).

const PLUGIN_NAME = /^[A-Za-z0-9_-]{1,32}$/;
const PLUGIN_MAX = 49152;

const pagePlugins = {
  lockable: true,
  id: 'plugins',
  title: 'Plugins',
  icon: 'plugins',
  build(fs, free) {
    this.list = h('div', null, h('p.muted', { text: '-' }));
    this.skipped = h('div');
    this.drop = dropBox('Plugin file', { accept: '.json,application/json' });
    this.file = this.drop.input;
    this.upCard = h('div.card', { hidden: true });
    this.refresh = h('button.small', { type: 'button', text: 'Refresh', onclick: (e) => busy(e.currentTarget, () => this.load(), 'Plugins').then(() => pluginCfg.sync()) });
    this.note = h('details.fhelp', { hidden: true }, h('summary', { text: 'Plugin settings are saved to the SD card.' }),
      h('p', { text: 'A change takes effect when the plugin next uses the setting.' }),
      h('p', { text: 'Turning off the plugin that has the motor stops the motor, as STOP does; turning off the plugin that locked the controls unlocks them (unless an app or another plugin locked them after it); turning off any other plugin changes nothing else. While the controls are locked a plugin can only be turned off.' }));
    // First on the page, and before its fieldset, which the lock turns off as a whole: under the
    // lock a plugin can still be turned off here (pluginCfg.sync). The lock's hint goes above it.
    fs.before(fs.firstChild, h('div.card', null,
      h('div.row', null, h('h2.grow', { text: 'Installed' }), this.refresh),
      this.list, this.note, this.skipped));
    add(fs,
      // Not in the Bluetooth build (plugin_store.js).
      // @ws-begin
      pluginStore.build(),
      // @ws-end
      h('div.card', null,
        h('h2', { text: 'Install a file' }),
        this.drop.el,
        h('div.row', null, h('button.primary', { type: 'button', text: 'Install', onclick: (e) => busy(e.currentTarget, () => this.install(), 'Install') })),
        h('details.fhelp', null, h('summary', { text: 'A plugin .json file, 48 KB at most.' }),
          h('p', { text: 'Needs manual mode with the motor off. It is put on the SD card and loaded at once if the device can, otherwise at the next restart. The device checks only that it can read the file, not what the plugin does.' }))));
    add(free, this.upCard);
    store.on('state', () => pluginCfg.sync());
    conn.on('state', () => pluginCfg.sync());
  },
  show() {
    if (conn.open) this.load().catch((e) => toastError(e, 'Plugins'));
  },
  async load() {
    const r = await conn.request('pluginList', { details: overWifi() });
    this.plugins = r.plugins || [];
    pluginCfg.render(this.list, this.plugins);
    this.note.hidden = !pluginCfg.forms.some((fm) => fm.has);
    store.emit('plugins');
    const sk = r.skipped || [];
    clear(this.skipped, sk.length ? [
      h('h3', { text: 'Not loaded at this start' }),
      h('ul.small.skips', null, sk.map((s) => h('li', null, s.path + ': ' + (s.reason === 'crash' ? 'the last start crashed while loading it' : s.reason === 'powerOff' ? 'the last two starts were cut off while loading it' : s.reason) +
        (s.turnedOff ? '. Turned off (renamed to .off).' : '. Could not be renamed; skipped at every start.')))),
      h('p.small.muted', { text: 'To have one back, install it again.' })] : null);
    if (this.unsure) this.settle();
  },
  async remove(name) {
    if (!(await confirmDialog('Remove ' + name + '?', 'It runs until the device restarts. Its file is renamed to .off, not deleted, and its settings stay.', 'Remove', true))) return;
    // The lock can have come while the question was open.
    if (isLocked()) throw new Error(LOCKED_TEXT);
    const r = await conn.request('pluginRemove', { name });
    if (r.restartNeeded) markRestart(['plugin:' + name]);
    toast('Removed ' + name + (r.restartNeeded ? '. It runs until the device restarts.' : '.'), 'ok');
    await this.load();
  },

  async install() {
    const file = this.file.files && this.file.files[0];
    if (!file) throw new Error('Choose a plugin file first.');
    let name;
    let bytes;
    try {
      [name, bytes] = await this.read(file);
    } catch (e) {
      // The file is wrong: the box says it and holds it no more.
      this.drop.refuse(e.message, file.name);
      return;
    }
    if (this.loaded(name) && !(await confirmDialog('Replace ' + name + '?', 'The new file replaces the installed one: at once if the device can load it now, otherwise at the next restart.', 'Replace'))) return;
    await this.put(name, bytes);
  },
  // A chosen file's plugin name and bytes, or what is wrong with it.
  async read(file) {
    if (file.size > PLUGIN_MAX) throw new DeviceError('too_large', fmtBytes(file.size) + ', the most is ' + fmtBytes(PLUGIN_MAX));
    if (!file.size) throw new Error('The file is empty.');
    const bytes = new Uint8Array(await file.arrayBuffer());
    let doc;
    try {
      doc = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(bytes));
    } catch (e) {
      // The parser's words help with a slip in a plugin, not with a photo.
      throw /\.json$/i.test(file.name) ? new DeviceError('invalid_json', e.message) : new Error('This is not a plugin file.');
    }
    const name = doc && typeof doc === 'object' && !Array.isArray(doc) ? doc.name : null;
    if (typeof name !== 'string' || !PLUGIN_NAME.test(name)) {
      throw new Error('The file has no valid "name" (1 to 32 letters, digits, - and _).');
    }
    return [name, bytes];
  },
  // The loaded plugin of this name (the card ignores letter case), if there is one; not one that is
  // removed and only runs until the restart: Update all must not bring that back.
  loaded(name) {
    return (this.plugins || []).find((p) => !p.removed && p.name.toLowerCase() === name.toLowerCase());
  },
  // The file to the device, from Install a file or Browse plugins; its progress in card. The last reply.
  async put(name, bytes, card) {
    // The lock can have come while a question was open.
    if (isLocked()) throw new Error(LOCKED_TEXT);
    if (this.uploading) throw new Error('Another plugin is being installed: wait until it is done.');
    const loaded = !!this.loaded(name);
    card = card || this.upCard;
    let r;
    this.uploading = true;
    try {
      r = await uploadPlugin(name, bytes, card);
      // Older firmware has no "loaded": it loads plugins only at a restart.
      if (r.loaded !== true) markRestart(['plugin:' + name]);
    } catch (e) {
      if (e.unsure) {
        this.unsure = { name, before: loaded, card };
        // Not connected: the page reads the list after the reconnect (show).
        if (conn.open) this.load().catch(() => undefined);
      }
      throw e;
    } finally {
      this.uploading = false;
    }
    this.drop.clear();
    await this.load();
    return r;
  },
  // After an install whose end the page did not hear: what the list says about it.
  settle() {
    const { name, before, card } = this.unsure;
    this.unsure = null;
    const on = this.loaded(name);
    clear(card, h('p' + (on && !before ? '.ok-text' : '.warn-text'), { text: !on
      ? name + ' is not loaded. It may be on the card and load at the next restart: install it again to be sure.'
      : before ? name + ' is loaded, but the page cannot tell whether it is the new file or the one from before: install it again to be sure.'
        : 'Installed ' + name + ': it is loaded now.' }));
  },
};

/*
 * The plugins installed: a fold each, its name and version on its row; in it what the plugin says of
 * itself, its settings if it has any (built from pluginConfig when the fold is opened, saved with
 * pluginConfigSet: only what changed; the device takes all or nothing) and Remove. While the
 * controls are locked, the only change the device takes is turning a plugin off (its "enabled"
 * switch), so that switch alone stays usable, and only while it is on.
 */
const pluginCfg = {
  forms: [],
  supported() {
    const f = store.info && store.info.features;
    return !!f && f.indexOf('pluginConfig') >= 0;
  },
  // Called at every read of the list (the page shown, Refresh, a reconnect): the folds stay as they
  // are, open and with what is typed in them; an open one reads its values again.
  render(root, plugins) {
    renew(root, JSON.stringify(plugins.map((p) => p.name)), () => {
      this.forms = plugins.map((p) => this.forms.find((fm) => fm.name === p.name) || this.form(p));
      return plugins.length ? this.forms.map((fm) => fm.el) : h('p.muted', { text: 'No plugins installed.' });
    });
    plugins.forEach((p, i) => {
      const fm = this.forms[i];
      fm.title = p.displayName || p.name;
      fm.has = this.supported() && !!p.hasSettings;
      setText(fm.head, fm.title);
      setText(fm.ver, [p.version, p.removed && 'removed, runs until the restart'].filter(Boolean).join(' \u00b7 '));
      setText(fm.desc, p.description);
      fm.desc.hidden = !p.description;
      fm.save.hidden = fm.reload.hidden = !fm.has;
      if (!fm.has) {
        fm.fields = [];
        renew(fm.set, '', () => null);
      } else if (fm.el.open) this.load(fm).catch((e) => toastError(e, fm.title));
      else fm.loaded = false;
    });
    this.sync();
  },
  form(p) {
    const fm = { name: p.name, fields: [], loaded: false };
    fm.set = h('div');
    fm.save = h('button.primary', { type: 'button', text: 'Save', disabled: true, onclick: (e) => busy(e.currentTarget, () => this.save(fm), fm.title).then(() => this.sync()) });
    fm.reload = h('button', { type: 'button', text: 'Reload', title: 'Reads the values again; unsaved changes are dropped', onclick: (e) => busy(e.currentTarget, () => this.load(fm, true), fm.title).then(() => this.sync()) });
    // Removing works over Wi-Fi only.
    fm.rm = overWifi() ? h('button.danger', { type: 'button', text: 'Remove', onclick: (e) => busy(e.currentTarget, () => pagePlugins.remove(p.name), 'Remove').then(() => this.sync()) }) : null;
    fm.head = h('span');
    fm.ver = h('span.pv');
    fm.desc = h('p.small.muted');
    fm.el = h('details.group.pcfg', { 'data-plugin': p.name }, h('summary', null, fm.head, ' ', fm.ver),
      h('div.body', null, fm.desc, fm.set, h('div.row.pcfg-actions', null, fm.save, fm.reload, fm.rm)));
    fm.el.addEventListener('toggle', () => {
      if (fm.el.open && fm.has && !fm.loaded && conn.open) this.load(fm).catch((e) => toastError(e, fm.title));
    });
    return fm;
  },
  // The plugin's settings and their values. What is typed and not saved stays, unless drop.
  async load(fm, drop) {
    const list = (await conn.request('pluginConfig', { name: fm.name })).settings || [];
    fm.loaded = true;
    // The same settings as before (the plugin is not another version): the same boxes.
    renew(fm.set, JSON.stringify(list.map((s) => Object.assign({}, s, { value: 0 }))), () => {
      fm.fields = list.map((s) => this.field(s));
      return fm.fields.length ? fm.fields.map((f) => f.el) : h('p.muted', { text: 'This plugin has no settings the page can show.' });
    });
    list.forEach((s, i) => fm.fields[i].fill(s.value, drop));
    this.sync();
  },
  // One setting: a switch, a number field with the device's range, or a text box.
  field(s) {
    const id = 'pc' + ++fieldSeq;
    let input;
    if (s.type === 'bool') input = h('input.switch', { type: 'checkbox', role: 'switch', id, checked: !!s.value });
    else if (s.type === 'int') input = noWheel(h('input', { type: 'number', inputmode: 'numeric', step: 1, min: s.min, max: s.max, id, value: String(s.value) }));
    else input = h('input', { type: 'text', autocomplete: 'off', spellcheck: 'false', maxlength: s.maxLength, id, value: s.value == null ? '' : String(s.value) });
    const f = { key: s.key, item: s, input, base: s.value };
    f.get = () => (s.type === 'bool' ? input.checked : s.type === 'int' ? (input.value.trim() === '' ? NaN : Number(input.value)) : input.value);
    f.dirty = () => f.get() !== f.base;
    // The device's value: into the box too, unless something unsaved is in it.
    f.fill = (v, drop) => {
      const keep = !drop && f.dirty();
      f.base = v;
      if (keep) return;
      if (s.type === 'bool') input.checked = !!v;
      else if (f.dirty()) input.value = v == null ? '' : String(v);
    };
    f.valid = () => s.type !== 'int' || (Number.isInteger(f.get()) && (s.min == null || f.get() >= s.min) && (s.max == null || f.get() <= s.max));
    const range = s.type === 'int' && (s.min != null || s.max != null) ? (s.min != null ? s.min : '') + ' to ' + (s.max != null ? s.max : '') : '';
    const meta = [s.key, range, 'default ' + (s.type === 'bool' ? (s.default ? 'on' : 'off') : s.default === '' ? '(empty)' : s.default)].filter(Boolean).join(' · ');
    // The "?" opens what the plugin says about the setting, its key, range and default.
    const [info, help] = infoBtn(id, s.label || s.key, [s.description ? h('p', { text: s.description }) : null, h('p.key', { text: meta })]);
    f.el = h('div.field' + (s.type === 'string' ? '.wide' : ''), { 'data-key': s.key },
      h('div.frow', null, h('label.name', { for: id, text: s.label || s.key }), info, h('div.ctl', null, input)), help);
    input.addEventListener(s.type === 'bool' ? 'change' : 'input', () => this.sync());
    return f;
  },
  // What may be used now: nothing while disconnected; under the lock only an "enabled" switch
  // that is on (saved on), and Save once it is turned off.
  sync() {
    const locked = isLocked();
    pagePlugins.refresh.disabled = !conn.open || locked;
    for (const fm of this.forms) {
      if (fm.rm) fm.rm.disabled = !conn.open || locked;
      for (const f of fm.fields) {
        const offOnly = f.key === 'enabled' && f.item.type === 'bool' && f.base === true;
        f.input.disabled = !conn.open || (locked && !offOnly);
        f.el.classList.toggle('dirty', f.dirty());
      }
      const dirty = fm.fields.filter((f) => f.dirty());
      const ok = dirty.length && dirty.every((f) => f.valid()) &&
        (!locked || dirty.every((f) => f.key === 'enabled' && f.get() === false));
      fm.save.disabled = !conn.open || !ok;
      fm.reload.disabled = !conn.open;
    }
  },
  async save(fm) {
    const values = {};
    for (const f of fm.fields) if (f.dirty()) values[f.key] = f.get();
    if (!Object.keys(values).length) return;
    const bad = fm.fields.find((f) => f.dirty() && !f.valid());
    if (bad) throw new Error((bad.item.label || bad.key) + ': a whole number from ' + bad.item.min + ' to ' + bad.item.max + '.');
    try {
      const r = await conn.request('pluginConfigSet', { name: fm.name, values });
      toast(fm.title + ': ' + (r.changed ? 'saved.' : 'nothing changed.'), 'ok');
    } catch (e) {
      // The setting the device refused, if it says which.
      const key = e.reply && e.reply.key;
      const f = key && fm.fields.find((x) => x.key === key);
      if (f) f.input.focus();
      throw e;
    }
    await this.load(fm);
  },
};

// What happens next, from the last piece's reply (doc/WebSocket.md, pluginInstall).
function installNote(r) {
  if (r.loaded === true) return r.unloaded ? 'It replaced the running one and runs now.' : 'It runs now.';
  const why = {
    low_memory: 'the device is short of memory now',
    in_use: 'the running one is in use (an accessory connected, or the controls locked)',
    load_failed: 'the device could not load it (its log says why); the plugin that was running stays',
    session_active: 'a session started',
    busy: 'the device was busy',
    pending: 'the load was still running; the device shows how it ended',
  }[r.loadError];
  return 'It is loaded at the next restart' + (why ? ' (' + why + ').' : '.');
}

/*
 * pluginInstall: begin {name, size, crc32}, then the file in pieces of the size the device gives
 * (2048 bytes, base64), one at a time. A bad_offset goes on from the offset the device expects.
 * Anything else that fails ends the upload (and tells the device, if it still has it open). With no
 * answer to the last piece the plugin may be installed: the error then has "unsure".
 */
async function uploadPlugin(name, bytes, card) {
  const bar = h('progress', { max: bytes.length, value: 0 });
  const line = h('p.small');
  let cancelled = false;
  card.hidden = false;
  clear(card, h('h2', { text: 'Installing ' + name }), bar, line, h('button', { type: 'button', text: 'Cancel', onclick: () => {
    cancelled = true;
  } }));
  // Below the lists: brought into view.
  card.scrollIntoView({ block: 'center' });
  const crc = crc32(bytes);
  let begun = false;
  let last = false; // the last piece is sent, its answer not here
  try {
    const b = await conn.request('pluginInstall', { name, size: bytes.length, crc32: crc });
    begun = true;
    const chunk = Math.min(b.chunk || 2048, 2048);
    let offset = b.next || 0;
    let bad = 0;
    while (offset < bytes.length) {
      if (cancelled) throw new DeviceError('cancelled');
      const piece = bytes.subarray(offset, offset + chunk);
      let r;
      try {
        // The reply to the last piece comes once the device has tried to load the plugin: up to
        // about 25 s if its main task is held up.
        last = offset + piece.length >= bytes.length;
        r = await conn.request('pluginInstall', { name, offset, data: b64encode(piece) }, { timeout: last ? 30000 : 10000 });
      } catch (e) {
        if (e.code === 'bad_offset' && e.reply && typeof e.reply.next === 'number' && ++bad < 5) {
          offset = e.reply.next;
          continue;
        }
        throw e;
      }
      offset = r.next;
      bar.value = offset;
      setText(line, fmtBytes(offset) + ' of ' + fmtBytes(bytes.length));
      if (r.installed) {
        begun = false;
        clear(card, h('p.ok-text', { text: 'Installed ' + name + (r.version ? ' ' + r.version : '') + ' at ' + (r.path || '') + (r.replaced ? ' (replaced the old one)' : '') + '. ' + installNote(r) }));
        return r;
      }
    }
    throw new DeviceError('failed', 'the device did not confirm the install');
  } catch (e) {
    if (last && (e.code === 'disconnected' || e.code === 'no_answer')) {
      const why = 'Not confirmed: ' + (e.code === 'no_answer' ? 'no answer' : 'the connection was lost') + ' while the device was loading ' + name + '.';
      clear(card, h('p.warn-text', { text: why + ' It may be installed: the page looks once it is connected again.' }));
      throw Object.assign(new Error(why), { unsure: true });
    }
    if (begun && conn.open) conn.request('pluginInstall', { name, abort: true }).catch(() => undefined);
    clear(card, h('p.danger-text', { text: (e.code === 'cancelled' ? 'Cancelled. ' : 'Not installed: ' + e.message + ' ') + 'The plugin that was installed before (if any) is still in place.' }));
    throw e.code === 'cancelled' ? new Error('Install cancelled.') : e;
  }
}

pages.push(pagePlugins);
