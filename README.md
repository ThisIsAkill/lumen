# Lumen

A fast, keyboard-driven launcher for KDE Plasma. Press **Meta+Space**, type,
press **Enter**.

Lumen opens as a glass panel in the upper part of the screen: the search
field, up to six results and a footer of key hints. With nothing typed it
lists your timers, favourites, commands and apps, the most used first; the
panel is as tall as what it lists. Type **>** and a shell line to run it
(**Enter** out of sight, **Ctrl+Enter** in Konsole).

![Lumen in the dark theme](docs/lumen-dark.png)

## What it does

**Search and launch**
- **Apps, windows, System Settings pages, power and session commands,
  bookmarks, web shortcuts, calculations, unit and currency conversion**, from
  KRunner's plugins, the same ones Plasma's search uses (System Settings →
  Search → Plasma Search). Misspelt app names are found too (`firfox`).
- **Instant answers**: time zones (`time in tokyo`, `3pm india in edmonton`,
  `9am pst to cet`), dates (`days until christmas`, `in 3 weeks`,
  `100 days ago`, `next friday`, `week number`) and colours (`#ff8800`,
  `rgb(…)`, `hsl(…)`, with a swatch and copy in each format).
- **System**: Wi-Fi, Bluetooth, Do Not Disturb, dark/light colours (your own
  schemes are remembered), volume (`volume 40`, up, down, mute), ejecting
  drives; screen brightness comes from KRunner (`screen brightness 50`).
- **Media**: play/pause, next, previous for any player; what is playing is
  shown first on the start screen.
- **Screenshots and recording** (Spectacle) and **Pick Colour** (KWin).
- **Window layouts**: halves, quarters, thirds, two thirds, center, maximize,
  almost maximize, for the window you were using.

**Time and info**
- **Timers and Pomodoro**: `timer 10m tea`, `5 min timer`, `pomodoro` (25 min
  focus, 5 min breaks, a long break every fourth round). A countdown sits in
  the top-right corner; when one ends a notification with the alarm sound
  stays until dismissed. `timers` lists them (pause, +5 min, stop).
- **Reminders**: `remind me in 20 min to call mom`, `remind me at 5pm to
  leave`, `remind me tomorrow at 9 to send the report`. They survive restarts;
  one that came due while Lumen was not running is shown at start-up.
- **Calendar agenda**: add your calendars' iCal addresses (or .ics files) in
  Settings → Advanced → Calendars; `agenda`, `today`, `meetings` or an event's
  name list what is coming. The next event (within 3 hours) leads the start
  screen, with **Join Meeting** for Meet/Zoom/Teams/Jitsi/Webex links.
- **Weather**: `weather`, `weather tokyo`, `tokyo weather` — now and the next
  three days, from Open-Meteo (free, no account). Your place defaults to your
  time zone's city; set it and the units in the settings.

**Developer tools**
- **Text transforms**: `upper some text`, `base64 hello`, `json {…}`, or a
  transform's word alone (`slug`, `camel`, `sort`) for the clipboard;
  **Transform Clipboard** shows every transform with a preview. Case styles,
  trim, join/sort/unique/reverse lines, Base64, URL and HTML encoding, JSON
  pretty/minify; `count` gives words/characters/lines.
- **Generators**: `uuid`, `password 24`, `pin 6`, `random 1-100`, `dice`,
  `lorem 3`, `sha256 text` (also md5, sha1, sha512), `timestamp`, and a Unix
  time (`1793817403`) read as a date.
- **Projects**: git repositories in your code folders (`~/Documents/Coding`,
  `~/Projects`, `~/src`, …) with their branch; Enter opens one in your editor
  (VS Code, VSCodium, Zed or Kate), Ctrl+T in Konsole. `projects` lists all.
- **SSH hosts** from `~/.ssh/config` (and readable `known_hosts`): Enter
  connects in Konsole. `ssh` lists all.

