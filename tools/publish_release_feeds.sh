#!/bin/sh
# Point the device update feeds at a release's image (release.yml, update-feed job).
#
# Usage (CI): GH_TOKEN=... tools/publish_release_feeds.sh <tag> <owner/repo> <image>
#
# A final release (v2.1.3) goes to both channels: stable (the site root) and test, so testers move
# to it too. A prerelease (any tag with a "-", such as v2.1.3-rc.1; the same test as the release
# job's --prerelease) goes to the test channel only: stable devices never get a release candidate.
# <image> is the release asset eom3k-firmware-<version>.bin (the name the release job gives it). A copy
# goes on the site beside the feed, and the feed names that one (tools/make_feed.py says why).
#
# Exit 3 from tools/publish_pages.sh means that channel already offers this or a newer version (a
# test build made after this tag, or a newer tag that finished first); it is left as it is and the
# script goes on. Any other failure stops the script with that exit code, so a feed that could not
# be updated fails the job.
set -eu

if [ "$#" -ne 3 ]; then
    echo "usage: $0 <tag> <owner/repo> <image>" >&2
    exit 2
fi
tag="$1"
repository="$2"
file="$3"
here="$(cd "$(dirname "$0")" && pwd)"

version="${tag#v}"
image="eom3k-firmware-${version}.bin"
if [ "$(basename "$file")" != "$image" ] || [ ! -s "$file" ]; then
    echo "$file is not the image of $tag ($image)" >&2
    exit 2
fi
owner=$(printf '%s' "${repository%%/*}" | tr '[:upper:]' '[:lower:]')
site="https://${owner}.github.io/${repository#*/}"

case "$tag" in
    *-*) channels="test" ;;
    *) channels="stable test" ;;
esac

for channel in $channels; do
    status=0
    case "$channel" in
        stable) url="${site}/firmware/${image}" ;;
        *) url="${site}/test/${image}" ;;
    esac
    GITHUB_REPOSITORY="$repository" "$here/publish_pages.sh" "Update ${channel} feed: ${tag}" \
        "$channel" "$version" "$url" "$file" || status=$?
    if [ "$status" -eq 3 ]; then
        echo "::notice::${channel} feed already offers a newer version; left unchanged."
    elif [ "$status" -ne 0 ]; then
        exit "$status"
    fi
done
case "$channels" in
    test) echo "Prerelease ${tag}: test channel only; the stable feed was not touched." ;;
esac
