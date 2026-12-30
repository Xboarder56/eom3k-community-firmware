#!/usr/bin/env python3
"""Build the web UI page: web/ui/src -> web/ui/build/index.html.gz (doc/WebUI.md).

One HTML file with the CSS and JS inlined, lightly minified, gzipped. The firmware embeds the .gz
(src/CMakeLists.txt, EMBED_FILES) and serves it to a plain GET /. bin/pio/web_ui.py runs this
before every firmware build, so neither CI nor a developer needs Node or a network.

Development-only code sits between "// @dev-begin" and "// @dev-end" lines in the JS. Only --dev
keeps it (into web/ui/build-dev unless --out says otherwise). The production page, the one the
firmware embeds, must not read the URL's query at all: a link could otherwise point the page at
another server, which could then show a stopped motor while it runs and swallow STOP. The build
fails if it does (PROD_FORBIDDEN).

The minifier is deliberately simple, so it cannot change what the code means (tests/build_test.js
compares the syntax tree of the page's script before and after):
  - JS: lines are trimmed; blank lines and comments are dropped, and the spaces that separate
    nothing (squeeze_js), a ";" or "," before a closing bracket, and the brackets around an arrow
    function's only parameter. A line break goes only after ";", "{", "(", "[" or "," and before "}",
    where it never means anything; all others stay (no reliance on semicolons). Names stay as they are. A string, a regular
    expression or a template literal may not span lines (checked: the build fails rather than corrupt
    one).
  - CSS: comments removed, whitespace collapsed.
  - HTML: lines trimmed, comments removed.

--demo writes web/ui/dist/demo.html instead: the production page plus a pretend device
(web/ui/dev/demo_device.js, with the fixture web/ui/dev/fixtures/device.json) that stands in for
WebSocket, a "Demo - no device" badge and a Content-Security-Policy that allows no network access
at all. One self-contained file, to try the page without a device (doc/WebUI.md, "Demo page"). The
firmware's page is built without it, byte for byte as before; nothing under web/ui/dev is ever
embedded.

--pages writes web/ui/dist/phone/index.html: the Bluetooth build ("Phone Link", doc/WebUI.md and
doc/BLE.md), published on GitHub Pages (tools/publish_site_page.sh). It talks to the device over
Web Bluetooth only: the files in PAGES_JS go in before app.js, lines between "// @pages-begin" and
"// @pages-end" are kept, lines between "// @ws-begin" and "// @ws-end" (the WebSocket connection)
are dropped, style_ble.css is added, and a Content-Security-Policy allows no network access at all
(Web Bluetooth is not network access). The firmware's page is the other way round: the marker
lines are comments, so it is byte for byte what it was without them, and the build fails if
anything of the Bluetooth build reaches it (DEVICE_FORBIDDEN). The plugin list ("Browse plugins",
DEVICE_JS) and the check for a newer firmware are what in the firmware's page asks the internet, and only that
page has them: the build fails if it names any other address or asks in another place (DEVICE_ADDRESSES,
DEVICE_FETCHES), or if any of them reaches the Bluetooth page (PAGES_FORBIDDEN). With --pages, --version X names the
firmware the page belongs to, on its start screen, and --test marks a test version (for /phone/test/).
The Bluetooth page also gets the bar of the project's website (web/site/sitebar.py), which it shows on
its start screen only (js/ble_ui.js, bleTop); the bar's font is inside the page.

usage: build_page.py [--out DIR] [--no-minify] [--quiet] [--dev | --demo | --pages [--version X] [--test]]
"""
import argparse
import gzip
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "src")
DEMO_JS = os.path.join(HERE, "dev", "demo_device.js")
DEMO_FIXTURE = os.path.join(HERE, "dev", "fixtures", "device.json")
DEMO_OUT = os.path.join(HERE, "dist", "demo.html")
DEMO_CSP = ("default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
            "img-src data: blob:; connect-src 'none'; base-uri 'none'; form-action 'none'")
DEMO_BADGE = ('<span class="pill demo" role="note" title="A pretend device in this page: nothing is sent anywhere">'
              'Demo<span class="demo-x"> \u2013 no device</span></span>')
