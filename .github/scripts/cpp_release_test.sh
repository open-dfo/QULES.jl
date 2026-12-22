#!/bin/bash
# Test qules-cpp.zip with the release digests as a consumer project, with the
# platform's default compiler (MSVC on Windows). The release does not exist
# yet, so the platform's bundle archive is put where the package would download
# it: it is then checked against its SHA-256 and unpacked as after a download.
#   bash .github/scripts/cpp_release_test.sh PLATFORM DIST_DIRECTORY
set -euo pipefail

platform=$1
dist=$(cd "$2" && pwd)
build=$(mktemp -d)
if [[ "$(uname -s)" != Linux && "$(uname -s)" != Darwin ]]; then
    dist=$(cygpath -m "$dist"); build=$(cygpath -m "$build")
fi

mkdir -p "$build/_deps"
cp "$dist/qules-bundle-$platform.zip" "$build/_deps/qules-bundle.zip"
cmake -S bindings/tests -B "$build" -DCMAKE_BUILD_TYPE=Release \
    -DQULES_PACKAGE="$dist/qules-cpp.zip"
cmake --build "$build" --config Release
ctest --test-dir "$build" -C Release --output-on-failure -E '^test_stress'
# The stress tests take far longer than the rest, so they run at the same time.
# Only they overlap: the tests above have already loaded the shared bundle,
# which creates its library symlinks on Linux and macOS.
ctest --test-dir "$build" -C Release --output-on-failure -R '^test_stress' -j2
