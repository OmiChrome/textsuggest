# TextSuggest
### Universal autocomplete — now for Wayland (KDE Plasma) and X11

![TextSuggest popup](img/popup-dark.png)

Select a word in **any** app, press your shortcut, pick a suggestion, and TextSuggest types it for you.
It also expands your own abbreviations, does quick math, and inserts command output.

Version 5 is a rewrite of the original TextSuggest (X11 + Qt 5 + dbus-c++) for modern Linux desktops:

| | v4 (original) | v5 |
|---|---|---|
| Wayland / KDE Plasma 6 | ✗ | ✓ (`wl-paste` + `ydotool`; `wtype` on wlroots compositors) |
| X11 | ✓ | ✓ (`xclip` + `xdotool`) |
| Toolkit | Qt 5, dbus-c++, xcb, libxdo | Qt 6 only |
| Processes | server + UI over D-Bus | one binary, optional resident daemon |
| `= math` | ran `python3 -c` on your text | built-in safe evaluator (no code execution) |
| Look | plain | soft dark theme (or your KDE colours) |

Your existing `~/.config/textsuggest/` files (`custom-words.json`, `history.json`, `ignore.json`, `processors/`) keep working unchanged.

## Install (CachyOS / Arch): two commands, nothing to compile

```bash
sudo pacman -U https://github.com/OmiChrome/textsuggest/releases/latest/download/textsuggest-latest-x86_64.pkg.tar.zst
```
```bash
textsuggest --setup
```

The first installs the ready-made package with everything it needs (`qt6-base`, `qt6-wayland`, `wl-clipboard`,
`ydotool`). The second, run as yourself, checks your desktop, starts the typing service, makes TextSuggest start
at login and starts it now. It ends with a ✓ for each step, or says exactly what to do for a ✗.

**Try it:** in Kate or Firefox, type `helo`, select it, press <kbd>Meta</kbd>+<kbd>Shift</kbd>+<kbd>Space</kbd>,
pick *hello* and press <kbd>Enter</kbd>. Change the key in *System Settings → Keyboard → Shortcuts → TextSuggest*.

To remove it: `textsuggest --quit; sudo pacman -R textsuggest; rm ~/.config/autostart/textsuggest.desktop`.

The package lets the person logged in at the screen use `/dev/uinput` (the virtual keyboard ydotool types with)
through a udev `uaccess` rule, the same way Steam's controller support does. Nobody is added to the `input`
group, which would also let programs read every keyboard.

> **Why ydotool?** KWin does not implement the Wayland virtual-keyboard protocol, so `wtype` cannot type
> on KDE Plasma. `ydotool` sends key events through the kernel (`/dev/uinput`) and works on any desktop.
> It types ASCII directly; other text (é, ü, emoji, CJK) is pasted via the clipboard, which is then restored
> (one format: the plain text, or an image if that is all there was; unless you copied something newer meanwhile).
> The popup saves the clipboard itself, at the moment you press Enter, while it has keyboard focus; the formats it
> checks and the contents it saves come from that one copy. Such text is not pasted at all if the clipboard cannot
> be read (for instance if the popup did not have focus) or if it holds a password marked as secret
> (`x-kde-passwordManagerHint`, which KeePassXC and some other password managers set); a secret is never read.
> A password copied without that mark looks like any other text and is restored as such. Something copied in the
> fraction of a second between pressing Enter and the paste is replaced, and if another program copies something in
> the instant between TextSuggest's copy and its Ctrl+V, that is what gets pasted. If the clipboard cannot be
> checked after pasting, it is left as is and you are told.
> TextSuggest checks whether `wtype` works and uses it on compositors that support it (Sway, Hyprland).

### Build it yourself