# On a phone the header has no room for the whole text: "Demo" alone there.
DEMO_CSS = (".pill.demo{color:var(--warn);border-color:var(--warn);font-weight:600;white-space:nowrap}"
            "@media (max-width:560px){.pill.demo .demo-x{display:none}}")

# Concatenated in this order into one script (no modules: one file, one request).
JS_FILES = [
    "util.js",
    "conn.js",
    "store.js",
    "session.js",
    "chart.js",
    "ui.js",
    "settings_meta.js",
    "page_live.js",
    "live_control.js",
    "calibrate.js",
    "page_settings.js",
    "page_recordings.js",
    "page_plugins.js",
    "plugin_store.js",
    "page_update.js",
    "timezone.js",
    "page_device.js",
    "app.js",
]

# Not in the Bluetooth build, which reaches no network: the plugin list on GitHub, firmware updates.
DEVICE_JS = ["plugin_store.js", "page_update.js"]
# Only in the Bluetooth build (--pages), in this order, before app.js.
PAGES_JS = ["ble_proto.js", "ble_conn.js", "ble_ui.js"]
PAGES_CSS = "style_ble.css"
PAGES_OUT = os.path.join(HERE, "dist", "phone", "index.html")
PAGES_TITLE = "Edge-o-Matic 3000 \u00b7 Bluetooth Remote"
# Web Bluetooth is not governed by connect-src: 'none' keeps the page from reaching any server. The font of
# the site's bar is inside the page.
PAGES_CSP = DEMO_CSP + "; font-src data:"
# The site's bar (only for --pages): the page's name on it, and its place in the page.
SITE = os.path.join(os.path.dirname(HERE), "site")
PAGES_NAME, PAGES_NAME_TEST = "Bluetooth Remote", "Remote, test"
PAGES_BAR_BEFORE = '<header class="top">'

# Budget for the gzipped page: so that it does not grow unnoticed. It is no limit of the device: the app
# partition has room for more. But the device serves nobody else while it sends the page, for 2 seconds at
# most (WEB_UI_DEADLINE_MS in src/system/web_ui.c): at 85 KB a link slower than 43 KB/s would not get it.
BUDGET_GZ = 85 * 1024

DEV_BEGIN = "// @dev-begin"
DEV_END = "// @dev-end"
# Kept only in the Bluetooth build / dropped from it (see the top of this file).
PAGES_BEGIN, PAGES_END = "// @pages-begin", "// @pages-end"
WS_BEGIN, WS_END = "// @ws-begin", "// @ws-end"

# Never in the production page: anything that reads the URL's query or names a "ws" parameter, and
# the dev markers (in case a block leaks).
PROD_FORBIDDEN = [
    r"location\s*\.\s*(search|href)",
    r"URLSearchParams",
    r"[?&]ws\b",
    r"\.get\(\s*['\"`]ws['\"`]",
    r"@dev-(begin|end)",
]
# Nor, in the firmware's page, the Bluetooth build's code and markers (--pages).
DEVICE_FORBIDDEN = [
    r"navigator\s*\.\s*bluetooth",
    r"\bBleConn\b",
    r"@(pages|ws)-(begin|end)",
]

# The addresses the firmware's page may name: the plugin list and its source (plugin_store.js), and
# the name of SVG. Two fetch() are in it: one takes the first of them, the other the device's own update
# address (its setting remote_update_url), for the version there (page_update.js).
DEVICE_ADDRESSES = {
    "https://xboarder56.github.io/eom3k-community-plugins/",
    "https://github.com/Xboarder56/eom3k-community-plugins/tree/main/",
    "http://www.w3.org/2000/svg",
}
DEVICE_FETCHES = [r"\bfetch\s*\(\s*STORE_URL\b", r"\bfetch\s*\(\s*url\s*\+\s*'/version\.txt'"]
# Every other way out of the page.
ASKS_NETWORK = r"\bfetch\b|\bXMLHttpRequest\b|\bEventSource\b|\bsendBeacon\b|\bimportScripts\b|\bimport\s*\("

# The Bluetooth build must not hold the WebSocket connection, the plugin list, nor the markers.
PAGES_FORBIDDEN = [
    ASKS_NETWORK,
    r"\bpluginStore\b",
    r"\bfwUpdate\b",
    r"eom3k-community-plugins",
    r"new\s+Conn\s*\(",
    r"wsUrl\s*\(\s*\)\s*\)",
    r"@(pages|ws|dev)-(begin|end)",
]