**Desktop control**
- **Sound**: switch the output (`headphones`, `speakers`, `output`, a device
  name) or the microphone (`mic`).
- **Bluetooth**: connect or disconnect paired devices by name.
- **Wi-Fi**: `wifi` lists nearby networks; saved ones connect at once, for a
  new secured one Lumen asks for the password (handed to NetworkManager over
  D-Bus, never on a command line).
- **Hotkeys**: Ctrl+Shift+H on an app, then press keys (e.g. Meta+F): the
  app comes to the front, starts if it is not running, or minimizes if it is
  already in front. On anything else (a command, a quick link, a snippet, a
  script) the hotkey runs it. They also appear in System Settings → Shortcuts
  → Lumen, and in Settings → Extensions.

**Screen, files and system**
- **Copy Text from Screen** (`ocr`): select an area; Tesseract reads it.
  Needs Tesseract and its language data (`tesseract-data-eng` on Arch,
  `tesseract-ocr-eng` on Debian/Ubuntu, `tesseract-langpack-eng` on Fedora;
  Lumen shows the right command for your distribution). Other languages:
  lumenrc `[OCR] Languages=eng+deu`.
- **QR codes**: `qr TEXT` (or `qr` for the clipboard) makes one (Space to
  view, copy as an image, save to Pictures); **Scan QR Code** reads one from
  the screen and opens a link or copies the text.
- **System**: `system`, `cpu`, `memory`, `disk`, `temperature`, `battery`,
  `uptime` cards; **Processes** lists the busiest programs with Quit and
  Force Quit.
- **Downloads**: `downloads` (newest first, with a preview; move to
  Documents/Pictures/Desktop) and `latest download`. File results can be
  dragged out of Lumen into other apps.

**Windows and focus**
- **Window commands**: halves, quarters, thirds, maximize, centre, plus
  Reasonable Size, Make Window Larger / Smaller, Restore Previous Size (undoes
  the last move Lumen made), Move to Next / Previous Screen, Move to Next /
  Previous Desktop, Move Window to Desktop N, Toggle Full Screen, Toggle
  Always on Top.
- **Window layouts**: **Save Window Layout** names the arrangement of the
  current desktop (which apps, where); typing the name (`coding`) puts it back,
  starting apps that are not running and placing them once they open.
- **Search Menu Items**: every command in the menu of the app you were using
  (`File › Save As…`), with its shortcut; Enter runs it. Apps share their
  menus while Plasma's global menu is on: add the application menu button to
  the titlebar (System Settings → Window Decorations → Titlebar Buttons) or the
  Global Menu widget to a panel.
- **Focus sessions**: `focus` starts one (how long, and a goal). Distracting
  apps and sites (Settings → Advanced → Focus) are minimized whenever they come up,
  notifications wait (Do Not Disturb), and the countdown shows in the corner.

**AI**
- `ask …` (or `? …`) answers a question with a model running in Ollama on
  this computer: private and free. The answer streams into the AI Chat view,
  where typing sends a follow-up; Enter on an answer copies (or pastes) it,
  Ctrl+Shift+C copies its code. Chats are kept; `chat` lists them.
- **Summarize Clipboard**, **Explain Clipboard**, **Fix Spelling and Grammar**.
- **Ask AI** is a fallback: any search can go to the model.
- Settings → AI picks the server and model (the first installed
  chat model by default); the model starts loading as soon as you type `ask`.

**Words**
- **Translate**: `translate bonjour`, `tr guten morgen`, `good night in
  japanese`, `translate thank you to korean` (Google Translate's free web
  service). The target is your system language, or lumenrc `[Translate]
  Target=de`; text already in it goes to English.
- **Dictionary**: `define serendipity` (Enter shows the whole entry),
  `synonyms for happy`, `rhymes with orange` (dictionaryapi.dev, Datamuse).

