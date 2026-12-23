#!/usr/bin/env python3
"""Write a device update feed into a copy of the gh-pages site.

Two channels share the site:
  stable  <pages>/             version.txt + index.html, the image in firmware/; only releases
  test    <pages>/test/        version.txt + index.html + the image; test builds and releases

The feed is the JSON the device's remote_update_url points at:
  {"version", "date", "assets": [{"role": "image", "name", "url"}]}

The image lies on the same site, so that a device gets it over the connection to one server: a
release asset is behind a redirect to a second one, 6 to 7 seconds before the first byte. The image
the channel offered before stays too, for a device that has read the old feed (GitHub lets it be
cached for 10 minutes); older ones go, so the site does not grow.

Only the files of the chosen channel are replaced; the other channel is left as it is.

A channel only moves forward: the new version must sort strictly above the one already published
(SemVer precedence, as the device's lib/semver compares, build metadata ignored). Otherwise nothing
is written and the exit code is 3, so a re-run of an old build, a branch behind the latest tag, or
tags published out of order can never offer devices an older build. Set FEED_FORCE=1 to publish an
older version on purpose (a rollback).

Usage:
  make_feed.py <pages-dir> stable <version> <image-url> [<image-file-to-host>]
  make_feed.py <pages-dir> test   <version> <image-url> [<image-file-to-host>]
"""
import datetime
import json
import os
import re
import shutil
import sys

NOT_NEWER = 3
IMAGE = re.compile(r"^eom3k-firmware-[0-9A-Za-z.+-]+\.bin$")
SEMVER = re.compile(r"^(\d+)\.(\d+)\.(\d+)(?:-([0-9A-Za-z.-]+))?(?:\+[0-9A-Za-z.-]+)?$")


def _key(version):
    m = SEMVER.match(version.strip())
    if not m:
        sys.exit("not a SemVer version: %r" % version)
    return [int(m.group(1)), int(m.group(2)), int(m.group(3))], m.group(4)


def compare(a, b):
    """-1, 0 or 1 by SemVer precedence (build metadata ignored), matching lib/semver."""
    (core_a, pre_a), (core_b, pre_b) = _key(a), _key(b)
    if core_a != core_b:
        return -1 if core_a < core_b else 1
    if pre_a == pre_b:
        return 0
    if pre_a is None:  # a release sorts above its prereleases
        return 1
    if pre_b is None:
        return -1
    xs, ys = pre_a.split("."), pre_b.split(".")
    for x, y in zip(xs, ys):
        if x == y:
            continue
        if x.isdigit() and y.isdigit():
            return -1 if int(x) < int(y) else 1
        if x.isdigit() != y.isdigit():  # numeric identifiers sort below alphanumeric ones
            return -1 if x.isdigit() else 1
        return -1 if x < y else 1
    if len(xs) == len(ys):
        return 0
    return -1 if len(xs) < len(ys) else 1


def published_version(directory):
    try:
        with open(os.path.join(directory, "version.txt")) as f:
            current = f.read().strip()
    except FileNotFoundError:
        return None
    if current and not SEMVER.match(current):
        # Never let a damaged feed block every future publish.
        print("ignoring unreadable published version %r" % current, file=sys.stderr)
        return None
    return current or None


def write_feed(directory, version, name, url):
    os.makedirs(directory, exist_ok=True)
    feed = {
        "version": version,
        "date": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "assets": [{"role": "image", "name": name, "url": url}],
    }
    with open(os.path.join(directory, "version.txt"), "w") as f:
        f.write(version)
    with open(os.path.join(directory, "index.html"), "w") as f:
        json.dump(feed, f, separators=(",", ":"))


def offered_image(directory, images):
    """The file name of the image the channel offers now, if it lies in `images`; else None."""
    try:
        with open(os.path.join(directory, "index.html")) as f:
            name = json.load(f)["assets"][0]["name"]
    except (OSError, ValueError, KeyError, IndexError, TypeError):
        return None
    if not isinstance(name, str) or not IMAGE.match(name):
        return None
    return name if os.path.isfile(os.path.join(images, name)) else None


def host_image(images, image, name, keep):
    """Put `image` into `images` as `name`; of the others only `keep` stays."""
    if os.path.isdir(images):
        for old in os.listdir(images):
            if IMAGE.match(old) and old not in (name, keep):
                os.remove(os.path.join(images, old))
    if image:
        if not IMAGE.match(name):
            sys.exit("not a firmware image's name: %r" % name)
        os.makedirs(images, exist_ok=True)
        shutil.copyfile(image, os.path.join(images, name))


def main():
    if len(sys.argv) not in (5, 6) or sys.argv[2] not in ("stable", "test"):
        sys.exit(__doc__)
    pages, channel, version, url = sys.argv[1:5]
    image = sys.argv[5] if len(sys.argv) == 6 else None
    name = url.rsplit("/", 1)[-1]
    _key(version)  # reject a malformed version before touching anything

    channel_dir = pages if channel == "stable" else os.path.join(pages, "test")
    current = published_version(channel_dir)
    if current and compare(version, current) <= 0 and os.environ.get("FEED_FORCE") != "1":
        print(
            "%s feed already has %s; %s is not newer, so nothing was published "
            "(FEED_FORCE=1 to roll back on purpose)." % (channel, current, version),
            file=sys.stderr,
        )
        sys.exit(NOT_NEWER)

    images = os.path.join(pages, "firmware") if channel == "stable" else channel_dir
    keep = offered_image(channel_dir, images)
    if channel == "stable":
        host_image(images, image, name, keep)
        write_feed(pages, version, name, url)
    else:
        # Everything else of the channel goes (nothing but its feed and images belongs there).
        previous = None
        if keep:
            with open(os.path.join(images, keep), "rb") as f:
                previous = f.read()
        shutil.rmtree(channel_dir, ignore_errors=True)
        os.makedirs(channel_dir)
        if previous is not None:
            with open(os.path.join(images, keep), "wb") as f:
                f.write(previous)
        host_image(images, image, name, keep)
        write_feed(channel_dir, version, name, url)

    open(os.path.join(pages, ".nojekyll"), "a").close()
    print("%s feed: %s -> %s" % (channel, version, url))


if __name__ == "__main__":
    main()
