#!/bin/sh
# Build the project's web pages but the replay (tools/replay/web/build.py) as they lie on GitHub Pages:
#   <out>/start/index.html, <out>/phone/index.html and <out>/phone/test/index.html
# Usage: tools/build_site_pages.sh <firmware version the pages belong to> <out folder> [<copy of the site>]
# The copy of the site (a checkout of gh-pages) tells the home page which stable and which beta version are
# out (web/start/build.py). Without it the version given is the stable one and must be a final release.
# tools/publish_site_page.sh publishes one of them. doc/Building.md, "The project's web pages".
set -eu
version="$1"
out="$2"
site="${3-}"
root="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$out/start" "$out/phone/test"
python3 "$root/web/start/build.py" --version "$version" ${site:+--site "$site"} --out "$out/start/index.html"
python3 "$root/web/ui/build_page.py" --pages --version "$version" --out "$out/phone/index.html"
python3 "$root/web/ui/build_page.py" --pages --version "$version" --test --out "$out/phone/test/index.html"