**Network**
- `my ip`: local and public addresses, with place and provider.
- `speed test`: latency, download and upload against Cloudflare's servers.
- `dns example.com`, `whois example.com`, `ping example.com`, `flush dns`.
- `vpn`: NetworkManager VPN and WireGuard connections on and off.
- `tailscale` (or a device's name): the tailnet's devices; copy an address,
  SSH in, pick an exit node; connect and disconnect.

**Screens, phone, power**
- `brightness`, `brightness 40`, `brightness up`: every screen Plasma can dim.
- `resolution` / `refresh rate`: each screen's modes; a new one goes back
  after 15 seconds unless you keep it.
- **Save Display Layout**: the screens' modes, places, scale and rotation by
  name, restored by typing it; `night light` pauses or resumes Night Light.
- **KDE Connect**: `phone`, `ring my phone` or a device's name: battery, ring,
  send the clipboard, ping, send a text message.
- **Keep Awake**: `keep awake` (or `caffeinate`) for 30 minutes, 1 or 2 hours
  or until stopped: no sleep and no screen lock meanwhile.

**Software**
- **Packages**: `install obs` (or **Install Packages**) searches your
  distribution's repositories (pacman on Arch, apt on Debian/Ubuntu, dnf on
  Fedora, zypper on openSUSE), on Arch also the AUR, and Flathub together;
  Enter installs, Ctrl+Backspace removes, and the work runs in the background
  with its output streaming into the pane beside the list and a notification
  when it is done (the package manager asks for your password through
  Plasma's dialog; AUR packages are built with yay or paru). **Update
  Packages** lists what can be updated, with Upgrade All (on Arch the update
  list needs `checkupdates` from `pacman-contrib`; openSUSE Tumbleweed
  upgrades with `zypper dup`). On image-based systems (Fedora Atomic,
  SteamOS, openSUSE Aeon/Kalpa) it uses Flathub only.
- **Force Quit Applications**: running apps by name; Enter quits one
  (its windows close as with their close button), Ctrl+Delete forces it.
  `quit kate`, `force quit steam` and **Quit All Apps** work from the search.

**Browser**
- **Browser history**: pages you visited in Firefox (and LibreWolf, Zen,
  Floorp, Waterfox) and Chrome, Chromium, Brave, Vivaldi, Edge and Opera appear
  in the search, read from the browsers' own history files (no extension
  needed); **Browser History** lists them newest first.
- **Search Browser Tabs**: switch to an open tab, through the Plasma Browser
  Integration extension (install it in your browser).

**Calculations**
- A calculation or conversion you type leads the results as a **calculator
  card**: the expression on the left with what it works out (Product, Sum,
  Difference, Quotient, Power, Percentage, Conversion…), the answer on the
  right with its digits grouped and spelled out in words (`1234*4567` →
  5,635,678, "Five Million Six Hundred Thirty-Five Thousand…"), or with its
  unit for a conversion. Enter copies the answer.
- Percentages in words: `15% of 80`, `80 + 15%`, `15% off 80`,
  `12 is what % of 80`, `80 to 92 in %` (KRunner's calculator and unit
  converter do the rest: `3 ft in cm`, `sqrt(2)*pi`).
- **Calculator History**: the calculations and conversions you used, to copy
  again or calculate again (Ctrl+E).

**Views** (each also has a global shortcut slot, see below)
- **Search Files**: your home folder, live (with `fd`); start with `/` to
  search the whole system (`plocate`). Opens on your recently used files. A
  preview of the selected file is shown beside the list.
