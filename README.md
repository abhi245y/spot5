<p align="center">
  <img src="docs/icon.png" width="128" alt="Spot5 icon">
</p>

<h1 align="center">Spot5</h1>

<p align="center">
  An unofficial Spotify app for jailbroken PlayStation 5 consoles. Not affiliated with Spotify or Sony.<br>
  Play your music on the TV with the controller, and keep it playing while you play games.
</p>

<p align="center">
  <b><a href="https://discord.gg/khgDKpG7tZ">Join our Discord</a></b> for early updates, test versions and faster help.<br>
  If you like Spot5, you can <b><a href="https://ko-fi.com/abhi245y">buy me a coffee</a></b>.
</p>

<p align="center">
  <a href="https://github.com/abhi245y/spot5/releases/latest"><picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/abhi245y/spot5/stats/download-dark.svg">
    <img src="https://raw.githubusercontent.com/abhi245y/spot5/stats/download-light.svg" alt="Download Spot5" width="320">
  </picture></a>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/platform-PS5%20(homebrew)-1ed760" alt="Platform: PS5 homebrew">
  <img src="https://img.shields.io/badge/firmware-up%20to%2014.42-1ed760" alt="Firmware up to 14.42">
  <img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue" alt="License: GPL-3.0-or-later">
</p>

<p align="center">
  <img src="docs/screenshots/now-playing.jpg" alt="Spot5 Now Playing screen" width="900">
</p>

---

## Features

**Works with free and premium users (new and old).**