class BuildError(Exception):
    pass


def _read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def strip_block(text, name, begin_mark, end_mark, keep):
    """Drop the lines from a begin_mark line to its end_mark line, unless keep; the marker lines
    themselves always go."""
    out = []
    begin = None
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if line == begin_mark:
            if begin is not None:
                raise BuildError(f"{name}:{n}: {begin_mark} inside another")
            begin = n
            continue
        if line == end_mark:
            if begin is None:
                raise BuildError(f"{name}:{n}: {end_mark} without {begin_mark}")
            begin = None
            continue
        if begin is None or keep:
            out.append(raw)
    if begin is not None:
        raise BuildError(f"{name}:{begin}: {begin_mark} without {end_mark}")
    return "\n".join(out) + "\n"


def strip_dev(text, name="js", dev=False, pages=False):
    """Drop the development-only lines unless dev, and the lines of the other build (pages)."""
    text = strip_block(text, name, DEV_BEGIN, DEV_END, dev)
    text = strip_block(text, name, PAGES_BEGIN, PAGES_END, pages)
    return strip_block(text, name, WS_BEGIN, WS_END, not pages)


def check_production(html, pages=False):
    """The firmware's page must hold no development code (see the top of this file)."""
    found = [p for p in PROD_FORBIDDEN + ([] if pages else DEVICE_FORBIDDEN) if re.search(p, html)]
    if found:
        raise BuildError("the production page contains development-only code: " + ", ".join(found))


def check_network(html):
    """The firmware's page asks the network for the plugin list and the newest firmware's version only
    (DEVICE_ADDRESSES, DEVICE_FETCHES)."""
    other = set(re.findall(r"https?://[^\s'\"`<>)]+", html)) - DEVICE_ADDRESSES
    if other:
        raise BuildError("the page names an address it should not: " + ", ".join(sorted(other)))
    if len(re.findall(ASKS_NETWORK, html)) != len(DEVICE_FETCHES) or \
            any(len(re.findall(f, html)) != 1 for f in DEVICE_FETCHES):
        raise BuildError("the page may ask the network in two places only (plugin_store.js, page_update.js)")


# A "/" after one of these, or after one of these words, starts a regular expression; after anything
# else it divides.
_REGEX_AFTER = set("(,=:[!&|?{};+-*%~^<>")
_REGEX_AFTER_WORD = re.compile(r"(?:^|[^\w$.])(?:return|typeof|case|in|of|delete|void|throw|await)$")
_WORD_CHAR = re.compile(r"[\w$]")
# "(x)" before "=>", and not after a word ("async (x) =>").
_ONE_PARAMETER = re.compile(r"(?<![\w$])\(([\w$]+)\)$")


def _drop_semicolon(code):
    """code without the ";" at its end, which a "}" follows, unless the ";" is a statement of its own:
    "for (...);", "while (...);", "if (...);", "else;"."""
    if not code.endswith(";"):
        return code
    if code.endswith(");"):
        depth = 0
        for at in range(len(code) - 2, -1, -1):
            depth += {")": 1, "(": -1}.get(code[at], 0)
            if depth == 0:
                break
        if depth or re.search(r"\b(?:for|while|if|await)$", code[:at]):
            return code
    elif not re.search(r"[\w$\]}'\"`/+-];$", code) or re.search(r"\b(?:else|do);$", code):
        return code
    return code[:-1]


