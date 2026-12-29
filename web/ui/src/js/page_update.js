// page_update.js: firmware updates, in the Firmware card of the Device page (doc/WebUI.md, "Firmware
// updates"; doc/WebSocket.md, firmwareUpload). Only in the device's page: not offered over Bluetooth.
//
// Check for updates: this browser reads the version at the device's own update address, only when asked
// to; the device then updates itself. Install a file: the page sends the file in pieces, as binary
// messages. Either way the device says how it goes (firmwareInfo), and the page asks it once a second,
// over the restart too, until the new firmware has kept itself or the old one runs on.

// What ends or refuses an update, where ERR_TEXT has no words for it or means something else.
const FW_TEXT = {
  __proto__: null,
  not_firmware: 'This is not a firmware file.',
  wrong_firmware: 'This is not firmware for the Edge-o-Matic 3000. Use the file eom3k-firmware-….bin of a release.',
  wrong_chip: 'This firmware is for another chip.',
  wrong_size: 'The file is not whole. Download it again.',
  too_large: 'This firmware is too large for the device.',
  locked: 'The controls are locked. Unlock them first.',
  busy: 'The device is busy, perhaps with installing a plugin. Try again in a moment.',
  updating: 'Another update is running.',
  not_confirmed: 'This firmware has only just started. Wait half a minute.',
  no_feed: 'The device has no update address (Settings, Update Channel URL).',
  cancelled: 'Cancelled.',
  disconnected: 'The connection was lost.',
  timeout: 'The connection was too slow or was lost.',
  toy_connected: 'A Bluetooth toy would not disconnect. Switch it off, then try again.',
  accessory_no_answer: 'A wired accessory does not answer. If you unplugged it, just try again.',
  accessory_failed: 'A wired accessory could not be stopped. Unplug it, then try again.',
  flash_failed: 'The device could not write the firmware.',
  verify_failed: 'What arrived was damaged or not the right firmware.',
  no_update: 'The device finds nothing newer.',
  feed_failed: 'The device could not reach the update server. Is it on a network with internet?',
  download_failed: 'The download broke off.',
};
const fwText = (code) => FW_TEXT[code] || ERR_TEXT[code] || code;