- **Clipboard History**: text and images you copied, searchable, pinnable,
  listed under the day they were copied (Today, Yesterday, Monday…; pinned
  ones first), each with a glyph for what it is: a link, text, a file path,
  an image, a colour swatch. The **All Types** list beside the search field
  (Ctrl+F) narrows it to Text, Links, Images, Files or Colours. Beside the
  list is a preview of the selected entry and, under it, **Information**:
  the application it was copied from, its content type, its length (or an
  image's size) and when it was copied. The application is known on Plasma
  Wayland, once `install.sh` has let KWin tell Lumen which window is in
  front; otherwise it reads "Unknown". Content that password managers mark
  secret is never stored. Images are found by the text in them (Tesseract
  reads them in the background; needs `tesseract-data-eng`).
- **Paste Stack**: copy several things, then paste them in order with
  Ctrl+Alt+V (a shortcut that exists only while the stack does); Ctrl+Shift+S
  in the clipboard history adds an item.
- **Paste as Plain Text**: pastes what is copied without its formatting (a
  global shortcut slot too).
- **Output** of script commands and extensions, line by line, with the whole
  text beside it.
- **Snippets**: saved text with placeholders: `{date}`, `{time}`,
  `{datetime}`, `{day}`, `{uuid}`, `{clipboard}` (`{clipboard offset=1}` is
  the item before); dates move and take a format: `{date +3d}`,
  `{time -2h}`, `{date +1M format="yyyy-MM-dd"}`; `{cursor}` is where the
  cursor ends up; `{argument name="who"}` is asked for when the snippet is
  used (also when it is typed in another app).
- **Emoji**: search emoji and symbols by name and keyword.
- **Switch Window**: every open window with a live thumbnail; switch, close
  (Ctrl+W) or minimize (Ctrl+M).
- **Notes**: a floating scratchpad that saves as you type.

**Make it yours**
- **Paste directly**: Enter on a clipboard item, snippet or emoji pastes it
  into the app you were using; Ctrl+Enter only copies. (Terminals paste with
  Ctrl+Shift+V: copy and paste there yourself, or turn pasting off in the
  settings.)
- **Snippets expand anywhere**: type `;` and a snippet's keyword in any app
  (`;addr`) and it is replaced by the snippet. This needs the expansion helper
  (see *Snippet expansion* below); the trigger character is set in Settings →
  Advanced.
- **Quick links**: open a site, search or folder by keyword: with keyword
  `gh`, `gh layer shell` searches GitHub. Each shows its site's icon, can
  open with a chosen browser or app (Settings → Extensions → the link → Open with), and
  **Create Quick Link** starts from the copied address or the page you are
  on. **Add Ready-Made Quick Links** adds YouTube, Maps, Wikipedia, Reddit,
  Amazon, Stack Overflow, MDN, npm, PyPI, crates.io, the Arch Wiki,
  Flathub, ProtonDB, your distribution's package search and wiki (the AUR on
  Arch, Ubuntu Packages and Ask Ubuntu, Fedora Packages, openSUSE Software…)
  and more. The first-run quick links include your distribution's too.
- **Shorten URL**: `shorten` (the copied address) or `shorten example.com/…`
  makes an is.gd link and copies it.
- **Custom commands** (Settings → Extensions → Commands): shell commands with a name and
  keyword; `{query}` becomes the quoted text typed after the keyword. Their
  output can be ignored, shown, copied, pasted, or listed as results.
- **Arguments**: commands, quick links and snippets that need several values
  use `{argument name="to"}` (also `default="…"`, `options="a,b,c"` for a
  choice). Lumen asks for them in fields beside the search: Tab moves between
  them, Enter runs.
- **Raycast script commands**: scripts written for Raycast
  (github.com/raycast/script-commands) run as they are, from
  `~/.config/lumen/script-commands/` or folders added in Settings → Advanced.
- **Extensions**: programs in `~/.config/lumen/extensions/` (format below),
  with lists of their own, details, several actions and nested lists.
- **Fallback commands** (Settings → Advanced): what the search offers for any
  text, below the results ("Search Files for …", a quick link, a command);
  Ctrl+K → Use as Fallback adds one.
- **Themes**: System, Light, Dark, Midnight, Paper, Mocha, Forest or OLED (true black), with any
  accent colour (Settings → General, or **Lumen Theme**).
