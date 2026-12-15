TextSuggest 5.0.0 is a rewrite of the X11-only original. It works on **Wayland (KDE Plasma 6)** and X11 as a single lightweight Qt 6 binary (about 320 KB).

### Install on CachyOS / Arch: nothing to compile
```bash
sudo pacman -U https://github.com/OmiChrome/textsuggest/releases/latest/download/textsuggest-latest-x86_64.pkg.tar.zst
```
```bash
textsuggest --setup
```
Then select a word in any app and press **Meta+Shift+Space**. `--setup` shows a ✓ per step, or says exactly what to do.

Files: `textsuggest-*.pkg.tar.zst` is the pacman package (the `latest` copy is the same file under a fixed name);
`*-x86_64.tar.gz` is the bare install tree; `*-src.tar.gz` is the source; `SHA256SUMS` has the checksums.

### Highlights
- Wayland support: reads the selection with `wl-paste`. Types with `ydotool` on KDE Plasma, where KWin cannot run `wtype`. Non-ASCII text is pasted via the clipboard, and the clipboard is restored afterwards. `wtype` is used where the compositor supports it. X11 support via `xclip` + `xdotool`.
- Instant popups with `--daemon`, plus `--install-autostart` to start the daemon at login.
- A soft dark theme that is easy on the eyes (`--system-theme` uses your KDE colours instead).
- A live preview of what will be typed. Math is built in and safe: no more `python3 -c` on your text.
- Your existing `~/.config/textsuggest` files and processors keep working.

See the README for usage, custom words and troubleshooting.

**Verification status:** all automated tests pass, covering core logic, the popup, the daemon, setup and the exact `wtype`/`ydotool` arguments. The package is built, installed and smoke-tested on Arch in CI, and the clipboard paste path was checked against a real Wayland compositor (headless Sway). Typing into real apps on a live KDE Plasma session has not been verified yet.
