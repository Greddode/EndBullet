EndBullet Editor @VERSION@. Start with **EndBullet-Getting-Started.pdf** (Windows) or the Getting Started guide inside the Linux packages: it covers installing, your first project, Lua scripts and exporting a game.

### Windows 10 and 11 (64-bit)
Download `EndBullet-@VERSION@-windows-x64-setup.exe` and run it.

**"Windows protected your PC"?** The installer is not code-signed yet, so Windows SmartScreen warns about it. Click **More info**, then **Run anyway**. If your browser says the file isn't commonly downloaded, choose **Keep**.

No installer wanted? Unzip `EndBullet-@VERSION@-windows-x64.zip` anywhere and run `ebeditor.exe`. If the editor shows a black window, wrong colours or runs slowly, use **EndBullet Editor (Direct3D)** from the Start menu (or `direct3d\ebeditor.exe` in the zip).

### Linux (64-bit)
| System | Download | Install |
|---|---|---|
| Debian, Ubuntu, Mint | `endbullet_@VERSION@_amd64.deb` | `sudo apt install ./endbullet_@VERSION@_amd64.deb` |
| Arch, Manjaro, EndeavourOS | `endbullet-@PKGVER@-1-x86_64.pkg.tar.zst` | `sudo pacman -U endbullet-@PKGVER@-1-x86_64.pkg.tar.zst` |
| Any other | `EndBullet-@VERSION@-x86_64.AppImage` | `chmod +x` it, then run it |

Or unpack `EndBullet-@VERSION@-linux-x86_64.tar.gz` anywhere and run `ebeditor`. Needs OpenGL 4.3.
