#!/usr/bin/env python3
"""Build the project's home page: web/start/index.html, with its pictures, the font and the site's bar
(web/site) inside, and the versions of the firmware written in.

    python3 web/start/build.py --version 2.1.3 [--site DIR] --out FILE

The page is right as built, without script: the versions, their links, the "not released yet" marks
(data-since) and the "Beta" line (data-testing). In a browser its script then reads the update feed again,
so that it stays right between releases.

--version  what the page is built from: the release's number, or what `git describe` says
--site     a copy of the website (branch gh-pages): its update feeds say which versions are out

The stable version is the newer one of --version, if that is a final release, and the site's stable feed.
A release publishes the feed first, so the two are the same then. By hand, from any branch or tag, the feed
is what counts. The beta version is the site's beta feed; without one, or with an older one, there is no
"Beta" line.
"""
import argparse
import base64
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "web", "site"))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import sitebar  # noqa: E402
from make_feed import compare  # noqa: E402  (the order of versions, as the device has it)

# The same rule as VER in index.html.
VERSION = re.compile(r"\d{1,3}\.\d{1,3}\.\d{1,3}(-rc\.\d{1,4})?([.-]dev\.\d{1,6})?")
FINAL = re.compile(r"\d{1,3}\.\d{1,3}\.\d{1,3}")


class BuildError(Exception):
    pass


def feed(site, *folders):
    """The version in the first of these feeds that the site has, or None."""
    for folder in folders:
        try:
            with open(os.path.join(site, folder, "version.txt"), encoding="utf-8") as handle:
                text = handle.read().strip()
        except FileNotFoundError:
            continue
        if not VERSION.fullmatch(text):
            raise BuildError("the site's %s says %r, which is not a version" % (os.path.join(folder, "version.txt"), text[:40]))
        return text
    return None


def versions(version, site=None):
    """(stable, beta) for the page."""
    stable = version if FINAL.fullmatch(version) else None
    beta = None
    if site:
        # Until the first version with the new update address is out there are only the old feeds.
        out = feed(site, "firmware", "")
        if out and not FINAL.fullmatch(out):
            raise BuildError("the site's stable feed says %s, which is not a final version" % out)
        if not stable or (out and compare(out, stable) > 0):
            stable = out
        beta = feed(site, os.path.join("firmware", "beta"), "test")
    if not stable:
        raise BuildError("which version is stable? %r is no final release; give --site, a copy of the website" % version)
    return stable, beta or stable


def build(stable, beta):
    with open(os.path.join(HERE, "index.html"), encoding="utf-8") as handle:
        page = handle.read()

    def picture(match):
        with open(os.path.join(HERE, match.group(1)), "rb") as handle:
            return 'src="data:image/webp;base64,%s"' % base64.b64encode(handle.read()).decode("ascii")

    testing = compare(beta, stable) > 0
    page = re.sub(r' data-since="([^"]+)"', lambda m: m.group(0) + (" hidden" if compare(stable, m.group(1)) >= 0 else ""), page)
    if not testing:
        page = page.replace(" data-testing", " data-testing hidden")
    if "dev" in beta:  # a test build has no release to link to
        page = re.sub(r'(<a data-version="beta") href="[^"]*"', r"\1", page)
    page = page.replace("{{stable}}", stable).replace("{{beta}}", beta)
    for mark, text in (("<!--@theme-->", sitebar.THEME_SCRIPT), ("/*@font*/", sitebar.font_css()), ("/*@bar-css*/", sitebar.css().strip()),
                       ("<!--@bar-->", sitebar.bar()), ("/*@bar-js*/", sitebar.js().strip())):
        if page.count(mark) != 1:
            raise BuildError("index.html must contain %s exactly once" % mark)
        page = page.replace(mark, text)
    page = re.sub(r'src="(pictures/[a-z-]+\.webp)"', picture, page)
    left = re.findall(r"\{\{[^}]*\}\}|/\*@[a-z-]+\*/|<!--@[a-z-]+-->|src=\"pictures", page)
    if left:
        raise BuildError("not filled in: " + ", ".join(left))
    return page


def main(argv=None):
    parser = argparse.ArgumentParser(description="Build the project's home page (doc/Building.md).")
    parser.add_argument("--version", required=True)
    parser.add_argument("--site", help="a copy of the website (gh-pages), for the versions that are out")
    parser.add_argument("--out", required=True)
    args = parser.parse_args(argv)
    try:
        stable, beta = versions(args.version, args.site)
        page = build(stable, beta)
    except (BuildError, OSError) as error:
        print("home page: %s" % error, file=sys.stderr)
        return 1
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as handle:
        handle.write(page)
    print("home page: %s, %d KB, stable %s, beta %s" % (args.out, len(page.encode()) // 1024, stable, beta))
    return 0


if __name__ == "__main__":
    sys.exit(main())
