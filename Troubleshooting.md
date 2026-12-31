# Troubleshooting

| Problem | Try |
|---|---|
| Black window, no picture, wrong colours or very slow (Windows) | Use **EndBullet Editor (Direct3D)** from the Start menu. |
| The editor closes right away (Linux) | Start `ebeditor` from a terminal and read what it prints. It needs OpenGL 4.3: `glxinfo -B` shows your version. |
| Windows says "protected your PC" | The program isn't code-signed yet. **More info**, then **Run anyway**. |
| Text or panels too small or large | Settings (Ctrl+,) > UI scale. |
| Layout is messed up | Close the editor and delete the settings file in `%APPDATA%\EndBulletEditor` (Windows) or `~/.config/endbullet` (Linux). Projects are not affected. |
| Lost work after a crash | Open the project again and choose **Recover**. |
| A script error | Open the Log (Ctrl+Shift+L) and click the line to see the full traceback. |
| A file shows a placeholder | The asset it points to is missing. Restore the file or pick another. |
| A shortcut does nothing | Check `shortcuts.cfg`, then **Edit > Reload shortcuts**. |

Still stuck? [Open an issue](https://github.com/Greddode/EndBullet/issues) with the details listed on [[Contributing]].
