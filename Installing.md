# Installing

Download the files for the newest version from the [Releases page](https://github.com/Greddode/EndBullet/releases). Releases are built automatically from a version tag.

## Windows 10 and 11 (64-bit)

1. Download `EndBullet-<version>-windows-x64-setup.exe` and run it.
2. If your browser says the file isn't commonly downloaded, choose **Keep**.
3. If Windows shows **Windows protected your PC**, click **More info**, then **Run anyway**. The installer isn't code-signed yet.
4. Follow the installer. It installs for your account only, needs no administrator rights, and adds Start menu shortcuts.

**No installer wanted?** Unzip `EndBullet-<version>-windows-x64.zip` anywhere and run `ebeditor.exe`.

**Black window, wrong colours or very slow?** Start **EndBullet Editor (Direct3D)** from the Start menu (or `direct3d\ebeditor.exe` in the zip). It is the same editor drawing with Direct3D 11 instead of OpenGL.

To uninstall, use Windows Settings > Apps > Installed apps. Your projects are not touched.

## Linux (64-bit)

| System | File | Install |
|---|---|---|
| Debian, Ubuntu, Mint | `endbullet_<version>_amd64.deb` | `sudo apt install ./endbullet_<version>_amd64.deb` |
| Arch, Manjaro, EndeavourOS | `endbullet-<version>-1-x86_64.pkg.tar.zst` | `sudo pacman -U endbullet-<version>-1-x86_64.pkg.tar.zst` |
| Anything else | `EndBullet-<version>-x86_64.AppImage` | `chmod +x` it, then run it |

Or unpack `EndBullet-<version>-linux-x86_64.tar.gz` anywhere and run `ebeditor`.

The packages put the program in `/opt/endbullet`, add an `ebeditor` command, a menu entry and an icon. Uninstall with `sudo apt remove endbullet` or `sudo pacman -R endbullet`.

**Needs:** OpenGL 4.3, an X11 desktop (or Wayland with XWayland), and PulseAudio or PipeWire. Libraries used: libX11, libXi, libXcursor, libGL, libpulse.

## Where settings live

| | Linux | Windows |
|---|---|---|
| Settings, recent projects, `shortcuts.cfg` | `~/.config/endbullet/` | `%APPDATA%\EndBulletEditor\` |

Next: [[Getting Started]].
