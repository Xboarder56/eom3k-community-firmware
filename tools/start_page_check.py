#!/usr/bin/env python3
"""Is this file the project's home page, as web/start/build.py makes it? For tools/publish_site_page.sh.

    python3 tools/start_page_check.py <index.html>        exit status 1, with the reason, if it is not

The page may have scripts of its own, inside it, and may read this site's update feeds. It must load
nothing from another host:
  - its policy (Content-Security-Policy) comes before every script and style and allows only what is inside
    the page, and connections to its own site (connect-src 'self');
  - no script, picture, style sheet, frame or font that is a file of its own; links may lead anywhere;
  - nothing of the build is left unfilled.
"""
import re
import sys
from html.parser import HTMLParser

POLICY = {
    "default-src": {"'none'"}, "style-src": {"'unsafe-inline'"}, "script-src": {"'unsafe-inline'"}, "img-src": {"data:"},
    "font-src": {"data:"}, "connect-src": {"'self'"}, "form-action": {"'none'"}, "base-uri": {"'none'"},
}
# Attributes whose address the browser loads by itself; and elements that have no place in the page.
LOADS = {"src", "srcset", "imagesrcset", "poster", "background", "data", "action", "formaction", "ping", "manifest", "xlink:href"}
REFUSED = {"iframe", "frame", "object", "embed", "applet", "base", "form", "portal"}
LINK = re.compile(r"(https://|\.\./|\./|#|/(?!/))")


class Page(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.problems = []
        self.policies = 0
        self.start = False
        self.links = set()
        self.inside = None

    def handle_startendtag(self, tag, attrs):
        self.handle_starttag(tag, attrs)

    def handle_starttag(self, tag, attrs):
        given = [(name, (value or "").strip()) for name, value in attrs]
        of = dict(given)
        if tag in ("script", "style"):
            self.inside = tag
            if not self.policies:
                self.problems.append("a <%s> before the policy" % tag)
        if tag in REFUSED:
            self.problems.append("<%s>" % tag)
        if tag == "meta":
            self.meta(of)
        for name, value in given:
            if name in LOADS and (tag == "script" or not value.startswith("data:")):
                self.problems.append('<%s %s="%s">' % (tag, name, value[:60]))
            elif name == "href" and tag in ("a", "area"):
                self.links.add(value)
                if not LINK.match(value):
                    self.problems.append('a link to "%s"' % value[:60])
            elif name == "href" and not value.startswith("data:"):
                self.problems.append('<%s href="%s">' % (tag, value[:60]))
            elif name == "style":
                self.css(value)

    def handle_endtag(self, tag):
        if tag == self.inside:
            self.inside = None

    def handle_data(self, data):
        if self.inside == "style":
            self.css(data)

    def meta(self, of):
        kind = of.get("http-equiv", "").lower()
        if of.get("name") == "eom-page" and of.get("content") == "start":
            self.start = True
        if kind == "refresh":
            self.problems.append("a page that leads on by itself")
        if kind != "content-security-policy":
            return
        self.policies += 1
        found = {}
        for part in of.get("content", "").split(";"):
            words = part.split()
            if words:
                found.setdefault(words[0].lower(), set(words[1:]))
        for name in sorted(set(found) | set(POLICY)):
            if found.get(name) != POLICY.get(name):
                self.problems.append("its policy: %s %s" % (name, " ".join(sorted(found.get(name) or ["is missing"]))))

    def css(self, text):
        text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
        if re.search(r"@import", text, re.I):
            self.problems.append("@import in a style")
        for address in re.findall(r"url\(\s*['\"]?([^)]{0,60})", text, re.I):
            if not address.startswith("data:"):
                self.problems.append("url(%s) in a style" % address)


def problems(text):
    page = Page()
    page.feed(text)
    page.close()
    out = page.problems
    if not page.start:
        out.append('no <meta name="eom-page" content="start">')
    if page.policies != 1:
        out.append("%d policies" % page.policies)
    for link in ("../phone/", "../replay/"):
        if link not in page.links:
            out.append("no link to " + link)
    if re.search(r"\{\{|<!--@|/\*@[a-z-]+\*/", text):
        out.append("a part that the build did not fill in")
    return out


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(sys.argv[1], encoding="utf-8") as handle:
        found = problems(handle.read())
    for line in found:
        print("  " + line, file=sys.stderr)
    sys.exit(1 if found else 0)