def squeeze_js(line, where="js"):
    """One line of code without its comments and without the spaces that separate nothing. Strings,
    template literals and regular expressions stay as they are; so does a space beside a "/", between
    two "+" or two "-", and between a number and a dot."""
    out = ""
    i = 0
    n = len(line)
    while i < n:
        c = line[i]
        end = None
        if c in "'\"`":
            end = i + 1
            while end < n and line[end] != c:
                end += 2 if line[end] == "\\" else 1
            if c == "`" and "${" in line[i:end] and re.search(r"\$\{[^}]*$", line[i:end]):
                raise BuildError(f"{where}: a template literal inside another is too much for this minifier")
        elif c == "/" and line[i + 1:i + 2] == "/":
            break
        elif c == "/" and line[i + 1:i + 2] == "*":
            end = line.find("*/", i + 2)
            if end < 0:
                raise BuildError(f"{where}: a block comment that starts after code may not span lines")
            # As a space: a comment separates words.
            line = line[:i] + " " + line[end + 2:]
            n = len(line)
            continue
        elif c == "/" and (not out.strip() or out.rstrip()[-1] in _REGEX_AFTER or _REGEX_AFTER_WORD.search(out.rstrip())):
            end = i + 1
            in_class = False
            while end < n and (line[end] != "/" or in_class):
                if line[end] == "\\":
                    end += 1
                elif line[end] in "[]":
                    in_class = line[end] == "["
                end += 1
        if end is not None:
            if end >= n:
                raise BuildError(f"{where}: a string, template literal or regular expression may not span lines")
            out += line[i:end + 1]
            i = end + 1
        elif c == " ":
            while i < n and line[i] == " ":
                i += 1
            before, after = out[-1:], line[i:i + 1]
            if (_WORD_CHAR.match(before) and _WORD_CHAR.match(after)) or "/" in (before, after) or \
                    (before == after and before in ("+", "-")) or (before.isdigit() and after == "."):
                out += " "
        else:
            if c == "}":
                out = _drop_semicolon(out)
            elif line[i:i + 2] == "=>":
                out = _ONE_PARAMETER.sub(r"\1", out)
            out += c
            i += 1
    return out.rstrip()


def minify_js(text, name="js"):
    out = []
    in_block = False
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if raw.count("`") % 2:
            raise BuildError(f"{name}:{n}: a template literal may not span lines")
        if in_block:
            if "*/" in line:
                in_block = False
                rest = line.split("*/", 1)[1].strip()
                if rest:
                    raise BuildError(f"{name}:{n}: code after a block comment on the same line")
            continue
        if not line or line.startswith("//"):
            continue
        if line.startswith("/*"):
            if "*/" not in line[2:]:
                in_block = True
                continue
            rest = line[2:].split("*/", 1)[1].strip()
            if not rest:
                continue
            line = rest
        line = squeeze_js(line, f"{name}:{n}")
        if line:
            out.append(line)
    if in_block:
        raise BuildError(f"{name}: unterminated block comment")
    # No comments are left, and no string spans lines: what a line ends or begins with is code.
    joined = ""
    for line in out:
        if line[0] == "}":
            joined = _drop_semicolon(joined.rstrip("\n"))
        if line[0] in ")]}" and joined.endswith(",") and joined[-2] not in "[,":
            joined = joined[:-1]
        joined += line if line[-1] in ";{([," else line + "\n"
    return joined.rstrip("\n")


def minify_css(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"\s+", " ", text)
    text = re.sub(r"\s*([{};:,>])\s*", r"\1", text)
    text = text.replace(";}", "}")
    return text.strip()


def minify_html(text):
    text = re.sub(r"<!--.*?-->", "", text, flags=re.S)
    return "\n".join(line.strip() for line in text.splitlines() if line.strip())


def check_pages(html):
    """The Bluetooth build must hold no WebSocket connection (see the top of this file)."""
    found = [p for p in PAGES_FORBIDDEN if re.search(p, html)]
    if found or "BleConn" not in html:
        raise BuildError("the Bluetooth page is not as it should be: " + (", ".join(found) or "no BleConn"))


def site_bar():
    """web/site/sitebar.py. Only the Bluetooth build has the site's bar: nothing else asks for it."""
    if SITE not in sys.path:
        sys.path.insert(0, SITE)
    import sitebar
    return sitebar


def add_site_bar(html, test):
    """Put the site's bar in front of the page's own top line. Last, after check_pages: its links are the only
    addresses in the Bluetooth page, and it may hold nothing that loads or runs."""
    bar = minify_html(site_bar().bar(PAGES_NAME_TEST if test else PAGES_NAME, "../../start/" if test else "../start/"))
    if re.search(r"<script|\bsrc\s*=|\bon\w+\s*=|<(?:link|img|iframe|object|embed|form)\b", bar, re.I):
        raise BuildError("the site's bar may hold links and its own button only")
    if html.count(PAGES_BAR_BEFORE) != 1:
        raise BuildError("the Bluetooth build expects %r once in the page" % PAGES_BAR_BEFORE)
    return html.replace(PAGES_BAR_BEFORE, bar + "\n" + PAGES_BAR_BEFORE)


