// bar.js: what the bar at the top of the project's web pages does (bar.html, bar.css; sitebar.py puts
// them in). On all three pages: the menu closes, the button changes the theme. On the home page: the part
// one is in is marked. On phone control and the replay: where the site is.
//
//   siteBar.site         '/eom3k-community-firmware' on the site; null for a copy opened from anywhere else
//   siteBar.show(on)     shows the bar or takes it away (it starts hidden on the two tools)
//   siteBar.setTheme(t)  what the button calls, with 'auto', 'light' or 'dark'; a page may put its own here
var siteBar = (function () {
  var root = document.documentElement;
  var bar = document.querySelector('.sitebar');
  var menu = bar.querySelector('.sitebar-menu');
  var button = document.getElementById('sitebar-theme');
  function each(list, f) { Array.prototype.forEach.call(list, f); }

  // The menu closes after a tap on a link, a tap beside it, and Escape.
  document.addEventListener('click', function (e) {
    if (menu.open && (!menu.contains(e.target) || e.target.tagName === 'A')) menu.open = false;
  });
  document.addEventListener('keydown', function (e) {
    if (e.key !== 'Escape' || !menu.open) return;
    menu.open = false;
    menu.querySelector('summary').focus();
  });

  // Phone control and the replay lie at .../phone/ and .../replay/, their test versions one folder deeper,
  // next to .../start/. The links are set from where the page really is: the same file may go to either.
  var at = /^(.*)\/(?:phone|replay)\/(?:test\/)?(?:index\.html)?$/.exec(location.pathname);
  var site = at && location.protocol !== 'file:' ? at[1] : null;
  if (site !== null) {
    each(document.querySelectorAll('.sitebar a[href^="../"], a[data-site]'), function (a) {
      a.setAttribute('href', site + '/' + a.getAttribute('href').replace(/^[.\/]+/, ''));
    });
  }

  // The home page: the part one is in is marked in the bar. Nothing is marked on the first screen.
  // (On the other pages the bar's links have no part in the page, and this does nothing.)
  var parts = [];
  each(document.querySelectorAll('.sitebar-links a[data-part]'), function (a) {
    var el = document.getElementById(a.getAttribute('data-part'));
    if (el && a.getAttribute('href').charAt(0) === '#') parts.push(el);
  });
  if (parts.length) {
    var marked = '';
    var waiting = false;
    var mark = function () {
      waiting = false;
      var now = '';
      var line = Math.min(innerHeight * 0.4, 320);
      parts.forEach(function (el) { if (el.getBoundingClientRect().top <= line) now = el.id; });
      if (now === marked) return;
      marked = now;
      each(document.querySelectorAll('.sitebar a[data-part]'), function (a) {
        if (a.getAttribute('data-part') === now) a.setAttribute('aria-current', 'location');
        else a.removeAttribute('aria-current');
      });
    };
    addEventListener('scroll', function () {
      if (waiting) return;
      waiting = true;
      requestAnimationFrame(mark);
    }, { passive: true });
    addEventListener('resize', mark);
    mark();
  }

  // The theme: the system's, light, dark. Kept in this browser only, under the control page's key, and
  // applied by a line in the page's head before the first paint.
  var names = { auto: 'follows the system', light: 'light', dark: 'dark' };
  var order = ['auto', 'light', 'dark'];
  function theme() { return root.getAttribute('data-theme') || 'auto'; }
  function next() { return order[(order.indexOf(theme()) + 1) % 3]; }
  function label() {
    var text = 'Theme: ' + names[theme()] + '. Change to ' + (next() === 'auto' ? 'the system setting' : next()) + '.';
    button.setAttribute('aria-label', text);
    button.title = text;
  }
  var api = {
    site: site,
    show: function (on) {
      if (!on) menu.open = false;
      bar.hidden = !on;
      label();
    },
    setTheme: function (t) {
      if (t === 'auto') root.removeAttribute('data-theme');
      else root.setAttribute('data-theme', t);
      try {
        localStorage.setItem('eom.theme', JSON.stringify(t));
      } catch (e) {
        // not kept: it holds until the page is closed
      }
    },
  };
  button.hidden = false;
  label();
  button.addEventListener('click', function () {
    api.setTheme(next());
    label();
  });
  return api;
})();
