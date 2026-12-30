// ble_ui.js: what the Bluetooth build (build_page.py --pages) changes in the page: the connection
// (BleConn instead of the WebSocket), the start screen with pairing, the Device page's Bluetooth Remote
// card, and the few things that work over Wi-Fi only. The other files are shared with the
// firmware's page unchanged; this one adjusts them from outside, once they are defined (it comes
// right before app.js):
//   renderConn, renderBanners   wrapped: the start screen; the banner texts for Bluetooth
//   ERR_TEXT                    the Bluetooth error codes
//   calib.poll                  waits while the link is busy
//   pageRecordings.renderList   no Chart and Download buttons, a note instead
//   pagePlugins.build           no Install card, a note instead (and no Remove: pluginCfg.form)
//   pageDevice.build            the Bluetooth Remote card
// It also tells the device what this phone or computer is, for its Paired Devices menu.
// And at the top: the project site's bar on the start screen, else the page's own line (bleTop).

const BLE_TEXT = {
  chooser: 'The browser could not open its list of Bluetooth devices',
  version: 'This EOM speaks a newer Bluetooth Remote than this page. Reload the page (it may be an old copy), or update the page.',
  refused: 'Not allowed. The EOM did not allow this phone (BACK was pressed, or the knob was not clicked in time). To try again: on the EOM open Networking > Bluetooth Remote > Pair a Device; on this phone forget "Edge-o-Matic 3000" in the Bluetooth settings; then Connect.',
  knobTimeout: 'The EOM did not allow this phone in time. Open Pair a Device on the EOM again, then Connect.',
  pairFailed: 'Pairing did not work. On the EOM open Networking > Bluetooth Remote > Pair a Device, then Connect again. If it still fails: forget "Edge-o-Matic 3000" in this phone\'s Bluetooth settings, and if this phone was paired before, Forget it on the EOM too (Networking > Bluetooth Remote > Devices).',
  connectFailed: 'Could not connect. Check that the EOM is on and near, with Bluetooth and Bluetooth Remote on (Networking > Bluetooth Remote). A new phone or computer needs Pair a Device on the EOM first.',
  lease: 'Keep this page in front while this phone sets the motor speed by hand: when the page is in the background or the screen is off, the EOM stops the motor within a few seconds. Automatic mode and plugins carry on.',
  wifiOnly: 'over Wi-Fi only: open the page the EOM serves on your network for this.',
};

// @pages-begin
const conn = new BleConn();
// @pages-end

Object.assign(ERR_TEXT, {
  not_over_ble: 'Not available over Bluetooth: use the page the EOM serves over Wi-Fi.',
  ble_busy: 'The EOM was busy: try again.',
  ble_frame_error: 'A Bluetooth message arrived incomplete: try again.',
  reply_too_large: 'The reply was too large for Bluetooth.',
  stopped: 'Not done: STOP came first.',
});

// Limit Scaling's status, polled every 250 ms while measuring: over Bluetooth one message at a
// time, so a poll waits while anything else is waiting to be sent or answered, and for a second
// after the device said it was busy; the others go first.
const bleCalibPoll = calib.poll;
calib.poll = function () {
  if (conn.open && conn.busy() && this.watching()) {
    clearTimeout(this.timer);
    this.timer = setTimeout(() => this.poll(), 250);
    return Promise.resolve();
  }
  return bleCalibPoll.call(this);
};


// ---- the top: the site's bar on the start screen, the page's own top line with a device ----

// Set by build_page.py --pages: --test and --version.
const BLE_TEST = document.documentElement.dataset.channel === 'test';
const BLE_VERSION = document.documentElement.dataset.version || '';

const bleTop = {
  built: false,
  build() {
    this.built = true;
    setText($('.brand .b-long'), 'Edge-o-Matic Bluetooth Remote' + (BLE_TEST ? ', test version' : ''));
    setText($('.brand .b-short'), BLE_TEST ? 'Remote, test' : 'Bluetooth Remote');
    siteBar.setTheme = (t) => setTheme(t, true);
  },
  // The bar (web/site) leads away from this page, so it is there only while there is no device: with one
  // connected, or a lost link being taken up again, a slip of the finger would leave the page, STOP and
  // all, and an automatic session goes on without it. A copy opened from anywhere but the project's site
  // has no bar: it keeps its own top line.
  render(start) {
    if (!this.built) this.build();
    const bar = start && siteBar.site !== null;
    siteBar.show(bar);
    $('header.top').hidden = bar;
  },
};

