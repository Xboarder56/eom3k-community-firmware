// page_settings.js: every setting, built from configSchema, filled from configList, saved with
// configSet (only the changed ones). The Wi-Fi password is never shown: its box starts empty and is
// sent only if something is typed into it.

// Limit Scaling is a section of the Live page that folds away: go there, open it, bring it up.
function openCalibration() {
  if (calib.el.hidden) {
    toast('This firmware has no Limit Scaling from the page: use Calibrate Limit in Edging Settings on the device.', 'warn');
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
    this.index = h('nav.gindex', { 'aria-label': 'Setting groups' });
    this.body = h('div', null, h('p.muted', { text: 'Waiting for the device...' }));
    // Basic: a handful of settings. Advanced: all of them, in groups. Searching looks in all.
    this.all = !!store_get('settingsAll', false);
    this.levels = [false, true].map((all) => h('button', { type: 'button', text: all ? 'Advanced' : 'Basic', onclick: () => {
      this.all = all;
      store_put('settingsAll', all);
      this.search.value = '';
      this.filter();
    } }));
    this.basicBox = h('div.part');
    this.basic = h('div.card', { hidden: true },
      h('p.intro', { text: 'The settings most people change. All of them, with orgasm detection and calibration, are under Advanced.' }),
      this.basicBox,
      h('div.row.calrow', null,
        h('span.grow', null, h('b', { text: 'Limit Scaling' }), h('span.small.muted', { text: ' Adjust your Arousal Limit to today\'s clench: on the Live page, or Calibrate Limit in Edging Settings on the device.' })),
        h('button', { type: 'button', text: 'Open on Live', onclick: openCalibration })),
      h('p.small.muted', { text: 'Recordings start and stop on the Recordings page.' }));
    add(fs, h('div.row.levels', null, h('div.seg', { role: 'group', 'aria-label': 'How many settings to show' }, this.levels), this.search), this.basic, this.index, this.body);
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
  render() {
    this.fields = {};
    this.groups = [];
    clear(this.body);
    clear(this.index);
    const grouped = new Set();
    const groups = GROUPS.map((g) => {
      const parts = g.parts.map((p) => {
        for (const k of p.keys) grouped.add(k);
        return Object.assign({}, p, { keys: p.keys.filter((k) => store.schema[k]) });
      }).filter((p) => p.keys.length);
      return Object.assign({}, g, { parts });
    });
    const other = store.schemaOrder.filter((k) => !grouped.has(k));
    if (other.length) groups.push({ title: 'Other', short: 'Other', parts: [{ keys: other }] });
    const open = store_get('openGroups', { Edging: true });
    for (const g of groups) {
      if (!g.parts.length) continue;
      const body = h('div.body', null, g.intro ? h('p.intro', { text: g.intro }) : null);
      if (g.detect) body.appendChild((this.now = h('p.now', { text: '' })));
      for (const p of g.parts) {
        const box = h('div.part', null, p.intro ? h('p.intro', { text: p.intro }) : null);
        for (const k of p.keys) {
          const f = makeField(store.schema[k], () => this.updateBar());
          this.fields[k] = f;
          box.appendChild(f.el);
        }
        if (p.fold) body.appendChild(h('details.sub', null, h('summary', { text: p.title }), box));
        else add(body, p.title ? h('h3', { text: p.title }) : null, box);
      }
      const det = h('details.group', { open: !!open[g.title] }, h('summary', { text: g.title }), body);
      det.addEventListener('toggle', () => {
        const o = store_get('openGroups', {});
        o[g.title] = det.open;
        store_put('openGroups', o);
        chip.setAttribute('aria-pressed', String(det.open));
      });
      // The index: one tap opens that group alone and brings it to the top.
      const chip = h('button.chip', { type: 'button', text: g.short || g.title, 'aria-pressed': String(det.open), onclick: () => this.jump(det) });
      this.groups.push({ det, chip });
      this.index.appendChild(chip);
      this.body.appendChild(det);
    }
    // Where the Basic settings sit among the others, to put them back there.
    this.basicFields = BASIC.map((k) => this.fields[k]).filter(Boolean);
    for (const f of this.basicFields) {
      f.home = f.el.parentNode;
      f.homeAt = Array.prototype.indexOf.call(f.home.children, f.el);
    }
    this.basicFields.sort((a, b) => a.homeAt - b.homeAt);
    if (store.config) this.fill(store.config, true);
    this.filter();
  },
  // Shows the Basic card or the groups, and moves the Basic settings' rows to where they show.
  layout(all) {
    for (let i = 0; i < this.levels.length; i++) this.levels[i].setAttribute('aria-pressed', String(!!i === this.all));
    const fields = this.basicFields || [];
    this.basic.hidden = all || !fields.length;
    this.body.hidden = !all && fields.length > 0;
    this.index.hidden = this.body.hidden || !!this.search.value.trim();
    for (const f of fields) {
      if (all) f.home.insertBefore(f.el, f.home.children[f.homeAt] || null);
      else this.basicBox.appendChild(f.el);
      if (!all) f.el.hidden = false;
    }
  },
  jump(det) {
    if (this.search.value) {
      this.search.value = '';
      this.filter();
    }
    for (const g of this.groups) g.det.open = g.det === det;
    det.scrollIntoView({ block: 'start' });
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
    setText(this.now, 'Now: ' + (DETECT_NAMES[r.detectState] || r.detectState || '-').toLowerCase() + '. Pressure ' + above + ' above rest; highest in the last 10 s: ' + top + '.');
  },
  // all: also over what has been edited (after a save, or on first render).
  fill(c, all) {
    for (const k in this.fields) {
      const f = this.fields[k];
      if (!(k in c) && !f.item.secret) continue;
      if (!all && f.dirty()) f.base = c[k];
      else f.set(c[k]);
    }
    this.updateBar();
  },
  filter() {
    const q = this.search.value.trim().toLowerCase();
    this.layout(this.all || !!q);
    for (const det of this.body.querySelectorAll('details.group')) {
      let any = false;
      for (const part of det.querySelectorAll('.part')) {
        let some = false;
        for (const el of part.querySelectorAll('.field')) {
          const k = el.dataset.key;
          const hit = !q || k.includes(q) || labelOf(k).toLowerCase().includes(q) || (HINTS[k] || '').toLowerCase().includes(q);
          el.hidden = !hit;
          some = some || hit;
        }
        // A part's heading (or its fold) goes with its settings.
        const fold = part.parentNode.matches('details.sub') ? part.parentNode : null;
        const head = fold || part.previousElementSibling;
        if (fold && q && some) fold.open = true;
        if (head && (fold || head.tagName === 'H3')) head.hidden = !some;
        part.hidden = !some;
        any = any || some;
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
    for (const k in this.fields) this.fields[k].el.classList.toggle('dirty', this.fields[k].dirty());
    const bar = $('#savebar');
    // Not while the device's buttons are locked: nothing is saved then (ui.js syncFs).
    bar.hidden = !d.length || !onPage('settings') || isLocked();
    document.body.classList.toggle('has-savebar', !bar.hidden);
    if (bar.hidden) return;
    clear(bar,
      h('span.grow', { text: d.length + (d.length === 1 ? ' unsaved change' : ' unsaved changes') }),
      h('button', { type: 'button', text: 'Discard', onclick: () => this.discard() }),
      h('button.primary', { type: 'button', text: 'Save', disabled: !conn.open, onclick: (e) => busy(e.currentTarget, () => this.save(), 'Not saved') }));
  },
  discard() {
    for (const f of this.dirty()) f.set(f.base);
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
    const r = await conn.request('configSet', out);
    if (r.restartNeeded) markRestart(r.restartKeys || d.filter((f) => f.item.restart).map((f) => f.key));
    const c = await conn.request('configList');
    ingestConfig(c);
    this.fill(store.config, true);
    const fixed = d.filter((f) => !f.item.secret && f.key in store.config && store.config[f.key] !== out[f.key]);
    if (fixed.length) {
      toast('Saved. The device kept its limits for: ' + fixed.map((f) => labelOf(f.key) + ' = ' + valueText(f.item, store.config[f.key])).join(', '), 'warn', 10000);
    } else {
      toast('Saved.' + (r.restartNeeded ? ' Some changes take effect after a restart.' : ''), 'ok');
    }
    // Some limits depend on other settings (Motor Min Speed and Motor Max Speed): read them again.
    refreshSchemaLimits();
  },
};

pages.push(pageSettings);
