#!/bin/bash
# Check that the ESP-IDF 6.1 HAL pin in platformio.ini still matches its tag on eom-hal-dist.
#
# Usage (CI, from the project folder): tools/hal_tag_check.sh
#
# [idf61] hal pins eom-hal-dist to a commit; hal_tag is the release that commit is. A tag can be
# moved or deleted, a commit cannot, so the build uses the commit and this check fails when the tag
# is gone, names another commit, or eom-hal-dist cannot be reached. Used by build.yml (the weekly
# run notices a tag that went away), test-build.yml and release.yml (a release never builds against
# a pin whose tag moved).
set -eu

url=$(sed -n 's/^hal = eom-hal-dist=\(.*\)#\(.*\)$/\1/p' platformio.ini)
sha=$(sed -n 's/^hal = eom-hal-dist=\(.*\)#\(.*\)$/\2/p' platformio.ini)
tag=$(sed -n 's/^hal_tag = \(.*\)$/\1/p' platformio.ini)
if [ -z "$url" ] || [ -z "$sha" ] || [ -z "$tag" ]; then
  echo "::error::no eom-hal-dist commit or tag in platformio.ini ([idf61] hal, hal_tag)"
  exit 1
fi
# --exit-code: 2 when the remote answers without the ref; anything else is a failure to
# reach it (network, authentication, a renamed repository).
rc=0
refs=$(git ls-remote --exit-code --tags "$url" "refs/tags/$tag" "refs/tags/$tag^{}") || rc=$?
if [ "$rc" -eq 2 ]; then
  echo "::error::eom-hal-dist tag '$tag' not found: the ESP-IDF 6.1 build cannot get its HAL"
  exit 1
elif [ "$rc" -ne 0 ]; then
  echo "::error::could not reach eom-hal-dist ($url, git ls-remote exit $rc)"
  exit 1
fi
# The commit the tag names: the peeled entry (^{}) of an annotated tag, else the tag's own.
tagged=$(echo "$refs" | awk -v t="refs/tags/$tag^{}" '$2 == t {print $1}')
[ -n "$tagged" ] || tagged=$(echo "$refs" | awk -v t="refs/tags/$tag" '$2 == t {print $1}')
if [ "$tagged" != "$sha" ]; then
  echo "::error::eom-hal-dist tag '$tag' names $tagged, platformio.ini pins $sha"
  exit 1
fi
echo "HAL $tag = $sha"
