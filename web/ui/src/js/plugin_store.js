// plugin_store.js: "Browse plugins" on the Plugins page: the plugins of the project's plugin repository
// (doc/WebUI.md, "Browse plugins"). Only in the device's page: the Bluetooth build reaches no network.
//
// This browser reads the list and the file from GitHub Pages (release downloads cannot be read from
// another site's page), only when asked to, and then sends the file to the device exactly as Install a
// file does (pagePlugins.put). The device itself does not go online.
//
// What comes back is not trusted: it is shown as text only, the list is refused as a whole unless every
// entry has the form below, every address is made here from the name and the folder, and what the plugin
// may do is read from the file that is installed, not from the list, as the device reads it (onceEach).

const STORE_URL = 'https://xboarder56.github.io/eom3k-community-plugins/';
const STORE_SOURCE = 'https://github.com/Xboarder56/eom3k-community-plugins/tree/main/';
const STORE_TEXTS = ['name', 'title', 'version', 'group', 'description', 'author', 'warning', 'warning_id', 'firmware', 'path'];
const VERSION = /^\d+\.\d+\.\d+(-[\w.-]+)?$/;

// What a plugin takes of the device's memory, if its list says so (a list need not): ordinary memory, the
// kind Free heap counts, and its code, in memory of its own. null without a figure that can be one.
function storeMemory(p) {
  const { data, code } = p.memory || {};
  return data > 0 && data < 1e6 && code >= 0 && code < 1e6 ? { data: fmtBytes(data), code: code ? fmtBytes(code) : '' } : null;
}

// By permission, or by its group. In a colour: what reaches further than the device's own job.
const PERM_TEXT = {
  __proto__: null,
  'motor:write': 'Runs the motor',
  'motor:read': 'Reads the motor speed',
  'arousal:write': 'Changes the arousal limit during a session',
  'arousal:read': 'Reads pressure and arousal',
  'ui:lock': 'Locks the device\'s buttons, its STOP button too',
  'ui:led': 'Sets the knob\'s light',
  'ui:notify': 'Shows messages on the device',
  'syscfg:write': 'Changes the device\'s settings',
  'syscfg:read': 'Reads the device\'s settings',
  net: 'Uses your network and the internet',
  ble: 'Talks to its Bluetooth toy',
};

function permItems(perms) {
  const said = new Set();
  for (const p of Array.isArray(perms) ? perms : []) {
    const [group, what] = String(p).split(':');
    // "ui:*" is all of them.
    const all = what === '*' ? Object.keys(PERM_TEXT).filter((k) => k.startsWith(group + ':')) : [];
    for (const k of all.length ? all : [p]) said.add(PERM_TEXT[k] || PERM_TEXT[group] || p);
  }
  return Array.from(said, (t) => h('li' + (/network|Changes the device/.test(t) ? '.warn-text' : ''), { text: t }));
}

// As SemVer: 2.1.0-rc.9 < 2.1.0-rc.10 < 2.1.0 < 2.1.1; what follows a "+" does not count.
const verKey = (v) => v.replace(/^v|\+.*/g, '').replace(/^[^-]+$/, '$&~');
const verCmp = (a, b) => verKey(a).localeCompare(verKey(b), 'en', { numeric: true });

// One file of the list's site, as bytes; none if it is longer than max, where reading stops.
async function storeGet(file, max) {
  const stop = new AbortController();
  const late = setTimeout(() => stop.abort(), 20000);
  const parts = [];
  let n = 0;
  let status = 0;
  try {
    const r = await fetch(STORE_URL + file, { cache: 'no-cache', credentials: 'omit', redirect: 'error', referrerPolicy: 'no-referrer', signal: stop.signal });
    status = r.status;
    if (!r.ok) throw 0;
    const from = r.body.getReader();
    for (let p; n <= max && !(p = await from.read()).done; n += p.value.length) parts.push(p.value);
  } catch (e) {
    throw new Error(status > 299 ? 'GitHub answered with an error (' + status + '). Try again later.'
      : 'GitHub could not be reached: this needs the internet on the computer or phone you use now. A plugin file you have can still be installed.');
  } finally {
    clearTimeout(late);
    stop.abort();
  }
  return new Uint8Array(n > max ? 0 : await new Blob(parts).arrayBuffer());
}

function parseJson(bytes) {
  try {
    return JSON.parse(new TextDecoder().decode(bytes)) || {};
  } catch (e) {
    return {};
  }
}

/*
 * Of two equal members JSON.parse takes the last and the device the first, and the device ignores letter
 * case at the top level and ends a name at a NUL: a file could show other permissions here than it gets
 * there. So every top-level member must be there once, with a name of small letters and "_", as in every
 * file of the list: as many members in the text (a ":" each) as JSON.parse has kept of those.
 */
