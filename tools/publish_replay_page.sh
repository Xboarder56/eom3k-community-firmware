#!/bin/sh
# Put the replay web page (tools/replay/web, doc/Replay.md) on gh-pages in its own folder, next to
# the update feeds, which are left exactly as they are.
#
# Usage (CI): GH_TOKEN=... GITHUB_REPOSITORY=owner/repo \
#   tools/publish_replay_page.sh "<commit message>" <the built index.html> [folder, default: replay]
#
# The folder is one or two names (replay, replay/test): the stable release's page is replay/, the
# test channel's replay/test/. Only <folder>/index.html is written, so publishing replay/ keeps
# replay/test/ and the other way round.
#
# The update feeds are the site's root (version.txt, index.html) and test/ (tools/make_feed.py).
# This script changes one file and nothing else:
#   - the folder may not be in "test" (the test channel; make_feed.py empties it);
#   - every other file of the site is compared before and after, and nothing is published if any
#     of them differs;
#   - gh-pages must exist already: the first feed creates the site, not this script.
#
# It publishes the way publish_pages.sh does, so the two can run at the same time: the site is
# read, republished as a single commit, and pushed only if gh-pages is still the commit that was
# read (--force-with-lease). If a feed was published in between, this starts over from the new
# site. The feed's publisher keeps this folder for the same reason: it republishes every file it
# does not change.
set -eu
# Plain byte order: in other locales "[a-z]" below would also match capitals.
LC_ALL=C
export LC_ALL

message="$1"
page="$2"
folder="${3-replay}"

case "$folder" in
    "" | /* | test | test/* | .* | */ | */.* | *//* | */*/* | *[!a-z0-9/-]*)
        echo "Folder \"$folder\": one or two names of lower-case letters, digits and \"-\" (replay, replay/test); not in \"test\" (the test update channel)." >&2
        exit 1
        ;;
esac
if [ ! -s "$page" ] || ! grep -q "connect-src 'none'" "$page"; then
    echo "$page is not the built replay page (tools/replay/web/build.py)." >&2
    exit 1
fi
page="$(cd "$(dirname "$page")" && pwd)/$(basename "$page")"

# PAGES_REMOTE overrides the destination (local dry runs).
remote="${PAGES_REMOTE:-https://x-access-token:${GH_TOKEN:-}@github.com/${GITHUB_REPOSITORY:-}.git}"
attempts=10

# Every other file of the site, with a checksum: must read the same before and after.
others() {
    (cd "$1" && find . -type f ! -path "./$folder/index.html" -exec cksum {} + | sort -k 3)
}

attempt=1
while :; do
    work=$(mktemp -d)

    status=0
    git ls-remote --exit-code "$remote" refs/heads/gh-pages >/dev/null || status=$?
    if [ "$status" -eq 2 ]; then
        echo "gh-pages does not exist yet: the update feed creates the site (a release or a test build). Nothing published." >&2
        exit 1
    elif [ "$status" -ne 0 ]; then
        echo "Cannot reach gh-pages (git ls-remote exit $status); nothing published." >&2
        exit 1
    fi
    git clone -q --depth 1 --branch gh-pages "$remote" "$work/pages"
    expected=$(git -C "$work/pages" rev-parse HEAD)
    rm -rf "$work/pages/.git"

    before=$(others "$work/pages")
    if [ -f "$work/pages/$folder/index.html" ] && cmp -s "$page" "$work/pages/$folder/index.html"; then
        echo "$folder/ already holds this page; nothing to publish."
        exit 0
    fi
    if [ -e "$work/pages/$folder" ] && [ ! -d "$work/pages/$folder" ]; then
        echo "$folder exists on the site and is not a folder; nothing published." >&2
        exit 1
    fi
    mkdir -p "$work/pages/$folder"
    cp "$page" "$work/pages/$folder/index.html"
    after=$(others "$work/pages")
    if [ "$before" != "$after" ] || [ -z "$before" ]; then
        echo "Files other than $folder/index.html would change, or the site has no update feed; nothing published." >&2
        exit 1
    fi

    cd "$work/pages"
    git init -q -b gh-pages
    git config user.name "github-actions[bot]"
    git config user.email "41898299+github-actions[bot]@users.noreply.github.com"
    git add -A
    git commit -q -m "$message"
    if git push -q --force-with-lease="refs/heads/gh-pages:$expected" "$remote" HEAD:refs/heads/gh-pages
    then
        echo "Published $folder/index.html ($(wc -c < "$page" | tr -d ' ') bytes); $(printf '%s\n' "$before" | wc -l | tr -d ' ') other file(s) unchanged."
        exit 0
    fi
    cd - >/dev/null

    if [ "$attempt" -ge "$attempts" ]; then
        echo "gh-pages kept changing; gave up after $attempts attempts. Nothing published." >&2
        exit 1
    fi
    echo "gh-pages changed while publishing; retrying from the new site ($attempt/$attempts)." >&2
    attempt=$((attempt + 1))
    sleep $((attempt * 2))
done