// ---- the start screen: no Bluetooth, Connect, pairing ----

function bleUnsupported() {
  if (!window.isSecureContext) return 'This page must be opened over https to use Bluetooth.';
  if (navigator.bluetooth) return '';
  const ios = /iPhone|iPad|iPod/.test(navigator.userAgent) || (/Macintosh/.test(navigator.userAgent) && navigator.maxTouchPoints > 1);
  return ios
    ? 'iPhone and iPad: no browser there can use Bluetooth from a web page, so Bluetooth Remote does not work on them yet. Use Chrome on an Android phone, or Chrome or Edge on a computer. Over Wi-Fi, the page the EOM serves works in any browser.'
    : 'This browser cannot use Bluetooth from a web page. Use Chrome on an Android phone, or Chrome or Edge on a computer. Over Wi-Fi, the page the EOM serves works in any browser.';
}

const bleStart = {
  el: null,
  left: false, // Disconnect was pressed: the start screen until there is a link again
  build() {
    this.msg = h('div.ble-msg', { role: 'status', 'aria-live': 'polite' });
    this.btn = h('button.primary.ble-connect', { type: 'button', text: 'Connect', onclick: () => this.connect() });
    this.forgetBtn = h('button.small', { type: 'button', text: 'Forget this EOM', onclick: (e) => busy(e.currentTarget, bleForget, 'Forget') });
    this.steps = h('ol.ble-steps', null,
      h('li', null, 'On the EOM: ', h('b', { text: 'Networking > Bluetooth Remote > Pair a Device' }), '.'),
      h('li', null, 'Here: ', h('b', { text: 'Connect' }), ', pick ', h('b', { text: 'Edge-o-Matic 3000' }), ', and accept the request to pair.'),
      h('li', null, 'On the EOM: ', h('b', { text: 'click the knob' }), ' to allow this phone or computer.'));
    const unsup = bleUnsupported();
    this.el = h('section.ble-start', { id: 'ble-start', 'aria-label': 'Bluetooth Remote' },
      h('div.card', null,
        h('h1', { text: 'Bluetooth Remote' }),
        h('p', null, 'Control your Edge-o-Matic 3000 (EOM) from a phone or computer, without Wi-Fi. ', h('b', { text: BLE_TEST ? 'A test version, for firmware release candidates.' : 'Experimental.' })),
        unsup ? h('p.ble-msg.warn', { text: unsup }) : null,
        h('h2', { text: 'You need' }),
        h('ul.ble-need', null,
          h('li', { text: 'On the EOM: firmware 2.1.3 or later, with Bluetooth and Bluetooth Remote on (Networking > Bluetooth Remote).' }),
          h('li' + (unsup ? '.no' : '.yes'), { text: unsup ? 'A browser that can use Bluetooth: this one cannot.' : 'A browser that can use Bluetooth: this one can.' })),
        unsup ? null : [
          this.msg,
          h('div.row', null, this.btn, this.forgetBtn),
          h('h2', { text: 'The first time' }),
          this.steps,
          h('p.small.muted', { text: 'After that, Connect is all it takes.' }),
        ],
        h('p.small.muted', { text: BLE_TEXT.lease }),
        h('p.small.muted', { text: 'Downloading recordings and installing or removing plugins work ' + BLE_TEXT.wifiOnly }),
        BLE_VERSION ? h('p.small.muted', { text: 'This page belongs to firmware ' + BLE_VERSION + '.' }) : null,
        siteBar.site === null ? null : h('p.small.muted', null, 'Also on this site: ',
          h('a', { href: siteBar.site + '/replay/', text: 'the replay' }), ', to try other settings on a CSV recording.')));
    document.body.insertBefore(this.el, $('#main'));
    conn.on('link', () => this.render());
    conn.on('open', () => {
      this.left = false;
      this.render();
    });
    if (!unsup && navigator.bluetooth.getAvailability) {
      navigator.bluetooth.getAvailability().then((ok) => {
        this.noRadio = !ok;
        this.render();
      }, () => undefined);
    }
  },
  connect() {
    // Straight from the click: the browser opens its chooser only from one.
    this.empty = false;
    conn.choose().then((ok) => {
      this.empty = !ok;
      this.render();
    });
  },
  // Disconnect (the Device page).
  leave() {
    this.left = true;
    conn.pause();
  },
  shown() {
    return !bleAvailable() || conn.state === 'idle' || ((this.left || !everConnected) && conn.state !== 'open');
  },
  render() {
    if (!this.el) this.build();
    const on = this.shown();
    bleTop.render(on);
    this.el.hidden = !on;
    document.body.classList.toggle('ble-off', on);
    if (!on || !this.msg) return;
    const ph = conn.link.phase;
    const name = conn.url || 'the EOM';
    let text = '';
    let warn = false;
    if (this.noRadio) {
      text = 'Bluetooth is off on this phone or computer: turn it on, then Connect.';
      warn = true;
    } else if (ph === 'connecting') text = 'Connecting to ' + name + '...';
    else if (ph === 'pairing') text = 'Pairing. If you are asked to pair, accept. The EOM must show Pair a Device.';
    else if (ph === 'knob') text = 'Click the knob on the EOM to allow this phone or computer.';
    else if (ph === 'refused' || ph === 'error') {
      text = conn.link.text;
      warn = true;
    } else if (ph === 'forgotten') text = 'Forgotten on this phone. To take this phone off the EOM\'s list too: Networking > Bluetooth Remote > Devices > Forget.';
    else if (ph === 'lost') text = 'Connecting again to ' + name + '...';
    else if (ph === 'notFound') {
      text = 'Could not reach ' + name + ': it may be off, out of range, or with Bluetooth off. Connect to try again.';
      warn = true;
    } else if (ph === 'otherTab') {
      text = 'This page is connected in another tab. Close that tab, then Connect here.';
      warn = true;
    } else if (this.empty) {
      // The browser's list was closed without a choice, or had nothing in it.
      text = 'No device chosen. If the list was empty: the EOM needs firmware 2.1.3 or later with Bluetooth and Bluetooth Remote on, and must be near.';
      warn = true;
    }
    setText(this.msg, text);
    this.msg.hidden = !text;
    this.msg.classList.toggle('warn', warn);
    const busyNow = conn.state === 'connecting';
    this.btn.disabled = busyNow;
    setText(this.btn, busyNow ? 'Connecting...' : 'Connect');
    this.forgetBtn.hidden = !conn.kept;
    this.el.classList.toggle('ble-waiting', ph === 'knob' || ph === 'pairing');
  },
};

