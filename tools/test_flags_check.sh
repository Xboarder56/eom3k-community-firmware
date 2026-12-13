#!/bin/bash
# Fail if a release or test-channel build could define a bench-test macro (EOM_<NAME>_TEST:
# EOM_ADC_FAULT_TEST, EOM_BOND_PURGE_TEST, EOM_PANIC_TEST, ...). Each of those makes a build that
# misbehaves on purpose (simulated sensor faults, planted bonds, a crash on request) and is only
# for a bench unit, set by hand with PLATFORMIO_BUILD_FLAGS (doc/IDF61.md).
#
# Usage (CI, from the project folder, before the build): tools/test_flags_check.sh
#
# Looks where the flags of a CI build come from: platformio.ini (every env, as one may extend
# another), the scripts that print flags (bin/pio), the workflows, and the environment variables
# PlatformIO reads. Used by release.yml and test-build.yml.
set -eu

# A -D (or a name on its own line of build_flags) of EOM_..._TEST. The pattern does not match its
# own text below, so this file and a workflow that names it are not reported.
pattern='EOM_[A-Z0-9_]+_TEST'
found=0

if grep -nE "$pattern" platformio.ini bin/pio/*.py .github/workflows/*.yml; then
  found=1
fi
for var in PLATFORMIO_BUILD_FLAGS PLATFORMIO_SRC_BUILD_FLAGS; do
  value="${!var:-}"
  if printf '%s' "$value" | grep -qE "$pattern"; then
    echo "$var=$value"
    found=1
  fi
done

if [ "$found" -ne 0 ]; then
  echo "::error::a bench-test macro (EOM_..._TEST) is set for this build: never in a release or test-channel image"
  exit 1
fi
echo "No bench-test macro (EOM_..._TEST) in the build flags"