**Background play**
- Music goes on in games, on the home screen, and also when you close Spot5 there. On by default; turn it off in **Settings › Playback › Background play**. It needs the ELF loader on port 9021.
- **Control Center menu:** press the PS button and open the Spot5 icon. See a big cover with colours to match. Play, pause, skip, move through the song, shuffle, repeat, change the volume or mute. Scroll through the whole queue with covers in **Up next** and pick a song to jump to it. **Song radio** has 50 similar songs, and you can start with any of them. Open the gear for audio quality, the sleep timer and Stop Spot5.
- Works beside [Dcord](https://github.com/abhi245y/dcord), our Discord app for PS5.
- Quitting from inside Spot5 (hold the touchpad, or **Settings › Quit**) stops the music.

**Your music**
- **Home**, **Your Library**, playlist, album and artist pages.
- **Search** for songs, artists, albums and playlists, with recent searches.
- **Your profile** with your picture, followers, top songs and artists this month, songs you've played lately and your public playlists.
- **Now Playing** with the queue, seeking and repeat for the whole list.
- **Liked Songs and playlists:** press the heart to like a song. Add it to any of your own playlists or take it out from Now Playing, the song menu or the Control Center menu.
- **Lyrics** in time with the song. Choose a line to jump there. On by default.
- **Canvas:** the short looping video some songs have, in the cover's place. Off by default.
- **Song menu** on any song: song radio, go to album or artist, details.
- Names in many scripts, including Japanese, Chinese, Korean, Thai, Arabic, Hebrew and Indian scripts.

**Easy to use**
- Everything works with the controller. No PSN.
- **Updates** from inside Spot5. Choose **Off**, **Ask first** or **Automatic** in **Settings › About › Updates**. Spot5 checks the developer's signature before it installs an update. The update goes in after you close Spot5.
- **What's new** shows the new features after an update, with pictures, and lets you switch them on right there. See it again, or read the **Release notes**, in **Settings › About**.
- [Sign in](#signing-in) once, from the Spotify app on your phone or with a code. Spot5 remembers you.
- Spot5 also shows up as a speaker in Spotify on your phone, tablet or computer.
- Streams at 96, 160 or 320 kbps (up to 160 kbps on free accounts), and **lossless FLAC** on Premium Platinum accounts - a small LOSSLESS chip marks the songs that play lossless.

## Screenshots

| | |
|:---:|:---:|
| <img src="docs/screenshots/control-center.jpg" alt="Control Center menu"> | <img src="docs/screenshots/lyrics.jpg" alt="Lyrics"> |
| Control Center menu | Lyrics |
| <img src="docs/screenshots/canvas.jpg" alt="Canvas"> | <img src="docs/screenshots/home.jpg" alt="Home"> |
| Canvas | Home |
| <img src="docs/screenshots/search.jpg" alt="Search"> | <img src="docs/screenshots/library.jpg" alt="Your Library"> |
| Search | Your Library |
| <img src="docs/screenshots/playlist.jpg" alt="Playlist page"> | <img src="docs/screenshots/artist.jpg" alt="Artist page"> |
| Playlist page | Artist page |
| <img src="docs/screenshots/song-menu.jpg" alt="Song menu"> | <img src="docs/screenshots/sign-in.jpg" alt="First sign-in"> |
| Song menu | First sign-in |
| <img src="docs/screenshots/settings.jpg" alt="Settings"> | <img src="docs/screenshots/now-playing.jpg" alt="Now Playing"> |
| Settings | Now Playing |
| <img src="docs/screenshots/profile.jpg" alt="Your profile"> | <img src="docs/screenshots/whats-new.jpg" alt="What's new"> |
| Your profile | What's new |

## Requirements

- A jailbroken PS5 that runs homebrew apps, firmware up to 14.42. Tested on 13.00 and 14.42; other versions are expected to work, and reports are welcome. You also need:
  - a homebrew launcher that registers apps from `/data/homebrew` (for example etaHEN or ShadowMountPlus);
  - an ELF loader listening on port **9021**, for Background play and for signing in from the Spotify app;
  - FTP access to the console, to copy the app across.
- To sign in: a phone or computer with the Spotify app on the **same network** as the PS5, or any phone or computer with a web browser ([sign in with a code](#signing-in)).

## Installation

1. **Get the app folder.** Download `PPSA99061.zip` from the [Releases](../../releases) page and unzip it, or [build it yourself](#building-from-source).
2. **Copy it to the console.** Upload the `PPSA99061` folder to `/data/homebrew/PPSA99061` over FTP.
   From a source checkout this is one command: `make deploy PS5_HOST=<console IP>`.
3. **Register it.** Use your homebrew launcher to register the folder. A **Spot5** tile appears on the home screen.
4. **Launch Spot5** and [sign in](#signing-in).

## You can also find the app on below stores

- [Prospero store](https://prosperostore.net/app/PPSA99061)
- [Recomp Store](https://recompstore.com/game/PPSA99061)

### Signing in

The first screen offers two ways; use whichever you like.

- **Use the Spotify app.** On a phone on the same network, open Spotify, tap the devices icon and choose **PS5**.
- **Sign in with a code.** Use this if the PS5 never shows up in the Spotify app. Scan the QR code on the TV (or go to [spotify.com/pair](https://spotify.com/pair) and type the code), sign in on Spotify's page and approve. Spot5 never sees your password.

That's it, from now on Spot5 signs in by itself. To log out, open **Settings › Account › Log out**.

> **Note:** deleting the Spot5 tile from the home screen also deletes its folder on the console, including the saved login and settings. You'll need to sign in again after reinstalling.

### Optional configuration

Spot5 needs no configuration file. To override the Spotify client ID it uses, place a `config.json` next to the app on the console:

```json
{ "client_id": "<your client id>" }
```

## Something not working?

Go to **Settings › About** and select **Collect logs**. Connect your phone to the same network as your PS5, then scan the QR code and download the ZIP file. Spot5 hides your username, console name, addresses, keys and song titles in it. Spotify links to songs and playlists stay in the file, but it contains no login details.

Open an [issue](../../issues) and attach the ZIP file, with the homebrew launcher and ELF loader you use and the message on screen.

If Spot5 won't open, copy the logs from the console over FTP:

- `/data/spot5/logs/` — everything in one folder: `app.log` and `app.prev.log` (the app), `core.log` (background play), `shell-loader.log` and `shell-worker.log` (the Control Center card);
- `/data/homebrew/PPSA99061/logs/app.log` — the run before the current one: start Spot5 once more after a problem, then fetch it;
- `/mnt/sandbox/PPSA99061_000/download0/spt/app.log` — the current run, only while Spot5 is open;

These files are unedited and show your Spotify username, console name and song titles, so check them before sharing. They hold no password or login. Add your firmware version and the Spot5 version (Settings › About).

## Using Spot5

| Where | Button | Action |
|---|---|---|
| Anywhere | Touchpad (tap) | Open / close Settings |
| Anywhere | Touchpad (hold 2 s) | Quit Spot5 |
| Anywhere | L3 (press the left stick) | Play / pause |
| Any song | Options | Song menu: song radio, go to album or artist, details |
| Home, Library, Search, your profile | L1 / R1 | Move between them |
| Home, Library | R3 | Refresh |
| Home, Library, Search, your profile, pages | △ | Open Now Playing |
| Your Library | L2 / R2, □ | Filter, sort |
| Playlist page | ✕ / L1, R1 | Play from the selected song / scroll a page |
| Now Playing | ✕ | Press the selected button: previous, play / pause, next, repeat the list |
| Now Playing, progress bar | ← / → | Seek 5 s |
| Now Playing | L2 / R2 | Seek 15 s |
| Now Playing | □ | Switch between Up next, Lyrics and cover only |
| Now Playing, timed lyrics | ✕ | Jump to the selected line |
| Settings | L2 / R2 | Previous / next category |
| Everywhere | ◯ | Back |
| Playlist, album, artist pages | ◯ (hold) | Straight to Home |

### Settings

- **Playback** — audio quality (96, 160 or 320 kbps, plus **Lossless** when your Spotify plan is Premium Platinum), volume, whether your phone controls the music volume, **Background play** (on by default; switching stops the song), **Control Center card** (on by default, used with Background play) and **Lyrics** (on by default).
- **Device** — the name shown in Spotify's device list, and the time zone for Home.
- **Account** — who is signed in, *Log out*, and *Song note* (off by default; a note of the current song for other apps on the console).
- **Display** — resolution (1080p, 1440p, 4K), reduce motion, **Canvas** (off by default; also off while Reduce motion is on) and how the song menu opens.
- **About** — version details, *Updates*, *What's new*, *Release notes*, *Collect logs*, *Clear cache* and *Reset all settings*.
- **Quit** — stop the music and close Spot5.

Lyrics come from [LRCLIB](https://lrclib.net) and Lastwave Lyrics. When Lyrics is on, LRCLIB gets the song's title, artist, album and length; Lastwave Lyrics gets the same without the album.

## Known limitations

- With Background play off, music stops when you start a game.
- Spotify DJ can't be played.
- Some consoles had no sound. This should be fixed in 1.2.0; if you still see **No sound output** or hear nothing, please tell us.
- Emoji, and scripts Spot5 has no letters for, show `?`. Chinese titles can mix two letter styles.

## In the works

- More than one Spotify account on one console
- Quieter music during a Dcord call

## Roadmap

Spot5 grows in small releases.

- ✅ **v1.0.0** — first release: Home, Your Library, playlist, album and artist pages, Now Playing, Settings, sign-in from your phone, Spotify Connect.
- ✅ **v1.1.0** — faster artwork, names in more languages, button hints.
- ✅ **v1.2.0** — Background play with the Control Center card, sign-in with a code, Search, Lyrics, Canvas, song menu, repeat.
- ✅ **v1.2.1** — Fixed issue with playback for newer Premium accounts, 1440p startup fallback, Spotify display-name & PS5 console-name detection, Punjabi/Gujarati script fonts, session and log hardening.
- ✅ **v1.3.0** — Updates from inside Spot5, your profile, lossless audio, playback on free accounts, a new look and launch screen, What's new, a new Control Center menu, and saving songs to Liked Songs and playlists.

## Releases and branches

- `main` always holds the latest tested code; every release is a tag on it (`v1.0.0`, `v1.1.0`, ...) with a [GitHub Release](../../releases) carrying the ready-to-install `PPSA99061.zip`.
- Each new feature is built on its own `feature/<name>` branch and merged into `main` through a pull request once it works on a console.
- Version numbers follow [Semantic Versioning](https://semver.org/): new features raise the minor number, fixes the patch number. The console shows the same version in Settings › About.

## Building from source

Spot5 builds on Linux (or WSL) and fetches its PS5 toolchain itself.

**Prerequisites:** Clang (18 or newer; set `PS5_CLANG` to choose one), `llvm-ar`, `ninja`, `make`, `python3`, `curl`, `wget`, `unzip`, `tar`, `xz` and `sha256sum`.

```sh
git clone <this repository> spot5
cd spot5
make                                   # SDKs, dependencies, app and payloads
make deploy PS5_HOST=192.168.1.2       # copy to /data/homebrew/PPSA99061 over FTP
```

The first `make` downloads the pinned [PS5 payload SDK](https://github.com/ps5-payload-dev/sdk) and the ps5-opengl SDK into `.deps/`, then builds mbedTLS, libwebp and the vendored cspot/bell libraries. The result is `dist/PPSA99061/` and `dist/PPSA99061.zip`.

**Developing without a console:** `tools/preview.sh` renders every screen on the PC (Mesa, no GPU needed) to `build/preview/`. Host tests for the Home and Library parsers, text layout, signing in, search, the pairing helper, connecting and playback failures are described at the top of the files in `tests/`.

### Repository layout

| Path | What's there |
|---|---|
| `src/app/` | App start-up, the controller thread, configuration and settings |
| `src/service/` | The Spotify side: session, Home, Library, pages, covers and pairing |
| `src/screens/` | Every screen: launch, Home, Library, Search, playlist, artist, Now Playing, Settings |
| `src/ui/`, `src/gfx/`, `src/audio/` | The UI kit, renderer and audio output |
| `helper/` | Payloads started through the ELF loader: the pairing helper and the Background play core |
| `shell/` | The Background play part inside SceShellUI: sound output and the Control Center card (see `shell/README.md`) |
| `third_party/cspot/` | The cspot and bell sources Spot5 is built on (see `VERSION`) |
| `assets/`, `sce_sys/` | Fonts, logo, certificates, icon and the app's `param.json` |
| `tools/` | Build, deploy, preview and icon scripts |

## Credits

Spot5 stands on the work of many open-source projects. Thank you to their authors and contributors:

- [**cspot**](https://github.com/feelfreelinux/cspot) by feelfreelinux and contributors, and its maintained fork by [philippe44](https://github.com/philippe44/cspot) — the Spotify Connect engine (GPL-3.0).
- [**bell**](https://github.com/philippe44/bell) — cspot's networking, TLS and HTTP layer, with
  [nanopb](https://github.com/nanopb/nanopb) (zlib),
  [nlohmann/json](https://github.com/nlohmann/json) (MIT),
  [CivetWeb](https://github.com/civetweb/civetweb) (MIT),
  [Tremor](https://xiph.org/vorbis/) by Xiph.org (BSD),
  [picohttpparser](https://github.com/h2o/picohttpparser) (MIT),
  [tiny-AES-c](https://github.com/kokke/tiny-AES-c) (public domain) and
  [tinysvcmdns](https://github.com/geekman/tinysvcmdns) by Darell Tan (BSD), used by the pairing helper.
- [**librespot**](https://github.com/librespot-org/librespot) — the public client ID Spot5 uses by default.
- [**ps5-homebrew-ui**](https://github.com/blackbearreloaded/ps5-homebrew-ui) and the
  [**PS5 Native App Boilerplate**](https://github.com/blackbearreloaded/ps5-native-app-boilerplate) by BlackBearReloaded — the UI kit, renderer and native app foundation (GPL-3.0).
- [**ps5-opengl**](https://github.com/blackbearreloaded/ps5-opengl) with [Mesa](https://mesa3d.org/) — OpenGL 4.6 on the PS5.
- [**PS5 payload SDK**](https://github.com/ps5-payload-dev/sdk) and [**elfldr**](https://github.com/ps5-payload-dev/elfldr) by John Törnblom and contributors.
- [**SharpProspero**](https://github.com/SvenGDK/SharpProspero) by SvenGDK — the basis of the ELF converter in `tooling/native/`.
- [**Mbed TLS**](https://github.com/Mbed-TLS/mbedtls) (Apache-2.0) and [**libwebp**](https://chromium.googlesource.com/webm/libwebp) (BSD).
- [**stb**](https://github.com/nothings/stb) by Sean Barrett (public domain / MIT).
- Typefaces [Inter](https://github.com/rsms/inter), [Montserrat](https://github.com/JulietaUla/Montserrat) and [DejaVu](https://dejavu-fonts.github.io/) (SIL OFL / Bitstream Vera).
- Inigo Quilez's [2D distance functions](https://iquilezles.org/articles/distfunctions2d/) (MIT), used by the shape shader.

Full licence details are in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

## License

Spot5 is free software, released under the [GNU General Public License v3.0 or later](LICENSE).

Spot5 is an independent project for personal use. It is not affiliated with, endorsed by or sponsored by Spotify AB or Sony Interactive Entertainment. Spotify is a trademark of Spotify AB; PlayStation and PS5 are trademarks of Sony Interactive Entertainment Inc.
