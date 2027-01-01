#!/bin/sh
# Packages release/OpenXcom3D-<version>-macos/ (OpenXcom3D.app with the docs next to it) and its
# .zip from the macOS build in build-macos (tools/macos: build_libs.sh, configure.sh,
# then cmake --build there). The app runs as it is on macOS 11 and newer, Apple silicon and
# Intel: only the original games' data is needed. It's signed ad hoc, not by Apple: macOS asks
# once before opening it (README-macOS.txt says how).
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
# the version: the mod's (mod/OpenXcom3D/metadata.yml)
. "$ROOT/tools/sdl3.sh"
VERSION=$(sed -n 's/^version: *//p' "$ROOT/mod/OpenXcom3D/metadata.yml")
[ -n "$VERSION" ] || { echo "no mod/OpenXcom3D/metadata.yml"; exit 1; }
NAME=OpenXcom3D-$VERSION$SDL_SUFFIX-macos
R="$ROOT/release/$NAME"
APP="$R/OpenXcom3D.app"
C="$APP/Contents"
B="$ROOT/build-macos"
[ -x "$B/bin/openxcom" ] || { echo "build build-macos first (see tools/macos/configure.sh)"; exit 1; }
# Hosted Macs may lack accelerated OpenGL. Check both filter routes here.
# Run check_iso_display.py with --presentation on hardware for IOSurface.
python3 "$ROOT/tools/ci/check_iso_display.py" "$B" --filters
rm -rf "$R"
mkdir -p "$C/MacOS" "$C/Frameworks" "$C/Resources/data" "$C/Resources/mods" "$R/licenses"
mkdir -p "$R/docs"
cp "$ROOT/docs/CONTROLLERS.md" "$R/docs/"

# The game loads one SDL3 runtime from the app.
cp "$B/bin/openxcom" "$C/MacOS/openxcom"
for lib in $SDL_DYLIBS; do
    cp "$B/lib/$lib" "$C/Frameworks/$lib"
    install_name_tool -id "@rpath/$lib" "$C/Frameworks/$lib"
done
chmod 755 "$C/MacOS/openxcom" "$C"/Frameworks/*.dylib
# (the build's own library paths go, the app's Frameworks folder comes in)
for path in $(otool -l "$C/MacOS/openxcom" | awk '$1 == "cmd" && $2 == "LC_RPATH" { getline; getline; print $2 }' | sort -u); do
	install_name_tool -delete_rpath "$path" "$C/MacOS/openxcom"
done
install_name_tool -add_rpath @executable_path/../Frameworks "$C/MacOS/openxcom"

# The starter the app opens (it finds the games' data and hands the game its folders), OXCE's
# data, the mod, the starting options and the icon
cp "$ROOT/tools/macos/play.sh" "$C/MacOS/openxcom3d"
chmod 755 "$C/MacOS/openxcom3d"
cp -R "$B/bin/common" "$B/bin/standard" "$C/Resources/data/"
cp -R "$ROOT/mod/OpenXcom3D" "$C/Resources/mods/OpenXcom3D"
cp "$ROOT/res/mac/AppIcon.icns" "$C/Resources/AppIcon.icns"
cat > "$C/Resources/options.cfg" <<'CFG'
mods:
  - active: true
    id: xcom1
  - active: false
    id: xcom2
  - active: true
    id: OpenXcom3D
options:
  displayWidth: 1280
  displayHeight: 800
  fullscreen: false
  keepAspectRatio: true
  battlescapeScale: 4
  geoscapeScale: 4
  FPS: 60
CFG
cat > "$C/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleDevelopmentRegion</key><string>en</string>
	<key>CFBundleDisplayName</key><string>OpenXcom3D</string>
	<key>CFBundleExecutable</key><string>openxcom3d</string>
	<key>CFBundleIconFile</key><string>AppIcon</string>
	<key>CFBundleIdentifier</key><string>io.github.b0realis.openxcom3d</string>
	<key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
	<key>CFBundleName</key><string>OpenXcom3D</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>CFBundleShortVersionString</key><string>$VERSION</string>
	<key>CFBundleVersion</key><string>$VERSION</string>
	<key>LSApplicationCategoryType</key><string>public.app-category.strategy-games</string>
	<key>LSMinimumSystemVersion</key><string>11.0</string>
	<key>NSPrincipalClass</key><string>NSApplication</string>
</dict>
</plist>
PLIST

# Signed ad hoc, the libraries first, then the game, then the app (Apple silicon runs nothing
# unsigned, and the paths changed above undid the linker's own signature)
codesign --force --sign - "$C"/Frameworks/*.dylib
codesign --force --sign - "$C/MacOS/openxcom"
codesign --force --sign - "$APP"
sh "$ROOT/tools/macos/check.sh" "$APP"

# Next to the app: how to open it and where the games' data goes, the docs and the licences
# (all allow this; the game itself is GPL 3, see LICENSE.txt)
cp "$ROOT/tools/macos/README-macOS.txt" "$ROOT/README.md" "$ROOT/OpenXcom3D_manual.md" "$ROOT/docs/logo/openxcom3d_logo.png" "$R/"
sh "$ROOT/tools/engine_patch.sh" > "$R/openxcom3d.patch"
cp "$ROOT/LICENSE.txt" "$R/LICENSE.txt"
copy_sdl_licenses "$B" "$R/licenses"
sh "$ROOT/tools/macos/package_launchers.sh" "$R"
# the zip, made by ditto (it keeps the app's signature and its starter's permissions)
rm -f "$ROOT/release/$NAME.zip"
(cd "$ROOT/release" && ditto -c -k --keepParent "$NAME" "$NAME.zip")
echo "release: $R ($(du -sh "$R" | cut -f1)), zip: $ROOT/release/$NAME.zip ($(du -sh "$ROOT/release/$NAME.zip" | cut -f1))"
