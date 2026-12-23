# Flathub submission: com.ktechpit.radiobox

Prepared 2026-12-23 from `studio/templates/flathub-pr.md`. The branch `com.ktechpit.radiobox`
in `DCode/other/flathub` (from `upstream/new-pr`) holds `com.ktechpit.radiobox.yml` only, a
copy of `packaging/flatpak/com.ktechpit.radiobox.yml`. No `flathub.json`: Flathub builds
x86_64 and aarch64.

The owner pushes and opens the PR himself (Flathub's policy: no AI tool opens a submission PR
or writes its commit message; reword the local commit `Add com.ktechpit.radiobox` first if
wanted, with `git commit --amend`).

    cd /home/commander/DCode/other/flathub
    git push origin com.ktechpit.radiobox
    gh pr create --repo flathub/flathub --base new-pr --head keshavbhatt:com.ktechpit.radiobox --title "Add com.ktechpit.radiobox" --web

Before opening: attach the screen recording, and write the generative AI line in your own words
(both marked TODO below).

## Title

Add com.ktechpit.radiobox

## Body

### Checklist answers

- Please describe the application briefly: Radiobox is an internet radio player for the
  desktop. It finds and plays more than 64,000 live stations from the Radio Browser directory,
  shows the song playing with its album cover, keeps favourites in folders and records songs
  from the radio.
- Video: TODO attach the screen recording of the app at work (Radiobox has no
  `scripts/demo-tour.sh`; record by hand: search, play, the cover and visualizer, a favourite).
- Flatpak ID follows the rules: yes, `com.ktechpit.radiobox`; ktechpit.com is mine and
  verified (com.ktechpit.red, com.ktechpit.pixelfx and other apps of mine are on Flathub).
- Read and followed the requirements and the submission guide: yes.
- I am a developer of the project: yes.

### Notes for reviewers

- Licence: GPL-3.0-or-later. The manifest builds the release tag v1.0.0 of
  https://github.com/keshavbhatt/radiobox from source, pinned to its commit, with
  `x-checker-data` for later tags.
- Development history: the repository is public since 2026-12-22, and 1.0.0 is on the Snap
  Store stable channel since the same day.
- The player library: libmpv 0.41.0 is built for sound only, with a static FFmpeg 8.1.4
  limited to the radio protocols, demuxers and audio decoders it needs, linked into libmpv and
  kept private to it (`-Wl,-Bsymbolic,--exclude-libs,ALL`). libass 0.17.5 and a minimal
  libplacebo v7.387.0 are built because the KDE 6.11 runtime has neither and mpv needs both.
  Every source is pinned by sha256 or by tag and commit. The app loads libmpv at run time.
- Permissions:
  - `--share=network`: the station streams, the station list from radio-browser.info and the
    album covers.
  - `--share=ipc`, `--socket=wayland`, `--socket=fallback-x11`: the window.
  - `--socket=pulseaudio`: the sound, through PulseAudio or PipeWire's PulseAudio service.
  - `--filesystem=xdg-music/Radiobox:create`: recordings are saved in Music/Radiobox by
    default; any other folder is chosen through the file chooser portal.
  - `--own-name=org.mpris.MediaPlayer2.radiobox`: the desktop's media controls (MPRIS); 1.0.0
    registers this name.
  - `--talk-name=org.kde.StatusNotifierWatcher`: the tray icon that keeps the radio playing
    when the window is closed.
  - `--talk-name=org.freedesktop.Notifications`: a notice when the song changes or a
    recording is saved; both can be turned off.
- What the app fetches at run time, all over Qt's network stack with certificate checks:
  the station list from radio-browser.info (refreshed daily and kept in a local database),
  station logos, album covers from MusicBrainz and the Cover Art Archive, iTunes or Deezer, and
  the list of my other apps from ktechpit.com when the user opens that page. It downloads and
  runs no code. The Flatpak starts without a bundled station list (the builders are offline)
  and fetches it at the first start.
- Generative AI disclosure: TODO in your own words.
