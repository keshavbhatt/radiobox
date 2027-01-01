<p align="center"><img src="dist/screenshots/banner.png" alt="Radiobox, an internet radio player for the desktop"></p>

# Radiobox: internet radio player for Linux

Radiobox is a free internet radio player for the Linux desktop. Listen to online radio, FM
radio and web radio from every country: more than 66,000 live stations playing music, news,
talk and sport. Find a station as you type, play it with one click, keep your favourites in
folders and record songs from the radio.

<p align="center">
  <a href="https://snapcraft.io/radiobox"><img src="dist/screenshots/badges/snap-store.png" alt="Get it from the Snap Store" height="56"></a>
  <a href="https://apps.microsoft.com/detail/9PLWPS67JLSN"><img src="dist/screenshots/badges/microsoft-store.png" alt="Get it from the Microsoft Store" height="56"></a>
  <a href="https://github.com/keshavbhatt/radiobox/releases/latest"><img src="dist/screenshots/badges/appimage.png" alt="Download the AppImage" height="56"></a>
</p>

<!-- screenshots:lead:begin -->
![Internet radio from every country](dist/screenshots/1920x1080/01-now-playing.png)

<p align="center">Now playing: the station, the song and its album cover, the songs played earlier on the station and a visualizer, all in the colours of the cover.</p>
<!-- screenshots:lead:end -->

## Install on Linux

On any Linux distribution with [snap](https://snapcraft.io/docs/installing-snapd):

```sh
sudo snap install radiobox
```

To try the newest build before it is released:

```sh
sudo snap install radiobox --edge     # or, when already installed:
sudo snap refresh radiobox --edge
```

Start it from the applications menu, or run `radiobox`. Updates arrive by themselves.

Or, with nothing to install, the AppImage from the
[latest release](https://github.com/keshavbhatt/radiobox/releases/latest) (x86_64, distributions
from 2022 on):

```sh
chmod +x radiobox-*-x86_64.AppImage
./radiobox-*-x86_64.AppImage
```

It does not update itself: download the file of each new release and delete the old one. Your
settings and favourites stay.

## Install on Windows

Get Radiobox from the [Microsoft Store](https://apps.microsoft.com/detail/9PLWPS67JLSN). Updates arrive through the Store.

## Features

- **World radio:** stations by country, language and style, FM stations as they broadcast
  online, and stations that are only on the internet. Search as you type, forgiving of typos
  and accents, with filters for country, language, style, quality and format.
- **Works offline:** the station list from the Radio Browser community is kept on your
  computer, so search is instant. Add any station by its stream or playlist address.
- **Now playing:** the song and artist, the album cover, the songs played earlier on the
  station, and the player in the cover's colours.
- **Music visualizer** in seven looks, in the window or full screen.
- **Sound:** a 10 band equalizer with ready-made sounds, the same loudness on every station,
  the stream quality and the speakers or headphones of your choice.
- **Favourites** in folders of your own; play the first nine with Ctrl+1 to Ctrl+9. Import
  M3U, PLS, OPML and JSON playlists, and back your favourites up.
- **Radio recorder:** record each song as its own file, named after the artist and title, with
  no loss of quality.
- **Song history:** every song you heard, with the time and the station, to search, copy, look
  up or export.
- **Alarm clock and sleep timer:** wake up to a station, fall asleep to one.
- **On your desktop:** media keys and the desktop's media controls, song notifications, a mini
  player, the tray, dark and light themes with eight accent colours, and a command line.

<!-- screenshots:begin -->
| | |
|---|---|
| ![Your stations, one click away](dist/screenshots/1920x1080/02-home.png)<br>Home: your favourite stations, the ones you played lately and the radio stations popular in your country. | ![Find a station as you type](dist/screenshots/1920x1080/03-search.png)<br>Search tens of thousands of online radio stations by name, place or style, and filter by country, language, style, quality and format. |
| ![Favourites in folders](dist/screenshots/1920x1080/04-favourites.png)<br>Favourite stations in folders of your own, as cards or a list; the first nine play with Ctrl+1 to Ctrl+9. | ![Every song you heard](dist/screenshots/1920x1080/05-history.png)<br>History keeps every song you heard on the radio, with the time and the station, to search, copy, look up on the web or export. |
| ![A visualizer that moves with the music](dist/screenshots/1920x1080/06-full-screen.png)<br>The music visualizer full screen, here the Glow look: seven looks in all, from bars and a wave to a ring and amplifier lights. | ![Light or dark, in your colours](dist/screenshots/1920x1080/07-dark.png)<br>The dark theme with the Amplifier lights visualizer: choose light or dark, one of eight accent colours and the size of the text. |
<!-- screenshots:end -->

## Help

- [Changes](CHANGELOG.md)
- Found a bug or miss something? [Open an issue](https://github.com/keshavbhatt/radiobox/issues).

## Building

Radiobox is a Qt 6.11 Widgets app in C++20, built with CMake and Ninja. It plays through
libmpv, which it loads while it runs: without it everything but playing works.

### Development build (the Qt the snap ships)

On any Linux with snapd, against the KDE Qt 6.11 SDK and runtime snaps:

```sh
sudo snap install kde-qt6-core24-sdk kf6-core24 mesa-2404
sudo snap install cmake --classic
scripts/dev-build.sh --tests      # build into build/app and run the tests
scripts/dev-run.sh -- --version   # run the build
scripts/dev-run.sh -- --profile scratch
```

Use `--profile <name>` for every test run, so your own settings are never touched.
`RADIOBOX_CMAKE_ARGS="-DRADIOBOX_WERROR=ON" scripts/dev-build.sh` turns warnings into errors,
as CI does. To use a libmpv of your own, name its file in `RADIOBOX_LIBMPV`.

### Plain build (your system's Qt)

With Qt 6.11 or newer, CMake 3.21 or newer and Ninja installed:

```sh
cmake -S . -B build/host -G Ninja
cmake --build build/host
ctest --test-dir build/host --output-on-failure
```

Qt's Linguist tools (qttools) are needed too. After changing words in the window, refresh the
translation files with `cmake --build build/host --target update_translations`:
`translations/radiobox.ts` is the list a new language starts from, and
`translations/radiobox_en.ts` holds the English plural forms ("1 station", "12 stations").

## Licence

Radiobox is free software under the GNU General Public License, version 3 or later
(`GPL-3.0-or-later`); see [LICENSE](LICENSE) and [LICENSING.md](LICENSING.md). The parts from
elsewhere and their licences are listed in `THIRD_PARTY.md`, and `REUSE.toml` maps every file
to its licence.
