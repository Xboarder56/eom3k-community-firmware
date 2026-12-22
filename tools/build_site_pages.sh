#!/bin/sh
# Build the project's web pages but the replay (tools/replay/web/build.py) as they lie on GitHub Pages:
#   <out>/start/index.html, <out>/phone/index.html and <out>/phone/test/index.html
# Usage: tools/build_site_pages.sh <firmware version the pages belong to> <out folder>
# tools/publish_site_page.sh publishes one of them. doc/Building.md, "The project's web pages".
set -eu
version="$1"
out="$2"
root="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$out/start" "$out/phone/test"
cp "$root/web/start/index.html" "$out/start/index.html"
python3 "$root/web/ui/build_page.py" --pages --version "$version" --out "$out/phone/index.html"
python3 "$root/web/ui/build_page.py" --pages --version "$version" --test --out "$out/phone/test/index.html"