async function bleForget() {
  const ok = await confirmDialog('Forget this EOM?',
    'This browser forgets the EOM: Connect then asks to choose it again. To take this phone off the EOM\'s list too: Networking > Bluetooth Remote > Devices > Forget, and forget the EOM in this phone\'s Bluetooth settings.',
    'Forget', true);
  if (ok) await conn.forget();
}

const bleRenderConn = renderConn;
renderConn = function () {
  bleRenderConn();
  bleStart.render();
  // On the start screen the connection pill has nothing to add.
  if (bleStart.shown()) $('#conn-pill').hidden = true;
};

const bleRenderBanners = renderBanners;
renderBanners = function () {
  bleRenderBanners();
  for (const b of $('#banners').children) {
    const t = b.firstChild;
    if (b.classList.contains('danger') && t) {
      setText(t, 'Bluetooth link lost, connecting again. If this phone was setting the motor speed, the EOM has stopped the motor; anything else carries on as it was. Use the STOP button on the EOM if you need to stop it.');
    } else if (t && /another tab/.test(t.textContent)) {
      setText(t, 'This page is open in another tab too. Only one tab can use the Bluetooth link: close the others.');
    }
  }
};

// ---- what works over Wi-Fi only ----

const bleRenderList = pageRecordings.renderList;
pageRecordings.renderList = function () {
  bleRenderList.call(this);
  for (const b of this.list.querySelectorAll('li button')) b.remove();
  if (this.logs && this.logs.length) this.list.appendChild(h('p.small.muted.ble-note', { text: 'Charts and downloads of recordings work ' + BLE_TEXT.wifiOnly }));
};

