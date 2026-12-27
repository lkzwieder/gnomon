# Gnomon

![Gnomon](docs/screenshot.png)

Gnomon is a screen-time instrument for Omarchy: a background tracker measures which application holds focus, and this window turns the day into a ring of light and shadow. The screenshot above uses synthetic data.

## What it does

Two pieces work together:

- `gnomon track` is the tracker. It follows Hyprland's focused-window event socket and `omarchy-shell idle status`. A focused span closes when the app changes, the screen goes idle, or the service stops. AFK time is not counted.
- `gnomon open` is the window. It reads the tracker's files and draws today's orbit, a live now card, the ranked apps, category spectrum, and the last seven days.

[Aureole](https://github.com/lkzwieder/aureole) reads the same data and adds a focus index, a daily budget and a bar icon.

No window titles or paths are written to disk. Each span stores the app id, two timestamps and, for a browser with the extension installed, the active site host (for example `github.com`).

## Keyboard

| Key | Action |
| --- | --- |
| `↑` `↓` | Choose an app and isolate its arcs on the ring |
| `Space` | Enter or leave immersion (the dial alone, no panels) |
| `Esc` | Clear the chosen app, or leave immersion |
| `?` or `F1` | Show or hide the shortcut sheet |
| `Q` | Quit |

Clicking an arc or an app row does the same as choosing it from the keyboard. Hovering an arc names the app and its time.

## Install

Aureole's installer sets up both apps in one line:

```bash
curl -fsSL https://raw.githubusercontent.com/lkzwieder/aureole/main/install.sh | bash
```

Or gnomon alone:

```bash
sudo pacman -S --needed base-devel cmake qt6-base qt6-declarative qt6-svg
git clone https://github.com/lkzwieder/gnomon.git
cd gnomon
./bin/build
cmake --install build --prefix ~/.local
systemctl --user daemon-reload
systemctl --user enable --now gnomon-tracker.service
```

The app appears in the Omarchy launcher as **Gnomon**. The service lives at `~/.local/share/systemd/user/gnomon-tracker.service` after the local install, so it also starts with the desktop after the next login.

## Track time per website

Out of the box, all your browsing counts as one app. The bundled **Gnomon Site Tracker** extension splits it by site. **The installer does not turn it on**, because it changes your browser's settings. It works with Brave, Chrome and Chromium.

**1. Install the extension**

```bash
gnomon browser install
```

**2. Quit the browser completely and open it again**

The extension loads only when the browser starts, and closing the windows may leave it running in the background. Save your work, then quit it with the line for your browser:

```bash
pkill -o -x brave      # Brave
pkill -o -x chrome     # Chrome
pkill -o -x chromium   # Chromium
```

**3. Visit any website, then check the connection**

```bash
gnomon browser status
```

Look for `connected this session: yes`. [Aureole](https://github.com/lkzwieder/aureole) shows the time for each site.

**Still `no`?** Your browser may ignore extensions loaded this way. Load it by hand:

1. Open `brave://extensions` or `chrome://extensions`.
2. Turn on **Developer mode**.
3. Choose **Load unpacked** and pick `~/.local/share/gnomon/browser-extension`. If you cannot see `.local`, press `Ctrl+H`.

The extension shares only the active site's host, such as `github.com`, with gnomon on your own machine. Titles, paths and full URLs are never sent.

## Command line and agents

The tracker and reports work without a display and without an open window:

```bash
gnomon status --json      # tracker online/active/idle, app, elapsedSec
gnomon today --json       # today's total, apps, categories, hourly buckets, last seven days
gnomon export --json      # the same summary for scripts
gnomon track              # run the tracker in the foreground
gnomon skill install      # install the bundled agent skill under ~/.config/opencode/skills/gnomon
gnomon browser install    # install the Chromium browser extension and native host
gnomon browser status     # show whether the extension is installed and connected
```

All three report commands exit 0 on success and write errors to stderr.

## How the window reads the day

- **Today's orbit**: a 24-hour ring, midnight at the top. Every tracked span is an arc coloured by app. The marker is the present moment. Choosing an app dims the other arcs and highlights its own.
- **Now**: the live application and how long it has held focus, ticked once a second from the tracker's heartbeat.
- **Where the day goes**: the top six apps plus an aggregate for the rest, with each app's share and progress stroke.
- **Rhythm of seven days**: daily pillars, today in the accent colour. The three figures beside it are the peak hour, the longest single span, and the number of focus switches.

Everything follows the Omarchy palette, light or dark, including Hyprland's window rounding. The app ships English, Spanish, Danish, and Arabic catalogs and picks the language from `~/.config/omarchy/language` live.

## Data

`~/.local/state/gnomon/`

- `days/YYYY-MM-DD.jsonl`: one closed span per line, `{"app":"foot","s":1766...,"e":1766...}`; browser spans may carry `"site":"github.com"`. Spans that cross local midnight are split into the two day files.
- `live.json`: the tracker's heartbeat and the open span. `updated` doubles as liveness: the window reports the tracker offline when it is older than 15 seconds.

## How website tracking works

The tracker only sees the browser window class, so [the extension](#track-time-per-website) tells it the site. `gnomon browser install` copies it from `share/browser-extension` to `~/.local/share/gnomon/browser-extension`, registers `gnomon-browser-host` as a native messaging host for Brave, Chrome and Chromium, and adds `--load-extension=` to `brave-flags.conf`, `chrome-flags.conf` and `chromium-flags.conf`. The extension sends only the active tab's host, never the title, path or query string; switching tabs rotates the current span to that site.

Site categories come from a built-in domain table plus `~/.config/gnomon/sites.json`, a JSON object mapping a host or suffix to `Work`, `Code`, `Web`, `Comms`, `Media`, `Creative` or `Other` (for example `{"chat.example.com": "Comms"}`). The extension is WebExtension based; Firefox and Zen are not set up yet.

Delete `~/.local/state/gnomon/` to forget all history. `GNOMON_STATE_DIR` points both the tracker and the window at another directory. `GNOMON_NOW_MS` pins the clock for reproducible screenshots and demos.

## Development

```bash
./bin/build
./bin/test
/usr/lib/qt6/bin/qmllint --unqualified disable src/*.qml
omarchy agent look app -- ./build/gnomon open
```

The tests cover the theme and translator, catalogs, midnight splitting, summary math, live-heartbeat expiry, tracker event/idle/shutdown behavior, crash recovery, and the real window driven by keyboard shortcuts. The only expected `qmllint` warning is Qt's `Member "layoutDirection" not found on type "QQmlApplication"`.

## License

[MITNC-1.0](LICENSE). It is source-available, not OSI open source: read who it excludes before using the code.

The theme and translator files follow Omarchy's app templates and [stay under MIT](THIRD_PARTY_NOTICES) (David Heinemeier Hansson).