On Arch: `cd packaging/arch && makepkg -si`. Elsewhere you need Qt ≥ 6.4 and CMake, plus `wl-clipboard` and
`ydotool` (KDE, GNOME) or `wtype` (wlroots) on Wayland, or `xclip` + `xdotool` on X11:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
textsuggest --setup
```

## If something does not work

- Run `textsuggest --setup` again: it re-checks everything and says what is missing.
- **The popup appears but ignores the keyboard:** add a KWin rule: *System Settings → Window Management →
  Window Rules → Add New*, match *Window class* `textsuggest`, add *Focus stealing prevention → Force → None*.
- **Want it to select the word for you?** Bind a second shortcut to `textsuggest --select-previous-word`
  (*System Settings → Keyboard → Shortcuts → Add New → Command or Script*).

## Use

Select a word (or part of one), press the shortcut, then:

| Key | Action |
|---|---|
| type | filter suggestions (fuzzy: `inting` finds *painting*, *interesting*) |
| <kbd>↑</kbd> <kbd>↓</kbd> <kbd>Tab</kbd> <kbd>PgUp</kbd> <kbd>PgDn</kbd> | move |
| <kbd>Enter</kbd> | type the suggestion (replacing the selection) |
| <kbd>Alt</kbd>+<kbd>Enter</kbd> | type it raw, without expansion or processing |
| <kbd>Shift</kbd>+<kbd>Del</kbd> | forget it from history |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>Del</kbd> | never suggest it again |
| <kbd>Esc</kbd> or click elsewhere | close |

The line under the list previews what will be typed.

### Custom words

`~/.config/textsuggest/custom-words.json`:

```json
{
    "brb": "be right back",
    "sig": "Kind regards,\nAlex",
    "today": "$ date +%F",
    "tip": "= 48.20 * 0.18"
}
```

- Plain values are typed as-is; `\n` presses Enter.
- `= expression` is calculated: `+ - * / % ^ **`, parentheses, `sqrt abs sin cos tan asin acos atan log log10 log2 exp floor ceil round min max`, constants `pi e tau`.
- `$ command` runs in a shell (5 s limit) and types its output. You can also type `= 2+2` or `$ date` straight into the popup.

### Processors (extensions)

Any executable in `~/.config/textsuggest/processors/` (or `/usr/share/textsuggest/processors/`) that answers
`matches TEXT` (exit 0 = yes) and `process TEXT` (print the result) — the same protocol as v4.
The built-in `=` and `$` handlers run first; user processors override system ones with the same name.
Matching processors run in name order, each getting the previous one's output. The `command` and `math_expression`
processors that version 4 installed in `/usr/share/textsuggest/processors/` are ignored: they are built in now.

### Languages

Dictionaries are `<Language>.txt` word lists (one word per line) in `~/.config/textsuggest/dictionaries/`
or `/usr/share/textsuggest/dictionaries/`. English is included.

```bash
textsuggest --language English --language German
textsuggest --auto-detect-language     # from your KDE keyboard layouts
```

## Options

```
textsuggest [options] [word]
  -w, --word <word>          Suggest for WORD instead of the selected text
  --no-selection             Do not read the selected text
  --select-previous-word     Select the word before the cursor (Ctrl+Shift+Left) first
  -l, --language <name>      Language; repeat for several (default: English)
  --auto-detect-language     Use the languages of the KDE keyboard layouts
  --no-history               Do not record usage or rank by it
  --custom-words-only        Only suggest custom words
  --no-processing            Type expansions literally
  --typer <tool>             auto (default), ydotool, wtype or xdotool; also $TEXTSUGGEST_TYPER
  --system-theme             Use your desktop colours instead of the dark theme
  --stdout                   Print the result instead of typing it
  --daemon                   Stay resident so later calls appear instantly
  --quit                     Stop the daemon
  --install-autostart        Start the daemon at login
  --setup                    Check and finish the setup (typing service, autostart, daemon)
```

## Troubleshooting

- **Nothing gets typed:** run `textsuggest --setup`; every line should show ✓. Then try `ydotool type hello`
  in a text field.
  The error TextSuggest shows (as a notification, or on stderr) names the tool that failed.
- **Wrong characters on a non-US keyboard layout:** ydotool's `type` maps ASCII onto US key positions, so on
  layouts such as AZERTY or Dvorak some letters can come out wrong. Non-ASCII text is already pasted instead.
  This is a known ydotool limitation.
- **The popup shows no word:** some apps do not set the primary selection. Type into the popup instead, or use `--select-previous-word`.
- **Quick self-test without a window:** `textsuggest --stdout --word "= 6*7"` prints `42`.

## Development

```bash
cmake -S . -B build && cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

Tests cover fuzzy ranking, the math evaluator, corrupt/oddly-shaped JSON, the processor protocol, the exact
`wtype`/`ydotool`/`xdotool` argument lists (run against a fake `wtype`), the clipboard path for non-ASCII text, killing a timed-out command's children, the popup's keyboard handling, and the
daemon lifecycle (duplicate start, forwarding, quit, recovery after a crash).

## Credits

Original TextSuggest by Bharadwaj Raju and contributors. English word list: Oxford 3000 (words ≥ 5 letters).
Licensed under the [GNU GPL 3](LICENSE).