- **Glass and motion**: on Wayland the panel rises from a small capsule at the
  bottom of the screen on one spring and runs back down into it when it
  closes. Its rim bends a picture of the screen taken as it opens (through
  KWin's screenshot interface, which Lumen's desktop entry asks for; without
  it the glass is plain), and its edge catches the light like a prism. The
  selection glides,
  views slide in and out, new results settle in. It follows Plasma's
  animation speed (System Settings → Workspace Behavior → General Behavior);
  "instant" turns it all off.
- **Favourites** (Ctrl+D on a result) appear on the start screen; **aliases**
  (Ctrl+Shift+A) bring up a result with a word of your choice (`ff` →
  Firefox).
- **Settings** (Ctrl+, in the launcher, `lumen --settings`, or **Lumen
  Settings**): a window with five tabs. *General*: the shortcut, theme,
  pasting, clipboard history. *Extensions*: everything Lumen can find, in one
  table, grouped (Lumen, Window Management, Applications, Quick Links,
  Snippets, Commands, Script Commands, Extensions) with a search field and
  filter chips (All, Commands, Scripts, Apps, Quick Links, Extensions). Each
  row has an **Alias** (click *Add Alias*), a **Hotkey** (click *Record
  Hotkey*: a global shortcut that runs it) and an **Enabled** box: unticked
  entries are left out of the search results and the start screen (a group's
  box turns all of its entries on or off). Selecting a row shows its details
  on the right, where quick links, snippets and shell commands are edited;
  **+** adds new ones. *AI*: the Ollama server and model. *Advanced*: sync
  folder, fallback commands, snippet expansion, script command folders,
  calendars and weather, focus sessions. *About*.
- **Sync folder** (Settings → Advanced): keep snippets, quick links, commands,
  favourites, aliases and notes in a folder synced between computers
  (Syncthing, Resilio, Nextcloud); changes from another computer are picked up
  at once.

## Keys

| Key | Does |
| --- | --- |
| Meta+Space | open / close Lumen (changeable) |
| > and a command | run it with the shell; Ctrl+Enter runs it in Konsole |
| ↑ ↓, Page Up/Down | move through results |
| Enter | run the selected result |
| Ctrl+Enter | the second action (copy instead of paste, show in folder, …) |
| Tab | complete the search to the selected result's name |
| Space | preview the selected file once you have moved to it with the arrow keys; Space again closes the preview, which follows the arrow keys while open |
| Ctrl+Y | preview the selected file, also while typing |
| Ctrl+K | all actions for the selected result |
| Ctrl+D | add to / remove from favourites |
| Ctrl+Shift+A | set an alias |
| Ctrl+Shift+H | give an app or a command a global hotkey |
| Ctrl+[ / Ctrl+] | back / forward between views (the arrow left of the field goes back too) |
| Ctrl+F | open a view's filter (All Types in the clipboard history) |
| Ctrl+, | open the settings |
| Esc | close the preview, the actions, the current view (one level), then Lumen |
| Backspace in an empty field | back one view |
| Ctrl+Alt+V | paste the next item of the paste stack (only while there is one) |

Reopened within 90 seconds (Settings → General), Lumen comes back to where it
was, with the text selected; after running something it starts afresh.

Clipboard History, Search Files, Search Snippets, Search Emoji, Switch Window,
Search Menu Items, Search Browser Tabs, Paste as Plain Text and Notes can get
their own global shortcuts (none by default) in System
Settings → Keyboard → Shortcuts → Lumen.

## Wallpapers

Lumen changes the desktop wallpaper to another picture from a folder
(`~/Pictures/Wallpapers`, changeable): **when you log in, when the computer
wakes from sleep, and when you press the Menu key**. Every picture is shown
once, in a random order, before any comes round again. `Next Wallpaper`,
`Previous Wallpaper` and `Wallpapers` (a list with previews; `wallpaper <name>`
finds one directly) do the same from the launcher. The lock screen gets the
same picture. Settings → Advanced → Wallpapers has the folder, a switch for
each of the three moments, and the transition; the key is the global shortcut
“Next Wallpaper” in System Settings → Keyboard → Shortcuts → Lumen (if another
program already uses the Menu key, Lumen leaves it alone and the shortcut starts
without a key).