def build(minify=True, dev=False, pages=False):
    """Return (html bytes, gz bytes)."""
    html = _read(os.path.join(SRC, "index.html"))
    css = _read(os.path.join(SRC, "style.css"))
    if pages:
        css += "\n" + _read(os.path.join(SRC, PAGES_CSS)) + "\n" + site_bar().css()
    names = JS_FILES
    if pages:
        names = [n for n in JS_FILES if n not in DEVICE_JS]
        i = names.index("app.js")
        names = names[:i] + PAGES_JS + names[i:]
    js_parts = []
    for name in names:
        text = strip_dev(_read(os.path.join(SRC, "js", name)), name, dev, pages)
        js_parts.append(minify_js(text, name) if minify else text)
    if pages:  # before ble_ui.js, which uses it
        text = site_bar().js()
        js_parts.insert(names.index("ble_ui.js"), minify_js(text, "bar.js") if minify else text)
    js = "\n".join(js_parts)
    if minify:
        css = minify_css(css)
        html = minify_html(html)
    if pages:  # after the minifier: the address of the font is no CSS to it
        css = site_bar().font_css() + "\n" + css
    for marker in ("/*@CSS@*/", "/*@JS@*/"):
        if html.count(marker) != 1:
            raise BuildError(f"index.html must hold {marker} once")
    if "</script" in js.lower():
        raise BuildError("the script may not contain '</script'")
    # Wrapped so nothing leaks into the global scope.
    html = html.replace("/*@CSS@*/", css).replace(
        "/*@JS@*/", '"use strict";(function(){\n' + js + "\n})();"
    )
    if pages:
        for needle in ('<meta charset="utf-8">', "<title>Edge-o-Matic 3000</title>"):
            if html.count(needle) != 1:
                raise BuildError("the Bluetooth build expects %r once in the page" % needle)
        html = html.replace('<meta charset="utf-8">', '<meta charset="utf-8">\n<meta http-equiv="Content-Security-Policy" content="%s">' % PAGES_CSP)
        html = html.replace("<title>Edge-o-Matic 3000</title>", "<title>%s</title>" % PAGES_TITLE)
        check_pages(html)
    elif minify:
        check_network(html)
    if not dev:
        check_production(html, pages)
    data = html.encode("utf-8")
    gz = gzip.compress(data, compresslevel=9, mtime=0)
    return data, gz


def build_demo(minify=True):
    """Return the demo page's bytes: the production page with the pretend device (see the top)."""
    html, _ = build(minify, dev=False)
    html = html.decode("utf-8")
    import json
    with open(DEMO_FIXTURE, encoding="utf-8") as f:
        fixture = json.dumps(json.load(f), separators=(",", ":"))
    demo = _read(DEMO_JS)
    if minify:
        demo = minify_js(demo, "demo_device.js")
    script = "<script>const DEMO_FIXTURE=" + fixture + ";\n" + demo + "\n</script>\n"
    if "</script" in (fixture + demo).lower():
        raise BuildError("the demo script may not contain '</script'")
    for needle in ('<meta charset="utf-8">', '<div class="status">', "</style>", "<script>"):
        if html.count(needle) != 1:
            raise BuildError("the demo build expects %r once in the page" % needle)
    html = html.replace('<meta charset="utf-8">', '<meta charset="utf-8">\n<meta http-equiv="Content-Security-Policy" content="%s">' % DEMO_CSP)
    html = html.replace('<div class="status">', '<div class="status">' + DEMO_BADGE)
    html = html.replace("</style>", DEMO_CSS + "</style>")
    html = html.replace("<title>Edge-o-Matic 3000</title>", "<title>Edge-o-Matic 3000 (demo)</title>")
    # Before the page's own script, so that its WebSocket is the pretend one.
    html = html.replace("<script>", script + "<script>")
    check_production(html)
    return html.encode("utf-8")


