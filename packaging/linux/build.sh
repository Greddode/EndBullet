#!/bin/sh
# Builds the Linux release of EndBullet:
#
#     packaging/linux/build.sh [version]           (version: 0.1.0 or v0.1.0; default "dev")
#
# Writes into dist/:
#     EndBullet-<version>-linux-x86_64.tar.gz     the program folder, to unpack and run
#     EndBullet-plugin-<id>-<version>-<platform>.tar.gz   plugins of the store (JavaScript, Python, engine source)
#     endbullet_<version>_amd64.deb               for Debian, Ubuntu and their relatives
#     EndBullet-<version>-x86_64.AppImage         one file for any distribution (when
#                                                 appimagetool is installed, or APPIMAGETOOL names it)
# The Arch package is built from packaging/linux/arch/PKGBUILD with makepkg.
#
# Build on the oldest system the packages should run on (CI uses Ubuntu 22.04): the programs
# need that glibc or newer. Needs cmake, a C compiler, the X11, GL and PulseAudio development
# packages (README.md), tar, and dpkg-deb or ar for the .deb.
#
# The packages install the program folder (stage.sh) as /opt/endbullet, with /usr/bin/ebeditor,
# a menu entry and an icon.
set -eu

VERSION=${1:-dev}
VERSION=${VERSION#v}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
HERE=$ROOT/packaging/linux
WORK=${WORK:-$ROOT/build-release-linux}
DIST=${DIST:-$ROOT/dist}
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
NAME=EndBullet-$VERSION

mkdir -p "$WORK" "$DIST"

# RPATH $ORIGIN: the editor and the built-in game find libebengine.so next to them
cmake -S "$ROOT" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release -DEB_BUILD_TESTS=OFF \
    -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON -DCMAKE_INSTALL_RPATH='$ORIGIN'
cmake --build "$WORK/build" --target ebeditor -j "$JOBS"

# The program folder, and the tar.gz of it
rm -rf "$WORK/$NAME"
"$HERE/stage.sh" "$WORK/build" "$WORK/$NAME" "$VERSION"
TGZ=$DIST/$NAME-linux-x86_64.tar.gz
tar -C "$WORK" -czf "$TGZ" --owner=0 --group=0 "$NAME"
echo "Wrote $TGZ"
# The plugins of the store, not in the program folder: JavaScript, Python and the engine's source (engine/pluginstore.h)
"$ROOT/packaging/store/make-packages.sh" linux-x86_64 "$WORK/build/runtimes" "$VERSION" "$DIST"
"$ROOT/packaging/store/make-packages.sh" any - "$VERSION" "$DIST"

# The installed tree, as the .deb (and the PKGBUILD) lay it out
tree() {   # tree <root>
    mkdir -p "$1/opt" "$1/usr/bin" "$1/usr/share/applications" "$1/usr/share/icons/hicolor/scalable/apps" \
             "$1/usr/share/doc/endbullet"
    cp -a "$WORK/$NAME" "$1/opt/endbullet"
    ln -s /opt/endbullet/ebeditor "$1/usr/bin/ebeditor"
    cp "$HERE/endbullet-editor.desktop" "$1/usr/share/applications/"
    cp "$HERE/endbullet-editor.svg" "$1/usr/share/icons/hicolor/scalable/apps/"
    cp "$ROOT/LICENSE" "$1/usr/share/doc/endbullet/copyright"
}

# The .deb: Debian versions cannot hold '-' here (0.1.0-beta sorts after 0.1.0): '~' sorts before
DEBVER=$(echo "$VERSION" | tr '-' '~')
# The newest glibc the programs ask for
GLIBC=$(for f in "$WORK/$NAME/ebeditor" "$WORK/$NAME"/*.so "$WORK/$NAME/player/ebplayer"; do
            objdump -T "$f"; done | grep -o 'GLIBC_[0-9.]*' | sed 's/GLIBC_//' | sort -V | tail -n 1)
DEB=$DIST/endbullet_${VERSION}_amd64.deb
PKG=$WORK/deb
rm -rf "$PKG"
tree "$PKG"
mkdir -p "$PKG/DEBIAN"
cat > "$PKG/DEBIAN/control" <<CONTROL
Package: endbullet
Version: $DEBVER
Architecture: amd64
Maintainer: Greddode <191185444+Greddode@users.noreply.github.com>
Installed-Size: $(du -sk "$PKG" | cut -f1)
Depends: libc6 (>= $GLIBC), libx11-6, libxi6, libxcursor1, libgl1, libopengl0, libpulse0
Section: devel
Priority: optional
Homepage: https://github.com/Greddode/EndBullet
Description: EndBullet game engine and editor
 Make 3D games with scenes, terrain, physics and Lua scripts, play them in the
 editor and export them as programs that run on their own.
CONTROL
if command -v dpkg-deb >/dev/null 2>&1; then
    dpkg-deb --root-owner-group -Zxz --build "$PKG" "$DEB"
else
    # By hand: an ar archive of debian-binary, control.tar.xz and data.tar.xz, owned by root
    D=$WORK/deb-parts
    rm -rf "$D" && mkdir -p "$D"
    echo "2.0" > "$D/debian-binary"
    tar -C "$PKG/DEBIAN" --owner=0 --group=0 -cJf "$D/control.tar.xz" ./control
    tar -C "$PKG" --owner=0 --group=0 --exclude=./DEBIAN -cJf "$D/data.tar.xz" .
    rm -f "$DEB"
    (cd "$D" && ar rc "$DEB" debian-binary control.tar.xz data.tar.xz)
fi
echo "Wrote $DEB"

# The AppImage: the program folder with AppRun, the menu entry and the icon at its top
APPIMAGETOOL=${APPIMAGETOOL:-$(command -v appimagetool || true)}
APPDIR=$WORK/EndBullet.AppDir
rm -rf "$APPDIR"
cp -a "$WORK/$NAME" "$APPDIR"
cp "$HERE/AppRun" "$APPDIR/AppRun"
chmod +x "$APPDIR/AppRun"
cp "$HERE/endbullet-editor.desktop" "$HERE/endbullet-editor.svg" "$APPDIR/"
if [ -n "$APPIMAGETOOL" ]; then
    APPIMAGE=$DIST/$NAME-x86_64.AppImage
    ARCH=x86_64 $APPIMAGETOOL --no-appstream "$APPDIR" "$APPIMAGE"
    echo "Wrote $APPIMAGE"
else
    echo "warning: appimagetool not found: no AppImage (its folder is $APPDIR)" >&2
fi
