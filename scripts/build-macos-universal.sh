#!/usr/bin/env bash
# Builds ConvertAndTag as a universal macOS app (Apple Silicon + Intel) for macOS 12+
# and packages it into dist/ConvertAndTag-<version>-macOS-universal.dmg
#
# Requirements:
#   - Official Qt 6 for macOS (universal), e.g. installed with aqtinstall:
#       aqt install-qt mac desktop 6.9.2 clang_64 -O ~/Qt
#   - vcpkg (https://vcpkg.io), with VCPKG_ROOT pointing to it
#   - Homebrew autoconf, automake and libtool (needed to build LAME)
#
# Usage: QT_DIR=~/Qt/6.9.2/macos VCPKG_ROOT=~/vcpkg scripts/build-macos-universal.sh
set -euo pipefail

cd "$(dirname "$0")/.."
ROOT="$PWD"
QT_DIR="${QT_DIR:?Set QT_DIR to the official Qt for macOS, e.g. ~/Qt/6.9.2/macos}"
VCPKG_ROOT="${VCPKG_ROOT:?Set VCPKG_ROOT to your vcpkg checkout}"
OUT="$ROOT/build-universal"
DEPS="$OUT/deps"
MIN_MACOS=12.0

# 1. Dependencies for each architecture (dynamic, macOS 12+)
for arch in arm64 x64; do
    echo "==> vcpkg: $arch"
    "$VCPKG_ROOT/vcpkg" install \
        --x-manifest-root="$ROOT" \
        --x-install-root="$OUT/vcpkg-$arch" \
        --triplet "$arch-osx-cat" \
        --overlay-triplets="$ROOT/cmake/triplets" \
        --no-print-usage
done

# 2. Merge both into universal binaries
echo "==> lipo: universal libraries"
rm -rf "$DEPS"
cp -a "$OUT/vcpkg-arm64/arm64-osx-cat" "$DEPS"
find "$DEPS/lib" -maxdepth 1 -name "*.dylib" -type f | while read -r lib; do
    name="$(basename "$lib")"
    lipo -create "$OUT/vcpkg-arm64/arm64-osx-cat/lib/$name" \
                 "$OUT/vcpkg-x64/x64-osx-cat/lib/$name" \
         -output "$lib"
done
# vcpkg's own paths inside the pkg-config files point to the arm64 tree
find "$DEPS" -name "*.pc" -exec sed -i '' "s#$OUT/vcpkg-arm64/arm64-osx-cat#$DEPS#g" {} +

# 3. Universal app
echo "==> cmake: universal build"
cmake -S "$ROOT" -B "$OUT/app" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$MIN_MACOS" \
    -DCMAKE_PREFIX_PATH="$QT_DIR;$DEPS" \
    -DCMAKE_IGNORE_PREFIX_PATH="/opt/homebrew;/usr/local"
cmake --build "$OUT/app"

# 4. .app + .dmg
MACDEPLOYQT="$QT_DIR/bin/macdeployqt" "$ROOT/scripts/package-macos.sh" "$OUT/app"
