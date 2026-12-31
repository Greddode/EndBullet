# Packaging and Releases

## Windows

`packaging/windows/build.sh <version>` cross-compiles the editor on Linux with MinGW-w64 (an OpenGL build, and a Direct3D 11 one in `direct3d/`) and writes into `dist/`:

- a zip of the program folder
- an installer (needs NSIS's `makensis`), which installs for the current user with Start menu shortcuts and an uninstaller
- the Getting Started guide as a PDF (needs Chrome, Chromium or LibreOffice)

## Linux

`packaging/linux/build.sh <version>` builds a Release and writes into `dist/`: a tar.gz, a `.deb`, and an AppImage (needs `appimagetool`). The packages install to `/opt/endbullet` with an `ebeditor` command, menu entry and icon.

`packaging/linux/arch/PKGBUILD` builds the Arch package from a tagged release's source and is ready for the AUR.

## Releases

Pushing a tag such as `v0.1.0` runs `.github/workflows/release.yml`. It builds the Windows and Linux files above, installs the Linux packages to export a small project with them, and attaches everything to a **draft** GitHub Release. Review it, then publish. The text comes from `packaging/release-notes.md`.

## Continuous integration

`.github/workflows/ci.yml` builds Debug and Release and runs the tests on Linux (GCC and Clang), Windows with MSVC (OpenGL and Direct3D 11), and Windows with MinGW-w64 (OpenGL and Direct3D 11). Warnings are errors in every job.
