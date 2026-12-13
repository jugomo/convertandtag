#!/usr/bin/env bash
# Genera dist/ConvertAndTag.app autocontenido y dist/ConvertAndTag-<versión>-macOS.dmg
# Uso: scripts/package-macos.sh [carpeta-build]   (por defecto: build)
set -euo pipefail

cd "$(dirname "$0")/.."
BUILD="${1:-build}"
QT_BIN="$(dirname "$(command -v qmake6 || command -v qmake || echo /opt/homebrew/opt/qt/bin/qmake)")"
MACDEPLOYQT="${MACDEPLOYQT:-$QT_BIN/macdeployqt}"
[ -x "$MACDEPLOYQT" ] || MACDEPLOYQT=/opt/homebrew/opt/qt/bin/macdeployqt
VERSION="$(sed -n 's/^ *VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt | head -1)"
APP=dist/ConvertAndTag.app
# Architecture label from the binary itself: arm64, x86_64 or universal
ARCHS="$(lipo -archs "$BUILD/ConvertAndTag.app/Contents/MacOS/ConvertAndTag")"
case "$ARCHS" in
    *arm64*x86_64*|*x86_64*arm64*) ARCH=universal ;;
    *) ARCH="$ARCHS" ;;
esac

rm -rf dist && mkdir -p dist
cp -R "$BUILD/ConvertAndTag.app" "$APP"
if [ -x "$BUILD/convertandtag-cli" ]; then
    cp "$BUILD/convertandtag-cli" "$APP/Contents/MacOS/"
fi

"$MACDEPLOYQT" "$APP" -executable="$APP/Contents/MacOS/convertandtag-cli" 2>&1 \
    | grep -v -E "QtVirtualKeyboard|^ERROR:  using" || true

# Plugins que no necesita una app de widgets (y que arrastran QtQuick/QtQml).
rm -rf "$APP/Contents/PlugIns/platforminputcontexts"

# Quita frameworks/dylibs que ya no referencia ningún binario del bundle.
binaries() {
    find "$APP/Contents/MacOS" "$APP/Contents/PlugIns" -type f
    find "$APP/Contents/Frameworks" -type f \( -name "*.dylib" -o -path "*/Versions/A/*" \) ! -name "*.plist" ! -path "*/Resources/*"
}
while :; do
    # otool -L incluye el install name de la propia librería: lo excluimos.
    # Universal binaries print one "file (architecture …):" header per slice; only the
    # indented lines are dependencies.
    refs="$(binaries | while read -r f; do
                self="$(otool -D "$f" 2>/dev/null | grep -v ':$' | head -1)"
                otool -L "$f" 2>/dev/null | grep -E '^[[:space:]]' | awk '{print $1}' | grep -vxF "${self:-//}"
            done | sed 's#.*/##' | sort -u)"
    removed=0
    for item in "$APP"/Contents/Frameworks/*; do
        name="$(basename "$item")"
        lib="${name%.framework}"
        if ! grep -qx "$lib" <<<"$refs"; then
            rm -rf "$item"; removed=1; echo "  quitado: $name"
        fi
    done
    [ $removed = 0 ] && break
done

# Firma ad-hoc (para distribuir fuera del equipo hace falta un Developer ID).
codesign --force --deep --sign - "$APP"

DMG="dist/ConvertAndTag-$VERSION-macOS-$ARCH.dmg"
STAGE="$(mktemp -d)"
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
hdiutil create -volname "ConvertAndTag" -srcfolder "$STAGE" -ov -format UDZO "$DMG" >/dev/null
rm -rf "$STAGE"

echo "App: $APP ($(du -sh "$APP" | cut -f1))"
echo "DMG: $DMG ($(du -sh "$DMG" | cut -f1))"
