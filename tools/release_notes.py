#!/usr/bin/env python3
"""Print the GitHub release notes for a version, taken from CHANGELOG.md.

The notes are a short summary written at the top of the version's section, between two marker
lines that do not show on GitHub:

    ## 2.1.1 (2026-12-07): ...
    <!-- release-notes -->
    ...the summary: installing, in short, not yet tried, known problems...
    <!-- /release-notes -->
    ...the full entries...

release.yml publishes this block as the release's text. A section without the block (a test build,
an older release) gives exit code 3 and nothing on stdout; release.yml then falls back to GitHub's
generated notes and warns.

Usage:
  release_notes.py <tag or version> [CHANGELOG.md]   e.g. release_notes.py v2.1.1
  release_notes.py --self-test
"""

import re
import sys

START = "<!-- release-notes -->"
END = "<!-- /release-notes -->"
NOT_FOUND = 3


def notes_for(changelog_text, version):
    """The release-notes block of `version`'s section, stripped; None if either is missing."""
    version = version[1:] if version.startswith("v") else version
    heading = re.compile(r"^## " + re.escape(version) + r"(?=[\s(:]|$)")
    lines = changelog_text.splitlines()
    for i, line in enumerate(lines):
        if heading.match(line):
            section = []
            for following in lines[i + 1:]:
                if following.startswith("## "):
                    break
                section.append(following)
            break
    else:
        return None
    try:
        first = next(k for k, l in enumerate(section) if l.strip() == START)
        last = next(k for k, l in enumerate(section) if l.strip() == END and k > first)
    except StopIteration:
        return None
    block = "\n".join(section[first + 1:last]).strip()
    return block or None


def self_test():
    text = "\n".join([
        "# Changelog", "",
        "## 2.1.10 (2026-12-09): other", START, "wrong one", END, "",
        "## 2.1.1 (2026-12-07): Live page", START, "", "Summary line.", "- item", "", END,
        "Full entries.", "",
        "## 2.1.0 (2026-12-02): first", "No block here.",
        "## 2.0.4", START, "unterminated",
    ])
    checks = [
        (notes_for(text, "v2.1.1"), "Summary line.\n- item"),
        (notes_for(text, "2.1.1"), "Summary line.\n- item"),
        (notes_for(text, "2.1.10"), "wrong one"),
        (notes_for(text, "2.1.0"), None),
        (notes_for(text, "2.0.4"), None),
        (notes_for(text, "2.1"), None),
        (notes_for(text, "9.9.9"), None),
    ]
    bad = [(got, want) for got, want in checks if got != want]
    for got, want in bad:
        print("FAIL: got %r, want %r" % (got, want))
    print("release_notes self-test: %d/%d OK" % (len(checks) - len(bad), len(checks)))
    return 1 if bad else 0


def main(argv):
    if argv[1:] == ["--self-test"]:
        return self_test()
    if len(argv) not in (2, 3):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    path = argv[2] if len(argv) == 3 else "CHANGELOG.md"
    with open(path, encoding="utf-8") as f:
        block = notes_for(f.read(), argv[1])
    if block is None:
        print("No release notes for %s in %s (between %s and %s)" % (argv[1], path, START, END),
              file=sys.stderr)
        return NOT_FOUND
    print(block)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
