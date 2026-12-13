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

A release candidate (X.Y.Z-rc.N) uses its own `## X.Y.Z-rc.N` section when there is one. Otherwise
it takes the block of the `## X.Y.Z` section, with one line on top saying it is a release candidate
for testing, which the stable update channel does not offer (release.yml publishes a prerelease to
the test channel only).

Usage:
  release_notes.py <tag or version> [CHANGELOG.md]   e.g. release_notes.py v2.1.1
  release_notes.py --self-test
"""

import re
import sys

START = "<!-- release-notes -->"
END = "<!-- /release-notes -->"
NOT_FOUND = 3


RC = re.compile(r"^(\d+\.\d+\.\d+)-rc\.(\d+)$")


def notes_for(changelog_text, version):
    """The release-notes block for `version`, stripped; None if there is none.

    An exact section wins, even one without a block. A release candidate without a section of
    its own falls back to its release's section, with a line on top that says what it is."""
    version = version[1:] if version.startswith("v") else version
    block = section_notes(changelog_text, version)
    rc = RC.match(version)
    if block is None and rc and not any(_heading(version).match(l) for l in changelog_text.splitlines()):
        block = section_notes(changelog_text, rc.group(1))
        if block is not None:
            return ("Release candidate %s of %s, for testing; not offered on the stable channel.\n\n%s"
                    % (rc.group(2), rc.group(1), block))
    return block


def _heading(version):
    return re.compile(r"^## " + re.escape(version) + r"(?=[\s(:]|$)")


def section_notes(changelog_text, version):
    """The release-notes block of exactly `version`'s section, stripped; None if either is missing."""
    heading = _heading(version)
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
        "## 2.0.3-rc.2 (2026-01-02): own section", START, "Own rc notes.", END,
        "## 2.0.3 (2026-01-03): final", START, "Final notes.", END,
        "## 1.9.0-rc.1 (2025-12-01): own section, no block", "Entries only.",
        "## 1.9.0 (2025-12-02)", START, "1.9 notes.", END,
    ])
    checks = [
        (notes_for(text, "v2.1.1"), "Summary line.\n- item"),
        (notes_for(text, "2.1.1"), "Summary line.\n- item"),
        (notes_for(text, "2.1.10"), "wrong one"),
        (notes_for(text, "2.1.0"), None),
        (notes_for(text, "2.0.4"), None),
        (notes_for(text, "2.1"), None),
        (notes_for(text, "9.9.9"), None),
        # A release candidate without a section of its own: its release's block, marked as an rc.
        (notes_for(text, "v2.1.1-rc.3"),
         "Release candidate 3 of 2.1.1, for testing; not offered on the stable channel.\n\n"
         "Summary line.\n- item"),
        # An exact rc section wins over the release's.
        (notes_for(text, "v2.0.3-rc.2"), "Own rc notes."),
        (notes_for(text, "2.0.3-rc.1"),
         "Release candidate 1 of 2.0.3, for testing; not offered on the stable channel.\n\nFinal notes."),
        # No fallback for a release without a block, or for other prerelease names.
        (notes_for(text, "2.1.0-rc.1"), None),
        (notes_for(text, "2.1.1-beta.1"), None),
        (notes_for(text, "9.9.9-rc.1"), None),
        # An exact rc section without a block still wins: no fallback, no notes.
        (notes_for(text, "1.9.0-rc.1"), None),
        (notes_for(text, "1.9.0-rc.2"),
         "Release candidate 2 of 1.9.0, for testing; not offered on the stable channel.\n\n1.9 notes."),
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
