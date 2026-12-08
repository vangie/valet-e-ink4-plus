#!/bin/sh
# Build the on-desk test firmware into build-devtest/.
# Same sources and sdkconfig as the release build, plus sdkconfig.devtest
# (dev link on, touch-controller auto-upgrade off). The committed sdkconfig is
# not touched: the test build keeps its own copy inside the build directory.
# Extra arguments go to idf.py, e.g. -D VALET_TEST_PHONE_DIAGNOSTICS=ON.
#
# The overrides are passed as an extra defaults profile. The top-level
# CMakeLists syncs every defaults profile into the build's sdkconfig before
# Kconfig runs; lines appended to the end of a copied sdkconfig fall after the
# deprecated-options block and were dropped, leaving the dev link out (2026-12-08).
set -eu
cd "$(dirname "$0")/../.."
: "${IDF_PATH:?run '. ~/esp/valet-idf-v6.1/export.sh' first}"
mkdir -p build-devtest
[ -f build-devtest/sdkconfig ] || cp sdkconfig build-devtest/sdkconfig
exec idf.py -B build-devtest -D SDKCONFIG="$PWD/build-devtest/sdkconfig" \
    -D SDKCONFIG_DEFAULTS="$PWD/sdkconfig.devtest" "$@" build