function onceEach(text, doc) {
  let depth = 0;
  let n = 0;
  for (const [t] of text.matchAll(/"(?:[^"\\]|\\.)*"|[{}[\]:]/g)) {
    if (t === ':') n += depth === 1;
    else if (t === '{' || t === '[') depth++;
    else if (t === '}' || t === ']') depth--;
  }
  return n === Object.keys(doc).filter((k) => /^[a-z_]+$/.test(k)).length;
}

const pluginStore = {
  items: null,
  build() {
    this.list = h('div');
    this.all = h('button.small', { type: 'button', text: 'Update all', onclick: (e) => busy(e.currentTarget, () => this.updateAll(), 'Update all') });
    this.btn = h('button.small', { type: 'button', text: 'Show', onclick: (e) => busy(e.currentTarget, () => this.load(), 'Browse plugins') });
    // Said until the list is there: what the first tap does.
    this.intro = h('p.small.muted', { text: 'Your browser gets the list from GitHub, only when you ask for it here. The device does not go online.' });
    store.on('plugins', () => this.render());
    return h('div.card', { id: 'store' },
      h('div.row', null, h('h2.grow', { text: 'Browse plugins' }), this.btn),
      this.intro, this.list);
  },
  async load() {
    const l = parseJson(await storeGet('index.json', 65536));
    if (l.format > 1) throw new Error('The list is for newer firmware: update the device first.');
    if (l.format !== 1 || !Array.isArray(l.plugins) || l.plugins.length > 100 || !l.plugins.every((p) => p &&
      STORE_TEXTS.every((k) => typeof p[k] === 'string' && p[k].length <= 300) && PLUGIN_NAME.test(p.name) &&
      VERSION.test(p.version) && VERSION.test(p.firmware) && /^(drivers|features)\/[\w-]+$/.test(p.path) && p.size > 0 && p.size <= PLUGIN_MAX)) {
      throw new Error('What came back is not the plugin list. On a guest network, log in to it first; otherwise try again later.');
    }
    this.items = l.plugins;
    this.btn.textContent = 'Refresh';
    this.render();
  },
  // Against what is loaded and the firmware that runs: again at every read of the plugins. A row each:
  // the name, the version (from the installed one, if it is another) and the memory, the description
  // (cut after two lines; the dialog has it whole), and what can be done. Those with an update come
  // first, in a group of their own; the others under their group's name, in the list's order.
  render() {
    if (!this.items) return;
    const fw = (store.info && store.info.fwVersion) || '';
    const groups = new Map([['Updates', []]]);
    const sized = this.items.some(storeMemory);
    this.updates = [];
    for (const p of this.items) {
      const have = pagePlugins.loaded(p.name);
      const step = have && have.version ? verCmp(p.version, have.version) : -1;
      const word = !have ? 'Install' : step > 0 ? 'Update' : step ? 'Replace' : 'Reinstall';
      // A test version of the firmware a plugin needs may have it: allowed, and said (open).
      const early = verCmp(p.firmware, fw) > 0;
      const old = early && p.firmware !== fw.replace(/^v|[-+].*/g, '');
      const up = step > 0 && !old;
      if (up) this.updates.push([p, have, early]);
      const mem = storeMemory(p);
      const g = up ? 'Updates' : p.group;
      groups.set(g, (groups.get(g) || []).concat(h('li', { 'data-name': p.name },
        h('div.pt', null, h('span.pn', { text: p.title }), h('span.px', null,
          h('span.pv', { text: !have ? p.version : step ? (have.version || 'installed') + ' \u2192 ' + p.version : p.version + ' installed' }),
          mem ? h('span.pm', { text: mem.data, title: 'Memory it takes while installed' }) : null)),
        h('div.pd', { text: p.description, title: p.description }),
        old ? h('div.pa.warn-text', { text: 'Needs\u00a0firmware ' + p.firmware, title: 'This device has ' + (fw || 'an unknown one') })
          : h('button.small' + (up ? '.primary' : have ? '.word' : ''), { type: 'button', text: word, 'aria-label': word + ' ' + p.title,
            onclick: (e) => busy(e.currentTarget, () => this.open(p, have, word, step, early), p.title) }))));
    }
    clear(this.list);
    this.intro.hidden = true;
    for (const [g, rows] of groups) {
      if (!rows.length) continue;
      // The columns' names once, over the first group (a wide screen has columns).
      add(this.list, h('div.ph', null, h('h3', { text: g }),
        this.list.firstChild ? null : [h('span.pv', { text: 'Version' }), sized ? h('span.pm', { text: 'Memory' }) : null],
        g === 'Updates' && this.updates.length > 1 ? this.all : null), h('ul.pl', null, rows));
    }
  },
  // A plugin's file, checked against its entry: [its bytes, what is in it].
  async file(p) {
    if (store.reading && !isManualStopped(store.reading)) throw new DeviceError('session_active');
    const bytes = await storeGet(p.name + '.json', p.size);
    const doc = bytes.length === p.size && crc32(bytes) === p.crc32 ? parseJson(bytes) : {};
    if (doc.name !== p.name || doc.version !== p.version || doc.warning_id !== p.warning_id || !onceEach(new TextDecoder().decode(bytes), doc)) {
      throw Object.assign(new Error('The file on GitHub is broken or not the one in the list: nothing was installed. If the list has just changed, tap Refresh or try again in ten minutes.'), { file: true });
    }
    return [bytes, doc];
  },
  // The file first; then what to know before it goes to the device.
  async open(p, have, word, step, early) {
    const [bytes, doc] = await this.file(p);
    const can = permItems(doc.permissions);
    const mem = storeMemory(p);
    const free = store.state && store.state.freeHeap;
    if (await dialog(p.title + ' ' + p.version, h('div', null,
      p.warning ? h('p.warn-text', { text: p.warning }) : null,
      early ? h('p.warn-text', { text: 'It needs firmware ' + p.firmware + '. This test version may lack something it uses.' }) : null,
      h('p', { text: p.description }),
      have ? h('p', { text: 'Replaces the installed ' + p.name + (have.version ? ' ' + have.version : '') + ', wherever it came from' + (step < 0 && have.version ? ', with an older version' : '') + '. Its settings stay.' }) : null,
      h('p', { text: can.length ? 'What it may do:' : 'It asks for no permissions.' }), h('ul.small.skips', null, can),
      mem ? h('p.small', { text: 'While installed it takes about ' + mem.data + ' of memory' + (mem.code ? ', and ' + mem.code + ' of the space kept for plugin code' : '') + '. ' + (free && !have ? 'Free now: ' + fmtBytes(free) + '. ' : '') + 'Loading it takes more for a moment.' }) : null,
      h('p.small', { text: 'By ' + (p.author || 'an unknown author') + ', ' + fmtBytes(p.size) + '. Try it with nothing attached first. ' }, h('a', { href: STORE_SOURCE + p.path, target: '_blank', rel: 'noopener noreferrer', text: 'Its page on GitHub' }))),
    [{ label: 'Cancel', value: false }, { label: word, value: true, kind: 'primary' }])) await pagePlugins.put(p.name, bytes);
  },
  // Why an update is not made without its own dialog: something in it is new to the user. '' if nothing.
  asks(p, have, early, perms) {
    const had = have.permissions || [];
    const more = (Array.isArray(perms) ? perms : []).filter((x) => !had.includes(x) && !had.includes(String(x).split(':')[0] + ':*'));
    return more.length ? 'asks for more than before (' + more.join(', ') + ')'
      : p.warning_id !== (have.warningId || '') ? 'has a new warning' : early ? 'is for newer firmware' : '';
  },
  // One after the other, each as if tapped, but without a question: so only those that ask nothing new.
  async updateAll() {
    const todo = this.updates.map(([p, have, early]) => ({ p, have, early, why: this.asks(p, have, early, p.permissions) }));
    const name = (u) => u.p.title + ' ' + (u.have.version || '') + ' \u2192 ' + u.p.version;
    const go = todo.filter((u) => !u.why);
    if (!(await dialog('Update all', h('ul.small.skips', null, todo.map((u) => h('li' + (u.why ? '.warn-text' : ''), { text: name(u) + (u.why ? ': ' + u.why + '. Update it by itself.' : '') }))),
      [{ label: 'Cancel', value: false }].concat(go.length ? { label: 'Update ' + go.length, value: true, kind: 'primary' } : [])))) return;
    const lines = h('ul.small.skips');
    const card = h('div');
    const head = h('h2');
    pagePlugins.upCard.hidden = false;
    clear(pagePlugins.upCard, head, lines, card);
    let done = 0;
    let stop = false;
    for (const u of go) {
      setText(head, 'Updating ' + (go.indexOf(u) + 1) + ' of ' + go.length);
      const li = h('li', { text: name(u) });
      lines.appendChild(li);
      let end = 'not tried';
      if (!stop) {
        try {
          const [bytes, doc] = await this.file(u.p);
          end = this.asks(u.p, u.have, u.early, doc.permissions);
          if (!end) {
            end = (await pagePlugins.put(u.p.name, bytes, card)).loaded ? 'updated' : 'updated, runs after the restart';
            done++;
          }
        } catch (e) {
          end = e.message;
          // A file that is not right is that plugin's affair; anything else is everybody's.
          stop = !e.file;
        }
      }
      li.textContent += ': ' + end;
    }
    setText(head, 'Updated ' + done + ' of ' + go.length + (stop ? ', then stopped' : ''));
    if (!pagePlugins.unsure) clear(card);
  },
};
