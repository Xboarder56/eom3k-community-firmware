#!/usr/bin/env python3
"""The bar at the top of the project's web pages, from one source (bar.html, bar.css, bar.js).

Used by the three builders: web/start/build.py (the home page), web/ui/build_page.py --pages (phone
control) and tools/replay/web/build.py (the replay). doc/Building.md, "The project's web pages".
The page that the device serves has none of this.

The bar's type is Instrument Sans (instrument-sans-latin.woff2: latin, weights 400 to 700; SIL Open
Font License 1.1, OFL.txt). It goes into each page, so a page's policy needs "font-src data:".
"""
import base64
import html
import os

HERE = os.path.dirname(os.path.abspath(__file__))
FONT = os.path.join(HERE, "instrument-sans-latin.woff2")

# In the <head>, before the first paint: a theme chosen on any of the pages or on the control page.
THEME_SCRIPT = ('<script id="theme-init">try{var t=JSON.parse(localStorage.getItem("eom.theme"));'
                'if(t==="light"||t==="dark")document.documentElement.setAttribute("data-theme",t)}catch(e){}</script>')


def _read(name):
    with open(os.path.join(HERE, name), encoding="utf-8") as handle:
        return handle.read()


def css():
    return _read("bar.css")


def js():
    return _read("bar.js")


def font_uri():
    with open(FONT, "rb") as handle:
        return "data:font/woff2;base64," + base64.b64encode(handle.read()).decode("ascii")


def font_css():
    return ('@font-face { font-family: "Instrument Sans"; font-style: normal; font-weight: 400 700; font-display: swap; '
            'src: url(%s) format("woff2"); }' % font_uri())


def bar(here=None, start="../start/"):
    """The bar's HTML. here: the tool's name, beside the short name; None on the home page. start: the way
    to the home page from a tool. A tool's bar is hidden until its script knows that the page is on the site."""
    if here is None:
        name = ('<a class="sitebar-name" href="../start/">EOM3000<span class="sitebar-long"> community firmware</span></a>\n'
                '    <span class="sitebar-here" hidden></span>')
    else:
        name = ('<a class="sitebar-name" href="%s" aria-label="EOM3000 community firmware, home page">EOM3000</a>\n'
                '    <span class="sitebar-here" aria-current="page">%s</span>' % (start, html.escape(here)))
    return (_read("bar.html").strip().replace("{{name}}", name).replace("{{parts}}", "" if here is None else start)
            .replace("{{hidden}}", "" if here is None else " hidden"))