The change is animated, in one of two ways:

- **Outline**, for a wallpaper with a clear subject: the old picture steps
  back a little, a thin line draws the subject's outline with two pens from
  the top, the subject fills in from that outline, and the rest of the
  picture spreads out of it.
- **Pixel colonies**, for any other: a handful of colonies land at random
  places and eat through the old picture in crisp 4 px cells, each burning
  for an instant in the new picture's most vivid colour.

Both are drawn by `lumen-wallfx`, a small program that lives only for the
length of a change (about two seconds) on a layer between Plasma's desktop and
your windows, so desktop icons step aside for that moment and nothing of it
stays in memory afterwards. It draws both pictures exactly as Plasma places
them (your fill mode, every screen, fractional scaling), and Plasma switches
underneath while it runs, so there is no seam at either end. With animations
set to “instant” in System Settings, or the transition set to None, the
picture simply changes.

**Outlines** need the subject of each wallpaper cut out once, by a neural
network (BiRefNet, through [rembg](https://github.com/danielgatis/rembg)). Run
**`Set Up Wallpaper Outlines`** in Lumen: it creates a Python environment in
`~/.local/share/lumen/wallfx` (rembg, onnxruntime, OpenCV; needs `python3`
with `venv`, uses `uv` if you have it) and downloads the model, about 1 GB in
all, showing its progress. From then on Lumen prepares the wallpapers in the
background, one at a time at the lowest priority (about 8 s of CPU each, never
during a transition), and keeps the results in `~/.cache/lumen/wallfx`; a
picture that is not prepared yet, or has no clear subject, gets the colonies.
Without the setup every wallpaper gets the colonies. In `Wallpapers`, Ctrl+K on
a picture has “Never Draw Its Outline” for the ones the network gets wrong.

From a script: `qdbus6 io.github.lumen /Wallpapers next` (also `previous`,
`set PATH`, `current`).

The two transitions, their shader and the maps behind them are ported from
[pocket-dots](https://github.com/diegoMalagrida/pocket-dots) by
diegoMalagrida (GPL-3.0).

## Command line

```
lumen                     start in the background
lumen --toggle            show or hide
lumen --show TEXT         show with TEXT typed
lumen --view NAME [TEXT]  open a view: clipboard, files, snippets, emoji, windows, notes,
                          transform, processes, downloads, paste-stack, menu, tabs,
                          history, calculations, theme, packages, apps, ai
lumen --settings          settings window
lumen --tile left-half    move the active window (every command id: lumen --help;
                          "restore" undoes the last one)
```

## Extensions

An extension is any executable in `~/.config/lumen/extensions/`. Lumen runs
`EXT info` once (and again when the folder changes), expecting:

```json
{"name": "Packages", "keyword": "pkg", "description": "…", "icon": "package",
 "placeholder": "Search packages…", "preview": true, "mode": "list",
 "arguments": [{"name": "repo", "placeholder": "Repository", "optional": true,
                "options": ["core", "extra"]}]}
```

Only `name` is required. In **list** mode (the default) Enter opens the
extension's own view: Lumen runs `EXT search TEXT [--arg NAME=VALUE …]` as
you type and shows the JSON array it prints. Without arguments, typing the
keyword and a space also shows its results in the main search. Each result:

```json
{"title": "…", "subtitle": "…", "icon": "name, path or emoji", "accessory": "…",
 "detail": "Markdown shown beside the list (with \"preview\": true)",
 "copy": "text",
 "actions": [{"title": "Open Homepage", "open": "https://…", "shortcut": "Ctrl+O"},
             {"title": "Versions", "push": "versions-of-firefox"}]}
```

The result's own `open` (URL or path), `copy`, `paste` or
`run: [program, args…]` is its first action; `actions` adds more (listed
with Ctrl+K). `push: ID` opens a nested list: Lumen runs `EXT open ID TEXT`
and shows what it prints, and Esc comes back.

In **run** mode Enter asks for the arguments, runs
`EXT run --arg NAME=VALUE …`, and uses what it prints: plain text (one line
is shown as a message, more lines open the output view) or a JSON object
with one of `message`, `copy`, `paste`, `open`, `text` (output view) or
`detail` (Markdown).

`examples/extensions/packages` searches installed packages (`pkg firefox`).

## Raycast script commands

Scripts with Raycast's metadata comments run as they do in Raycast:

```sh
#!/bin/bash
# @raycast.schemaVersion 1
# @raycast.title Say Hello
# @raycast.mode compact
# @raycast.packageName Greetings
# @raycast.icon 👋
# @raycast.argument1 { "type": "text", "placeholder": "Name" }
echo "Hello $1"
```

Lumen reads them from `~/.config/lumen/script-commands/` and any folder added
in Settings → Advanced (files named `*.template.*` are skipped, as in Raycast).
Supported: `title`, `mode` (`silent`: runs with Lumen closed, the last line is
shown; `compact`: the last line; `fullOutput`: the output view;
`inline`: the first line under the title, refreshed every `refreshTime`),
`packageName`, `icon`/`iconDark` (emoji or file), `description`,
`currentDirectoryPath`, `needsConfirmation`, and up to three arguments
(`text`, `password`, `dropdown` with `data`; `optional`, `percentEncoded`).
Scripts need not be executable: their first line names the interpreter.
`examples/script-commands/local-ip.sh` shows your local address inline.

## Snippet expansion

Wayland does not let an application see what is typed in other windows, so
expanding `;addr` in any app needs `lumen-expand-helper`, a small system
service (`helper/`) that reads the keyboards itself:

```sh
sudo helper/install-helper.sh              # after ./install.sh has built Lumen
sudo helper/install-helper.sh --uninstall
```

What it does and does not do:
- It keeps only the last few typed characters in memory and writes nothing
  anywhere. It tells Lumen nothing but "the keyword `;addr` was just typed",
  over a socket only your account can open (`/run/lumen-expand/socket`).
- Only keywords after the trigger character expand, so ordinary words never
  do; Ctrl/Alt/Meta shortcuts, cursor movement and clicks reset it.
- Lumen ignores matches while the screen is locked.
- systemd locks the service down: no network, no home folders, read-only
  access to input devices, no other privileges (`helper/lumen-expand.service`).
- It uses your Plasma keyboard layout as it was at install time; run the
  installer again after changing layouts.

Lumen deletes the keyword, pastes the snippet and then puts your previous
clipboard text back.

## Install

```sh
./install.sh                   # install packages, build, install to ~/.local, start with Plasma
./install.sh --no-recommended  # only what the build needs, no fd/OCR/LibreOffice/...
./install.sh --no-packages     # don't touch system packages
./install.sh --uninstall
```

The script installs everything below with your package manager (Arch,
Debian/Ubuntu, Fedora and openSUSE, and the distributions built on them;
it asks for sudo; on image-based systems it explains how to build in a
toolbox instead), adds Flathub if it is missing, fetches
`linux-quicklook` next to Lumen if it isn't there, and skips a recommended tool
when you already have it or an alternative (for example `libreoffice-still` or
PulseAudio). If a package name doesn't exist on your release, it says which and
carries on; the build then names any library that is still missing.

Needs (Arch package names): `cmake ninja qt6-base qt6-wayland layer-shell-qt
kio krunner kglobalaccel kxmlgui kconfig solid libxtst zxing-cpp
qt6-declarative qt6-shadertools` (the last two for the wallpaper transitions)
(Qt's SQLite driver, used for browser history, is part of `qt6-base`) (and
`libevdev libxkbcommon` for the expansion helper), plus what the
previewer needs (see `../linux-quicklook/README.md`; Lumen builds the Quick
Look preview from the `linux-quicklook` folder next to it, or the folder given
by `-DQUICKLOOK_DIR=`). Recommended: `fd` (home folder file search),
`wl-clipboard` (clipboard history on Wayland), `plocate` (system-wide file
search), `libreoffice` (office document previews), `spectacle`
(screenshots, OCR and QR scanning), `tesseract` with `tesseract-data-eng`
(OCR), `wireplumber`/`pipewire-pulse` (sound devices), `bluez-utils`,
`networkmanager`.

The installed desktop entry asks KWin for four restricted interfaces: fake
input (pasting into apps), Plasma's window management (which window is in
front, and its menu), the colour picker and window screenshots (thumbnails).
Run `./install.sh` again after updating, so KWin sees the new list.

## Data

- library folder (`~/.config/lumen`, or your sync folder): `library.json`
  (snippets, quick links, commands, favourites, aliases), `notes.md`,
  `icons/` (favourite icons)
- `~/.config/lumen/extensions/`: extensions
- `~/.config/lumenrc`: settings
- `~/.local/share/lumen/clipboard/`: clipboard history (readable by you only)
- `~/.local/share/lumen/usage.json`: what you use most, for ranking
- `~/.local/share/lumen/timekeeping.json`: running timers and reminders
- `~/.cache/lumen/calendars/`: cached calendar feeds
- `~/.local/state/lumen/wallpapers.json`: the current wallpaper and which ones this round has shown
- `~/.cache/lumen/wallfx/`: outline maps and thumbnails of your wallpapers; `~/.local/share/lumen/wallfx/`: the cut-out's Python environment and model (both can be deleted)
- `~/.local/share/lumen/calculations.json`: calculator history
- `~/.config/lumen/script-commands/`: Raycast script commands
- window layouts and fallback commands are in `library.json` (they sync);
  `$XDG_RUNTIME_DIR/lumen-window-memory.json` holds window sizes for Restore
  Previous Size until you log out

## Tests

```sh
cmake --build build && cd build && dbus-run-session -- ctest --output-on-failure
```

The tests drive the launcher with real key events on a headless display,
against a temporary home folder; check instant answers, typo matching, time
parsing, calendar feeds, transforms, generators, QR codes, weather parsing,
percentages, numbers in words, snippet placeholders, Raycast metadata, browser history files,
KWin scripts and theme palettes with fixed inputs; the wallpaper shuffle bag,
its triggers, the script Plasma is given, fill-mode geometry and the transition's maps; serve a fake app menu over
D-Bus; open the settings window and work its Extensions table (aliases,
enabled boxes, filters, the details pane); and run the expansion helper in a test mode that reads key
events from standard input instead of keyboards.

## License

GPL-3.0-or-later: see [LICENSE](LICENSE). The KDE protocol files in `protocols/` keep their own licence (LGPL-2.1-or-later), as stated in each file.

The launcher's look and motion follow the Spotlight of
[liquid-glass](https://github.com/sudarshanmg/liquid-glass) by sudarshanmg, and
the light on its glass (`src/glass.cpp`: the refracting rim, the droplet
highlight and the chrome edge) is based on that project's shaders, Copyright
(c) 2026 sudarshanmg, used under the MIT licence: see
[LICENSES/liquid-glass-MIT.txt](LICENSES/liquid-glass-MIT.txt).

The wallpaper transitions (`wallfx/wallfx.frag`, `wallfx/WallFx.qml`, the
hand-over in `wallfx/main.cpp`, the contagion map in `src/wallpapermaps.cpp`
and the outline maps in `data/wallfx-cutout.py`) are based on
[pocket-dots](https://github.com/diegoMalagrida/pocket-dots) by
diegoMalagrida, used under the GPL-3.0.
