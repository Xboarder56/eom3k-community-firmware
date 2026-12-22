// session.js: what this page has seen of the session: time, denials, how long the motor ran.
//
// A session runs while the device is in automatic or plugin mode. The device keeps no session
// figures, so these are counted here from the readings and events, on the device's clock (millis):
// only while this page is open and connected. A hidden tab gets no readings but still the events, so
// a start or a stop meanwhile is timed right. A session that began when the page heard nothing (before
// it opened, or while it was not connected) is marked "joined"; one during which the connection was
// lost for longer is marked "about": it may have been stopped and started again meanwhile. The
// motor's share is of the time actually watched. The last finished session of a minute or more is
// kept in this browser (localStorage), for the Live page.

const SESSION_KEEP_MS = 60000;

const session = {
  cur: null,
  last: store_get('lastSession', null),
  seenT: null, // the device's time at the last reading or change of mode
  cutT: null, // seenT when the connection was lost, until the next reading
  denials: null, // the device's count at the last reading

  feed(r) {
    const t = r.millis;
    if (typeof t !== 'number' || !r.runMode) return;
    if (this.seenT != null && t < this.seenT) {
      if (t > this.seenT - 2000) return; // on its way when a change of mode was seen
      // The device restarted: its clock began again.
      this.end();
      this.seenT = this.cutT = this.denials = null;
    }
    const dt = this.seenT == null ? Infinity : t - this.seenT;
    this.seenT = t;
    const d = r.denials || 0;
    const more = this.denials == null ? 0 : d - this.denials;
    this.denials = d;
    if (r.runMode === 'MANUAL_CONTROL') {
      // Ended somewhere since the last reading: at this one if they are close together.
      if (this.cur && dt < 2000) this.cur.endT = t;
      this.end();
      this.cutT = null;
      return;
    }
    if (!this.cur) this.start(t, dt > 2000);
    const c = this.cur;
    if (this.cutT != null && c.t0 < this.cutT && t - this.cutT > 10000) c.about = true;
    this.cutT = null;
    if (dt < 2000) {
      c.watchedMs += dt;
      if (r.motor > 0) c.motorMs += dt;
    }
    c.endT = t;
    c.mode = r.runMode;
    // The device's count only goes down when it is reset: counted on from there.
    if (more > 0) {
      c.denials += more;
      // Timed by its event; without one, by this reading, if there was no gap before it.
      if (!(c.denialT > t - dt)) c.denialT = dt < 2000 ? t : null;
    }
    if (r.arousal > c.peak) c.peak = r.arousal;
  },

  event(e) {
    const t = e.millis;
    if (typeof t !== 'number') return;
    if (e.name === 'orgasm_denial' && this.cur) this.cur.denialT = t;
    if (e.name !== 'mode_set' || !e.runMode || t < this.seenT) return;
    this.seenT = t;
    if (e.runMode !== 'MANUAL_CONTROL') {
      if (!this.cur) this.start(t, false);
    } else if (this.cur) {
      this.cur.endT = t;
      this.end();
    }
  },

  lost() {
    if (this.cutT == null) this.cutT = this.seenT;
  },

  start(t, joined) {
    this.cur = { t0: t, joined, about: false, endT: t, denials: 0, denialT: null, motorMs: 0, watchedMs: 0, peak: 0 };
  },

  end() {
    const c = this.cur;
    this.cur = null;
    if (!c || c.endT - c.t0 < SESSION_KEEP_MS) return;
    this.last = this.summary(c);
    this.last.endedAt = Date.now();
    store_put('lastSession', this.last);
  },

  summary(c) {
    return { ms: c.endT - c.t0, denials: c.denials, motorMs: c.motorMs, watchedMs: c.watchedMs, peak: c.peak, joined: c.joined, about: c.about,
      mode: c.mode, sinceDenialMs: c.denialT == null ? null : c.endT - c.denialT };
  },

  forget() {
    this.last = null;
    store_put('lastSession', null);
  },
};

// "12:34"; "12:34+" for a joined session, "~12:34" for one with the connection lost meanwhile.
const sessionTime = (s, ms) => (s.about ? '~' : '') + fmtDur(ms) + (s.joined ? '+' : '');

// The figures of a session summary as [label, value] pairs.
function sessionFacts(s, running) {
  const facts = [
    ['Time', sessionTime(s, s.ms)],
    ['Denials', s.denials + (s.denials > 1 && s.ms > 0 ? ', one every ' + fmtDur(s.ms / s.denials) : '')],
  ];
  if (running && s.sinceDenialMs != null) facts.push(['Last denial', fmtDur(s.sinceDenialMs) + ' ago']);
  if (s.watchedMs > 5000) facts.push(['Motor running', Math.round((s.motorMs / s.watchedMs) * 100) + '% of the time']);
  facts.push(['Highest arousal', s.peak]);
  return facts;
}