const blePluginsBuild = pagePlugins.build;
pagePlugins.build = function (fs, free) {
  blePluginsBuild.call(this, fs, free);
  const card = this.file.closest('.card');
  clear(card, h('h2', { text: 'Install or remove a plugin' }), h('p.small.muted', { text: 'Installing and removing plugins work ' + BLE_TEXT.wifiOnly + ' Plugin settings work here.' }));
};

// ---- the Device page: Bluetooth Remote ----

const blePhoneCard = {
  build(root) {
    this.facts = h('dl.facts');
    this.card = h('div.card', { id: 'phone-link' },
      h('h2', { text: 'Bluetooth Remote' }),
      this.facts,
      h('p.small.muted', { text: BLE_TEXT.lease }),
      h('div.row', null,
        h('button.small', { type: 'button', text: 'Disconnect', onclick: () => bleStart.leave() }),
        h('button.small.danger', { type: 'button', text: 'Forget this EOM', onclick: (e) => busy(e.currentTarget, bleForget, 'Forget') })));
    root.insertBefore(this.card, root.firstChild ? root.firstChild.nextSibling : null);
    conn.on('state', () => this.render());
    this.render();
  },
  render() {
    const i = conn.info;
    const rows = [['Device', conn.url || '-'], ['Link', conn.open ? 'Bluetooth, connected' : 'Bluetooth, not connected']];
    if (i) rows.push(['Lease', i.leaseMs / 1000 + ' s'], ['Frame size', conn.frame + ' bytes']);
    clear(this.facts, rows.map(([k, v]) => [h('dt', { text: k }), h('dd', { text: v })]));
  },
};

const bleDeviceBuild = pageDevice.build;
pageDevice.build = function (fs, free) {
  bleDeviceBuild.call(this, fs, free);
  blePhoneCard.build(fs);
};

// ---- this phone's name in the device's Paired Devices menu ----

// Once per link, after info says the firmware knows the command. Only the kind of device or its model
// (blePhoneName), and only to the device. Nobody waits for it: a failure is not shown.
let bleNamedGen = -1;
store.on('info', async (info) => {
  const gen = conn.gen;
  if (gen === bleNamedGen || !(info.features || []).includes('phoneName')) return;
  bleNamedGen = gen;
  const d = navigator.userAgentData;
  const platform = (d && d.platform) || '';
  let model = '';
  if (platform === 'Android') {
    try {
      model = (await d.getHighEntropyValues(['model'])).model || '';
    } catch (e) {
      // the browser does not say
    }
  }
  const name = blePhoneName(platform, model, navigator.userAgent);
  if (name && gen === conn.gen) conn.request('phoneName', { name }).catch(() => undefined);
});

// ---- while this phone drives the motor ----

const bleDrive = {
  told: false,
  lock: null,
  async set(on) {
    if (on && !this.told) {
      this.told = true;
      toast(BLE_TEXT.lease, 'warn', 9000);
    }
    // The screen stays on while this phone drives: a screen that goes off stops the motor.
    try {
      if (on && !this.lock && navigator.wakeLock && !document.hidden) this.lock = await navigator.wakeLock.request('screen');
      if (!on && this.lock) {
        const l = this.lock;
        this.lock = null;
        await l.release();
      }
    } catch (e) {
      this.lock = null;
    }
  },
};
conn.on('drives', (on) => bleDrive.set(on));
document.addEventListener('visibilitychange', () => {
  if (!document.hidden && conn.drives) {
    bleDrive.lock = null;
    bleDrive.set(true);
  }
});

// A stop by the lease or a lost link: the user_stop event (source "link") when this page hears
// it; when it could not (the link was down, the page hidden), the first reading after a connect
// says so (Live flag linkStop) and the events list gets it here.
const BLE_LINK_STOP = 'The EOM stopped the motor: this phone stopped keeping it on (page in the background, screen off, or the link lost).';
let bleFresh = false;
conn.on('open', () => {
  bleFresh = true;
});
conn.on('readings', (r) => {
  if (!bleFresh) return;
  bleFresh = false;
  if (r.live && r.live.linkStop && r.stopLatched) {
    toast(BLE_LINK_STOP, 'warn', 10000);
    ingestEvent({ name: 'user_stop', source: 'link', value: 0, millis: r.millis });
  }
});
conn.on('linkStop', () => toast(BLE_LINK_STOP, 'warn', 10000));
