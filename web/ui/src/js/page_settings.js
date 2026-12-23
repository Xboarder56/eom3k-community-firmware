// page_settings.js: every setting, built from configSchema, filled from configList, saved with
// configSet (only the changed ones). The Wi-Fi password is never shown: its box starts empty and is
// sent only if something is typed into it.

// Calibrate Limit is a section of the Live page that folds away: go there, open it, bring it up.
function openCalibration(ref) {
  if (ref && !calib.cal().enabled) {
    toast('Set Reference is for Limit Scaling, which is off.', 'warn');
    return;
  }
  if (calib.el.hidden) {
    toast('This firmware calibrates on the device only: Edging Settings > Calibrate Limit.', 'warn');
    return;
  }
  location.hash = 'live';
  calib.el.open = true;
  setTimeout(() => calib.el.scrollIntoView({ block: 'start' }), 60);
}

const pageSettings = {
  lockable: true,
  id: 'settings',
  title: 'Settings',
  icon: 'settings',
  fields: {},
  build(fs) {
    this.search = h('input.search', { type: 'search', placeholder: 'Find a setting', 'aria-label': 'Find a setting', oninput: () => this.filter() });
    this.body = h('div', null, h('p.muted', { text: 'Waiting for the device...' }));
    // Basic: each menu's own rows. Advanced: its submenus too, and what only this page has.
    // Searching looks in all.
    this.all = !!store_get('settingsAll', false);
    this.levels = [false, true].map((all) => h('button', { type: 'button', text: all ? 'Advanced' : 'Basic', onclick: () => {
      this.all = all;
      store_put('settingsAll', all);
      this.search.value = '';
      this.filter();
    } }));
    add(fs, h('div.row.levels', null, h('div.seg', { role: 'group', 'aria-label': 'How many settings to show' }, this.levels), this.search), this.body);
    store.on('schema', () => this.render());
    store.on('config', (c) => this.fill(c, false));
    store.on('reading', (r) => this.detectNow(r));
    store.on('state', () => onPage('settings') && this.updateBar());
  },
  show() {
    this.updateBar();
  },
  hide() {
    $('#savebar').hidden = true;
    document.body.classList.remove('has-savebar');
  },
  // A device row with no setting of its own: a button to where the page does it, named for where
  // it goes (TREE).
  linkRow(r) {
    const go = r.act === 'cal' || r.act === 'ref' ? () => openCalibration(r.act === 'ref') : r.act === 'reset' ? () => liveCtl.askReset() : () => (location.hash = r.go);
    const name = r.name || r.row;
    return h('div.field.link' + (r.act === 'cal' || r.act === 'ref' ? '.calrow' : ''), { 'data-row': r.row, 'data-find': (r.row + ' ' + name + ' ' + r.text).toLowerCase() },
      h('div.frow', null, h('span.name', { text: name }), h('div.ctl', null, h('button.small', { type: 'button', text: r.btn, title: r.text, onclick: go }))));
  },
  // One part: the rows (keys or links) that exist on this device, or null.
  part(rows, shared, cls) {
    const box = h('div.part' + (cls || ''));
    for (const r of rows) {
      if (typeof r !== 'string') {
        box.appendChild(this.linkRow(r));
        continue;
      }
      if (!store.schema[r]) continue;
      const f = makeField(store.schema[r], (x) => this.changed(x));
      f.el.dataset.find = (r + ' ' + labelOf(r) + ' ' + (HINTS[r] || '')).toLowerCase();
      if (!cls) f.el.dataset.row = labelOf(r);
      if (shared) this.twins.push(f);
      else this.fields[r] = f;
      box.appendChild(f.el);
    }
    return box.children.length ? box : null;
  },
  // Settings only this page has, after the device's rows, under a line that says so.
  webPart(keys) {
    const box = this.part(keys, false, '.webonly');
    return box ? [h('p.webhead', { text: 'Only on this page' }), box] : null;
  },
  render() {
    this.fields = {};
    this.twins = [];
    clear(this.body);
    const tree = TREE.slice();
    const known = new Set();
    for (const s of tree) for (const p of [s].concat(s.subs || [])) for (const r of p.rows.concat(p.web || [])) known.add(r);
    const other = store.schemaOrder.filter((k) => !known.has(k));
    if (other.length) tree.push({ title: 'Other', rows: [], web: other });
    const open = store_get('openGroups', { 'Edging Menu': true, 'Edging Settings': true });
    for (const s of tree) {
      const body = h('div.body');
      if (s.detect) body.appendChild((this.now = h('p.now', { text: '' })));
      add(body, this.part(s.rows, s.shared));
      for (const sub of s.subs || []) {
        const box = this.part(sub.rows);
        const web = this.webPart(sub.web || []);
        if (!box && !web) continue;
        body.appendChild(h('details.sub', null, h('summary', { text: sub.title }), box, web));
      }
      add(body, this.webPart(s.web || []));
      if (!body.querySelector('.field')) continue;
      const det = h('details.group', { open: !!open[s.title] }, h('summary', { text: s.title }), body);
      det.addEventListener('toggle', () => {
        const o = store_get('openGroups', {});
        o[s.title] = det.open;
        store_put('openGroups', o);
      });
      this.body.appendChild(det);
    }
    // A copy whose setting is nowhere else is the setting.
    this.twins = this.twins.filter((t) => {
      if (this.fields[t.key]) return true;
      this.fields[t.key] = t;
      return false;
    });
    if (store.config) this.fill(store.config, true);
    this.filter();
  },
  // The copies of one setting show the same value; only the one in this.fields is saved.
  changed(f) {
    for (const g of this.copies(f.key)) if (g !== f) g.put(f.get());
    this.updateBar();
  },
  copies(key) {
    return [this.fields[key]].concat(this.twins.filter((t) => t.key === key)).filter(Boolean);
  },
  // What the detector sees now, for setting Sustained Threshold: the pressure above rest, and
  // the highest of the last 10 s (squeeze, then read it off).
  detectNow(r) {
    if (!this.now || !onPage('settings') || typeof r.detectBaseline !== 'number') return;
    const above = Math.max(0, r.pressure - r.detectBaseline);
    const t = performance.now();
    this.highs = (this.highs || []).filter((x) => t - x[0] < 10000);
    this.highs.push([t, above]);
    let top = 0;
    for (const x of this.highs) top = Math.max(top, x[1]);
    setText(this.now, 'Now ' + (DETECT_NAMES[r.detectState] || r.detectState || '-').toLowerCase() + ' \u00b7 pressure +' + above + ' \u00b7 highest in 10 s +' + top);
  },
  // all: also over what has been edited (on first render).
  fill(c, all) {
    for (const f of Object.values(this.fields).concat(this.twins || [])) {
      const k = f.key;
      if (!(k in c) && !f.item.secret) continue;
      if (!all && f.dirty()) f.base = c[k];
      else f.set(c[k]);
    }
    this.updateBar();
  },
  filter() {
    const q = this.search.value.trim().toLowerCase();
    const all = this.all || !!q;
    for (let i = 0; i < this.levels.length; i++) this.levels[i].setAttribute('aria-pressed', String(!!i === this.all));
    this.body.classList.toggle('basic', !all);
    for (const det of this.body.querySelectorAll('details.group')) {
      let any = false;
      for (const part of det.querySelectorAll('.part')) {
        let some = false;
        for (const el of part.querySelectorAll('.field')) {
          const hit = !q || el.dataset.find.includes(q);
          el.hidden = !hit;
          some = some || hit;
        }
        part.hidden = !some;
        // The "Only on this page" line goes with its settings.
        const web = part.classList.contains('webonly');
        if (web) part.previousElementSibling.hidden = !some;
        // Basic: a section with none of its own rows (Update) is not shown.
        any = any || (some && (all || (!web && !part.closest('details.sub'))));
      }
      for (const sub of det.querySelectorAll('details.sub')) {
        const some = !!sub.querySelector('.part:not([hidden])');
        sub.hidden = !some;
        if (q && some) sub.open = true;
      }
      det.hidden = !any;
      if (q && any) det.open = true;
    }
  },
  dirty() {
    return Object.values(this.fields).filter((f) => f.dirty());
  },
  updateBar() {
    const d = this.dirty();
    for (const f of Object.values(this.fields)) for (const g of this.copies(f.key)) g.el.classList.toggle('dirty', f.dirty());
    const bar = $('#savebar');
    // Not while the device's buttons are locked: nothing is saved then (ui.js syncFs).
    bar.hidden = !d.length || !onPage('settings') || isLocked();
    document.body.classList.toggle('has-savebar', !bar.hidden);
    if (bar.hidden) return;
    // Built once: this runs at every key typed and every poll, and its buttons keep the focus.
    if (!bar.firstChild) {
      this.saveBtn = h('button.primary', { type: 'button', text: 'Save', onclick: (e) => busy(e.currentTarget, () => this.save(), 'Not saved').then(() => this.updateBar()) });
      add(bar, h('span.grow'), h('button', { type: 'button', text: 'Discard', onclick: () => this.discard() }), this.saveBtn);
    }
    setText(bar.firstChild, d.length + (d.length === 1 ? ' unsaved change' : ' unsaved changes'));
    this.saveBtn.disabled = !conn.open || !!this.saveBtn.dataset.busy;
  },
  discard() {
    for (const f of this.dirty()) for (const g of this.copies(f.key)) g.set(f.base);
    this.updateBar();
  },
  async save() {
    if (isLocked()) throw new Error(LOCKED_TEXT);
    const d = this.dirty();
    const out = {};
    for (const f of d) {
      if (!f.valid()) {
        f.el.scrollIntoView({ block: 'center' });
        f.input.focus();
        throw new Error(labelOf(f.key) + ' needs a whole number.');
      }
      out[f.key] = f.get();
    }
    if (!d.length) return;
    if (out.wifi_on === false && overWifi()) {
      if (!(await confirmDialog('Turn Wi-Fi off?', WIFI_OFF_TEXT, 'Turn off', true))) return;
      if (isLocked()) throw new Error(LOCKED_TEXT);
    }
    const f0 = store.info && store.info.features;
    const tried = f0 && f0.includes('configResult') ? saveTried() : true;
    const r = await conn.request('configSet', out);
    if (r.notSaved) setNotSaved(r.notSaved);
    const ignored = r.ignored || [];
    if (r.restartNeeded) markRestart(r.restartKeys || d.filter((f) => f.item.restart).map((f) => f.key));
    try {
      ingestConfig(await conn.request('configList'));
    } catch (e) {
      toast('Sent, but the settings could not be read back: ' + e.message, 'warn', 10000);
      return;
    }
    // The saved boxes show what the device has now. What it did not take, and what was typed since (in
    // one of them too), stays, unsaved.
    const took = d.filter((f) => !ignored.includes(f.key));
    for (const f of took) if (f.get() === out[f.key]) for (const g of this.copies(f.key)) g.set(store.config[f.key]);
    this.updateBar();
    this.report(took, ignored, out, await (r.notSaved === 'no_sd' || tried), r.address);
    // Some limits depend on other settings (Motor Min Speed and Motor Max Speed): read them again.
    refreshSchemaLimits();
  },
  // What came of a save. told: the device has tried to save (store.notSaved then says how it went). address:
  // of the device's own page, when only that may change the update address.
  report(took, ignored, out, told, address) {
    const names = (keys) => keys.map(labelOf).join(', ');
    const c = store.config;
    // No Bluetooth beside Wi-Fi without force_bt_coex: not a limit of the value.
    const bt = took.length && out.bt_on === true && !c.bt_on;
    const fixed = took.filter((f) => !f.item.secret && f.key in c && c[f.key] !== out[f.key] && !(bt && f.key === 'bt_on'));
    const say = [];
    if (took.length) say.push(!told ? 'In use. The device has not said yet whether it is saved.' : store.notSaved ? 'In use, but not saved: ' + notSavedText() : 'Saved.');
    if (ignored.length) {
      say.push('Not taken: ' + names(ignored) + '. ' + (ignored.some((k) => /ssl/.test(k)) ? 'Use SSL needs its certificate and key files on the SD card.' : address != null ? 'To change the update address here, the proxy between this page and the device must pass on the Host header' + (address && '; or open ' + address) + '.' : 'The device cannot use what was entered.'));
    }
    if (fixed.length) say.push('The device kept its limits for: ' + fixed.map((f) => labelOf(f.key) + ' = ' + valueText(f.item, c[f.key])).join(', ') + '.');
    if (bt) say.push('Bluetooth stays off because Wi-Fi is on. To have both, turn on Bluetooth With WiFi as well (Advanced, Networking).');
    const ok = say.length === 1 && say[0] === 'Saved.';
    toast(say.join(' '), ok ? 'ok' : 'warn', ok ? 0 : 10000);
  },
};

pages.push(pageSettings);
