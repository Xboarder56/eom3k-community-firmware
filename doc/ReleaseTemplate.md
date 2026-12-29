# Release notes: template and rules

Each version has one short page: how to update, what is new, improved and fixed, and what is not tested yet.
It is written for someone who uses the device, not for someone who builds the firmware.

- **Where:** in [CHANGELOG.md](../CHANGELOG.md), at the top of the version's section, between
  `<!-- release-notes -->` and `<!-- /release-notes -->`. The release workflow publishes this block, and nothing
  else, as the text of the GitHub release (`tools/release_notes.py`). A release candidate uses the block of its
  release; the tool puts one line on top that says so.
- **Everything else** goes to the version's details page, `doc/changes/X.Y.Z.md`
  ([2.1.3](changes/2.1.3.md) is the example). Entries are written there while the version is in preparation.
  The short page is written from them before the tag.

## The template

Copy it, fill it in, and take out the lines in round brackets that do not apply.

```markdown
<a name="X.Y.Z"></a>

## X.Y.Z (unreleased): a few words

<!-- release-notes -->
**Community firmware, not an official Maus-Tec release.** Please report problems
[here](https://github.com/Xboarder56/eom3k-community-firmware/issues), not to Maus-Tec support.

**(One sentence: how far this version was tested.)**

### How to update
1. **First put `eom3k-firmware-A.B.C.bin` on the SD card**
   ([A.B.C release](https://github.com/Xboarder56/eom3k-community-firmware/releases/tag/vA.B.C)). It is your
   way back: install it in the Update menu.
2. **Install X.Y.Z.** From A.B.C: Update menu. From ... or older: ...
3. **Update your plugins** on the web page: Plugins > Browse plugins > Show. (Only if they must be updated.
   Say why.)
4. **Check before your next session:**
   - **(A setting or a button that now does something else.)** Before, ...
   - If you come from ... or older: (a check of an older version that still counts)
   - [Everything that works differently](https://github.com/Xboarder56/eom3k-community-firmware/blob/main/doc/changes/X.Y.Z.md#what-works-differently)

### New
- Safety: ...
- ... (experimental, off by default)
  - **(The warning that belongs to it.)**
- [All new functions](https://github.com/Xboarder56/eom3k-community-firmware/blob/main/doc/changes/X.Y.Z.md#new)

### Improved
- ... (calculated)
- [All improvements](https://github.com/Xboarder56/eom3k-community-firmware/blob/main/doc/changes/X.Y.Z.md#improved)

### Fixed
- Safety: ... Before, ...
- ...
- [All fixes](https://github.com/Xboarder56/eom3k-community-firmware/blob/main/doc/changes/X.Y.Z.md#fixed)

### Not tested yet
- Tried on a device: only ... (say which build)
- **Everything else was tested on a computer only.**
- Not tried at all: ...

[Every change in full](https://github.com/Xboarder56/eom3k-community-firmware/blob/main/doc/changes/X.Y.Z.md).
If you write apps or plugins:
[what changed for you](https://github.com/Xboarder56/eom3k-community-firmware/blob/main/doc/changes/X.Y.Z.md#for-apps-and-scripts).
<!-- /release-notes -->
```

## Rules

1. **Always the same five headings, in this order.** A heading with nothing under it stays, with the line
   "Nothing in this version."
2. **One item, one line** (two at most): what a user sees or has to do, in the words the screen uses. Sizes in
   KB, cores, pins, times in milliseconds and names from the code belong on the details page.
3. **Each change stands once,** the most important first. A fix is under Fixed, also when it is about safety.
4. **At most eight lines under a heading.** The rest is behind the link that ends the list.
5. **Three marks, and no others. No emojis and no symbols.**
   - `Safety:` starts a line about the motor, STOP or the limit. These lines come first under their heading.
   - Round brackets at the end say how far to trust the item: (experimental), (off by default), (calculated),
     (not tried on a device).
   - Bold is only for what the reader has to do or has to know.
6. **A warning stands with its item, and is never cut to save room:** what goes on when a phone or a link is
   lost, what people nearby can do, when the STOP button does not work.
7. **"How to update" covers every older version,** so that someone who skips versions reads this page only:
   the way back first, then the way from each older version, then what to check. A check of an older version
   is repeated ("If you come from ...") for as long as it counts.
8. **Say how it was tested, in these words:** "tried on a device" (and which build), "tested on a computer",
   "calculated", "not tried on a device". Never "works" or "verified" for what only ran on a computer
   ([AGENTS.md](../AGENTS.md), "What only a device can prove").
9. **Links are full addresses,** as in the template. Only the block is published, so a link like
   `doc/UserGuide.md` or `#fixed` leads nowhere on the release page.
10. **Nothing private:** no names of people, no addresses of devices or networks, nothing about a session
    ([AGENTS.md](../AGENTS.md), "Do not commit").

## The details page

`doc/changes/X.Y.Z.md` has these parts, in this order. Leave out a part that is empty. The short page links to
the ones in bold by their names, so keep those names:

Installing and going back, What was tested, **Safety**, **What works differently**, **New**, **Improved**,
**Fixed**, Under the hood, **For apps and scripts**, For plugin authors, For developers.

"Under the hood" is for changes inside the firmware that nobody sees in normal use. Here an entry may be as
long as it needs, with its reasons, limits and numbers.

## Before the tag

1. Read the text as it will be published: `python3 tools/release_notes.py vX.Y.Z`. With `| wc -w` it counts
   the words: 2.1.3, a large version, has about 750.
2. Put the date into the heading in place of "unreleased".
3. Add the version to the table at the top of [CHANGELOG.md](../CHANGELOG.md).