const fwUpdate = {
  job: null, // { upload, bytes, to, from, at, next, chunk, state }
  build() {
    this.line = h('p.small', { role: 'status', hidden: true });
    this.bar = h('progress', { max: 1, value: 0, hidden: true, 'aria-label': 'Update' });
    // A refusal is said in the box, under the file's name.
    this.drop = dropBox('Firmware file', null, () => {
      const name = (this.file.files[0] || {}).name;
      return busy(this.file, () => this.open().then(() => this.drop.show(), (e) => this.drop.refuse(e.message, name)));
    });
    this.file = this.drop.input;
    this.check = h('button', { type: 'button', text: 'Check for updates', onclick: (e) => busy(e.currentTarget, () => this.look(), 'Check for updates') });
    this.go = h('button.primary', { type: 'button', text: 'Update', hidden: true, onclick: (e) => busy(e.currentTarget, () => this.online(), 'Update') });
    this.pick = h('div', null, h('h3', { text: 'Install a file' }), this.drop.el);
    this.stop = h('button', { type: 'button', text: 'Cancel', hidden: true, onclick: (e) => busy(e.currentTarget, () => this.cancel(), 'Cancel') });
    this.beta = h('input.switch', { type: 'checkbox', role: 'switch', id: 'fw-beta', onchange: () => this.setBeta(this.beta.checked).catch((e) => toastError(e, 'Beta updates')) });
    this.betaRow = h('div.field', { hidden: true }, h('div.frow', null, h('label.name', { for: 'fw-beta', text: 'Beta updates' }), h('div.ctl', null, this.beta)), (this.betaText = h('p.small.muted')));
    this.box = h('div', { id: 'fw-update', hidden: true }, this.line, this.bar, h('div.row', null, this.go, this.check, this.stop), this.betaRow, this.pick);
    store.on('config', () => this.showBeta());
    store.on('schema', () => this.showBeta());
    // Opened from a file it never gets a connection that could say so.
    if (location.protocol === 'file:') this.refuse();
    conn.on('firmwareUpload', (r) => this.answered(r));
    // At every connection, not from info.features: during an update the device answers nothing else, and
    // a page opened in the middle of one shall follow it. Older firmware does not know the command.
    conn.on('open', () => conn.request('firmwareInfo').then((s) => {
      if (s.allowed === false) return this.refuse(s.address);
      this.box.hidden = false;
      if (s.state !== 'idle' && !this.job) this.follow({ from: s.partition, theirs: true });
    }, (e) => {
      if (e.code === 'unknown_command' && !this.job) this.box.hidden = !this.old;
    }));
    return this.box;
  },
  // The device takes updates only from its own page, which it knows by the address the page was opened at (Origin
  // and Host). Behind a proxy that puts its own in Host it cannot tell; the demo or a file is not it.
  refuse(address) {
    this.box.hidden = false;
    clear(this.box, h('p.small', null, address ? ['For updates from this page, the proxy between it and the device must pass on the Host header; or open ', h('a', { href: address, text: address }), ' for the update.']
      : 'This page cannot update a device. For that, open the page at the device\'s own address.'));
  },
  say(text, kind) {
    this.line.className = 'small' + (kind ? ' ' + kind + '-text' : '');
    this.line.hidden = !text;
    setText(this.line, text);
  },
  // What the device's update address offers: the project's final versions ('stable'), its test versions
  // too ('beta'), 'own' (an address the user set), 'off' (none), or '' while that is not known yet.
  // Beta updates is no setting of its own, only which of the project's two addresses is set.
  channel() {
    const own = ((store.schema || {}).remote_update_url || {}).default;
    if (!own || !store.config || store.config.remote_update_url === undefined) return '';
    const url = (store.config.remote_update_url || '').replace(/\/$/, '');
    return !url ? 'off' : url === own ? 'stable' : url === own + '/beta' ? 'beta' : 'own';
  },
  showBeta() {
    const c = this.channel();
    const ours = c === 'stable' || c === 'beta';
    this.betaRow.hidden = !c;
    this.beta.checked = c === 'beta';
    this.beta.disabled = !ours || !!this.job || !!this.setting;
    setText(this.betaText, ours ? 'Also offers versions that are still being tested. They can have faults. When you turn this off, you keep your version until a newer final one is out.'
      : (c === 'off' ? 'Online updates are turned off: there is no update address.' : 'Updates come from an address of your own.') + ' Change it in Settings, Advanced, Update Channel URL.');
    // What was found at another address says nothing about this one.
    if (this.asked !== undefined && this.asked !== store.config.remote_update_url && !this.job) {
      this.asked = undefined;
      this.go.hidden = true;
      this.say('');
    }
  },
  async setBeta(on) {
    this.setting = true;
    this.showBeta();
    try {
      if (isLocked()) throw new Error(LOCKED_TEXT);
      const r = await conn.request('configSet', { remote_update_url: store.schema.remote_update_url.default + (on ? '/beta' : '') });
      if (r.notSaved) setNotSaved(r.notSaved);
      ingestConfig(await conn.request('configList'));
      if ((this.channel() === 'beta') !== on) throw new Error('The device did not take it.');
      toast(r.notSaved ? 'In use, but not saved: ' + notSavedText() : on ? 'Beta updates are on.' : 'Beta updates are off.', r.notSaved ? 'warn' : 'ok');
    } finally {
      this.setting = false;
      this.showBeta(); // what the device has, also after an error
    }
  },
  // The version at the device's update address, read by this browser.
  async look() {
    if (!store.config) await refreshConfig(); // a slow link: asked before the page had read it
    const url = store.config && store.config.remote_update_url;
    if (!url) throw new Error(fwText('no_feed'));
    const stop = new AbortController();
    const late = setTimeout(() => stop.abort(), 15000);
    let v = '';
    try {
      const r = await fetch(url + '/version.txt', { cache: 'no-cache', credentials: 'omit', referrerPolicy: 'no-referrer', signal: stop.signal });
      v = r.ok ? (await r.text()).trim().replace(/^v/, '') : '';
    } catch (e) {
      // No internet here, or an address that other pages may not read.
    } finally {
      clearTimeout(late);
    }
    this.asked = url;
    this.found = VERSION.test(v.replace(/\+.*/, '')) && v.length < 64 ? v : '';
    const newer = !this.found || verCmp(this.found, store.info.fwVersion) > 0;
    this.go.hidden = !newer;
    this.say(!this.found ? 'This browser could not read the update server. The device can still look by itself: tap Update.'
      : newer ? 'Version ' + this.found + ' is available.' : 'Up to date. The newest version is ' + this.found + '.', newer ? '' : 'ok');
  },
  ask(title, ok, rest, old, from) {
    return dialog(title, h('div', null,
      from ? h('p.warn-text', { text: 'It does not come from this project but from ' + from + '. Go on only if you set that address yourself.' }) : null,
      old ? h('p.warn-text', { text: 'This is older than the version that runs, ' + store.info.fwVersion + '.' }) : null,
      old ? h('p.small', { text: 'Fine as the way back. Versions before 2.1.3 cannot be updated from this page, only in the device\'s Update menu. To go back to 2.0 or older, install 2.1.2 first and let it start once.' }) : null,
      h('p', { text: 'It takes about a minute. Do not switch the device off. ' + rest }),
      h('p.small', { text: 'Toys are disconnected: connect them again afterwards. The motor stays off all the while. Your settings and recordings stay.' })),
    [{ label: 'Cancel', value: false }, { label: ok, value: true, kind: old ? 'danger' : 'primary' }]);
  },
  async online() {
    // Every client can change that setting: say so when it is not the project's (its beta channel is).
    const c = this.channel();
    if (await this.ask('Update to ' + (this.found || 'the newest version') + '?', 'Update', 'The device downloads the update by itself.', false, c !== 'stable' && c !== 'beta' && store.config.remote_update_url)) await this.start({ cmd: 'firmwareOnline', to: this.found }, {});
  },
  async open() {
    const f = this.file.files[0];
    this.file.value = '';
    if (!f) return;
    // Nothing larger is firmware: the device's flash has 4 MB.
    const bytes = new Uint8Array(await f.slice(0, 1 << 23).arrayBuffer());
    // The lengths of the image's segments: with the first bytes, all the device needs to know the file.
    const view = new DataView(bytes.buffer);
    const segments = [];
    for (let i = 0, at = 24; i < Math.min(bytes[1], 16) && at + 8 <= bytes.length; i++) {
      segments.push(view.getUint32(at + 4, true));
      at += 8 + segments[i];
    }
    const about = { size: bytes.length, head: b64encode(bytes.subarray(0, 288)), segments };
    const r = await this.send('firmwareUpload', Object.assign({ check: true }, about));
    if (await this.ask('Install ' + r.version + '?', r.compare === 'older' ? 'Install the older version' : 'Install', 'Keep this page open until the device restarts.', r.compare === 'older')) {
      await this.start({ cmd: 'firmwareUpload', to: r.version, bytes, at: 0, next: 0 }, about);
    }
  },
  // A command of the update, with its own words for a refusal.
  send(cmd, arg) {
    return conn.request(cmd, arg).catch((e) => {
      throw FW_TEXT[e.code] && e.code !== 'disconnected' ? new Error(fwText(e.code)) : e;
    });
  },
  async start(job, arg) {
    job.from = (await this.send('firmwareInfo')).partition;
    job.chunk = (await this.send(job.cmd, arg)).chunk;
    this.follow(job);
  },
  async cancel() {
    const r = await this.send(this.job.cmd || 'firmwareOnline', { abort: true });
    if (!r.aborted) toast('Too late to cancel.', 'warn');
  },
  // Until it is over, whatever happens to the connection meanwhile.
  async follow(job) {
    this.job = job;
    store.updating = true;
    this.go.hidden = this.check.hidden = this.pick.hidden = true;
    this.beta.disabled = true;
    let heard = Date.now();
    let end = null;
    while (!end) {
      try {
        const i = await conn.request('firmwareInfo', {}, { timeout: 4000 });
        heard = Date.now();
        end = this.show(job, i);
      } catch (e) {
        this.stop.hidden = true;
        // Firmware before 2.1.3 does not know the command: the way back worked.
        this.old = e.code === 'unknown_command';
        if (this.old) end = ['The device runs a version before 2.1.3 now. To update it again, use its own Update menu.', 'ok'];
        else if (job.restarts || !conn.open) this.say(job.restarts ? 'The device restarts. This page connects again by itself.' : 'Connection lost. Connecting again...');
        if (Date.now() - heard > 120000) end = ['The device has not come back. Look at its screen; if nothing helps, switch it off and on.', 'warn'];
      }
      if (!end) await sleep(1000);
    }
    this.job = null;
    store.updating = false;
    this.check.hidden = this.pick.hidden = !!this.old;
    this.stop.hidden = this.bar.hidden = true;
    this.asked = undefined; // the end stays to be read
    this.showBeta();
    this.say(end[0], end[1]);
  },
  // What the device says; its last word, [text, kind], when it is over.
  show(job, i) {
    if (i.partition !== job.from) {
      if (i.confirmed) return ['Updated: version ' + i.version + ' runs.', 'ok'];
      job.trial = i.version;
      this.say('Version ' + i.version + ' runs. Leave the device on for another half a minute: then it keeps it.');
      this.stop.hidden = this.bar.hidden = true;
      return null;
    }
    if (i.state === 'idle') {
      return [i.result ? 'Not updated. ' + fwText(i.result) + ' Nothing was changed.'
        : (job.trial || job.to || 'The new version') + ' did not start properly or was cut off: the device runs the old version, ' + i.version + '.', 'warn'];
    }
    job.restarts = i.state === 'restarting';
    const size = i.size || 0;
    const part = size ? i.done / size : 0;
    const moves = i.state === 'receiving' || i.state === 'downloading';
    this.bar.hidden = !moves;
    this.bar.value = part;
    this.stop.hidden = !(moves || i.state === 'preparing') || (job.theirs && i.upload);
    this.say(i.state === 'preparing' ? 'Preparing: toys are being disconnected...'
      : moves ? (i.upload ? 'Sending to the device' : size ? 'The device downloads' : 'The device looks for the update') + (size ? ': ' + Math.floor(part * 100) + ' %.' : '...') + ' Do not switch it off.'
        : i.state === 'restarting' ? 'Installed. The device restarts...' : i.state === 'verifying' ? 'Checking what arrived...' : 'Ending...');
    if (job.bytes && i.state === 'receiving') this.pump(job);
    return null;
  },
  // The next pieces: two on the way at a time, so that the device does not wait for this page.
  pump(job) {
    while (conn.open && job.at < job.bytes.length && job.at < job.next + 2 * job.chunk) {
      const data = job.bytes.subarray(job.at, job.at + job.chunk);
      const frame = new Uint8Array(4 + data.length);
      new DataView(frame.buffer).setUint32(0, job.at, true);
      frame.set(data, 4);
      conn.ws.send(frame);
      job.at += data.length;
    }
  },
  // The device's answer to a piece. After an error it has ended the upload; firmwareInfo says why.
  answered(r) {
    const job = this.job;
    if (!job || !job.bytes || r.code || !(r.next > job.next)) return;
    job.next = r.next;
    this.bar.value = r.next / job.bytes.length;
    this.pump(job);
  },
};
