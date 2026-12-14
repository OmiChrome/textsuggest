TextSuggest 5.0.0 is a rewrite of the X11-only original. It works on **Wayland (KDE Plasma 6)** and X11 as a single lightweight Qt 6 binary (about 320 KB).

### Install on CachyOS / Arch (recommended)
```bash
git clone https://github.com/OmiChrome/textsuggest.git
cd textsuggest/packaging/arch && makepkg -si
```

### Or use the prebuilt x86_64 tarball
```bash
sudo pacman -S --needed qt6-base qt6-wayland wl-clipboard ydotool
sudo usermod -aG input "$USER"   # /dev/uinput access for ydotool; log out and back in after this
systemctl --user enable --now ydotool
sudo tar -C / -xzf textsuggest-5.0.0-x86_64.tar.gz
```

### Highlights
- Wayland support: reads the selection with `wl-paste`. Types with `ydotool` on KDE Plasma, where KWin cannot run `wtype`. Non-ASCII text is pasted via the clipboard, and the clipboard is restored afterwards. `wtype` is used where the compositor supports it. X11 support via `xclip` + `xdotool`.
- Instant popups with `--daemon`, plus `--install-autostart` to start the daemon at login.
- A soft dark theme that is easy on the eyes (`--system-theme` uses your KDE colours instead).
- A live preview of what will be typed. Math is built in and safe: no more `python3 -c` on your text.
- Your existing `~/.config/textsuggest` files and processors keep working.

See the README for KDE shortcut setup and usage.

**Verification status:** all automated tests pass, covering core logic, the popup, the daemon, and the exact `wtype`/`ydotool` arguments. Typing into real apps on a live Plasma Wayland session has not been verified yet.