def build_pages(minify=True, version="", test=False):
    """Return the Bluetooth page's bytes and its gzipped size (see the top of this file)."""
    data, _ = build(minify, dev=False, pages=True)
    html = data.decode("utf-8")
    attributes = ' data-channel="test"' if test else ""
    if version:
        if not re.fullmatch(r"[0-9A-Za-z.+_-]{1,64}", version):
            raise BuildError("not a version: %r" % version)
        attributes += ' data-version="%s"' % version
    if html.count('<html lang="en">') != 1:
        raise BuildError('the Bluetooth build expects <html lang="en"> once in the page')
    html = add_site_bar(html.replace('<html lang="en">', '<html lang="en"%s>' % attributes), test)
    data = html.encode("utf-8")
    return data, len(gzip.compress(data, compresslevel=9, mtime=0))


def _write_if_changed(path, data):
    try:
        with open(path, "rb") as f:
            if f.read() == data:
                return False
    except FileNotFoundError:
        pass
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)
    return True


def build_to(out_dir, minify=True, quiet=False, dev=False):
    data, gz = build(minify, dev)
    if len(gz) > BUDGET_GZ:
        raise BuildError(f"the gzipped page is {len(gz)} bytes, over the {BUDGET_GZ}-byte budget")
    os.makedirs(out_dir, exist_ok=True)
    changed = _write_if_changed(os.path.join(out_dir, "index.html.gz"), gz)
    _write_if_changed(os.path.join(out_dir, "index.html"), data)
    if not quiet:
        print(
            "web UI%s: %d bytes, %d gzipped%s"
            % (" (dev build)" if dev else "", len(data), len(gz), "" if changed else " (unchanged)")
        )
    return data, gz


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", help="default web/ui/build, or web/ui/build-dev with --dev")
    ap.add_argument("--no-minify", action="store_true")
    ap.add_argument("--quiet", action="store_true")
    ap.add_argument("--dev", action="store_true", help="keep the development-only code (never for the firmware)")
    ap.add_argument("--demo", action="store_true", help="write the standalone demo page, web/ui/dist/demo.html (or --out FILE)")
    ap.add_argument("--pages", action="store_true", help="write the Bluetooth page for GitHub Pages, web/ui/dist/phone/index.html (or --out FILE)")
    ap.add_argument("--version", default="", help="with --pages: the firmware version the page belongs to")
    ap.add_argument("--test", action="store_true", help="with --pages: a test version, for /phone/test/")
    args = ap.parse_args(argv)
    if (args.version or args.test) and not args.pages:
        print("web UI build failed: --version and --test go with --pages", file=sys.stderr)
        return 1
    if args.pages:
        if args.dev or args.demo:
            print("web UI build failed: --pages goes with neither --dev nor --demo", file=sys.stderr)
            return 1
        try:
            data, gz_len = build_pages(not args.no_minify, args.version, args.test)
        except BuildError as e:
            print("web UI build failed: %s" % e, file=sys.stderr)
            return 1
        out = args.out or PAGES_OUT
        os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
        _write_if_changed(out, data)
        if not args.quiet:
            print("web UI Bluetooth page: %s, %d bytes, %d gzipped" % (out, len(data), gz_len))
        return 0
    if args.demo:
        if args.dev:
            print("web UI build failed: --demo and --dev do not go together", file=sys.stderr)
            return 1
        try:
            data = build_demo(not args.no_minify)
        except BuildError as e:
            print("web UI build failed: %s" % e, file=sys.stderr)
            return 1
        out = args.out or DEMO_OUT
        os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
        _write_if_changed(out, data)
        if not args.quiet:
            print("web UI demo: %s, %d bytes, %d gzipped" % (out, len(data), len(gzip.compress(data, 9, mtime=0))))
        return 0
    out = args.out or os.path.join(HERE, "build-dev" if args.dev else "build")
    if args.dev and os.path.abspath(out) == os.path.join(HERE, "build"):
        print("web UI build failed: a --dev build may not go to web/ui/build, which the firmware embeds", file=sys.stderr)
        return 1
    try:
        build_to(out, not args.no_minify, args.quiet, args.dev)
    except BuildError as e:
        print("web UI build failed: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
