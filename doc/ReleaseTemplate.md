# Release text

The text of a GitHub release is not written here. It is the block between `<!-- release-notes -->` and
`<!-- /release-notes -->` at the top of the version's section in [CHANGELOG.md](../CHANGELOG.md); the release
workflow takes it from there (`tools/release_notes.py`). Write it before tagging:

1. Installing: from each older version, and how to go back.
2. What works differently, and what to check before the next session.
3. Safety, then what is new, in plain words. Say what is off by default and what is experimental.
4. What was tried on a device, and what was only tested on a computer.

A release candidate uses the block of its release. Links must be full addresses, and the block cannot point to
the rest of the changelog by a heading: only the block is published.
