# Changelog

All notable changes to Radiobox are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/).

## [0.1.0] - unreleased

The first version of Radiobox, in development.

### Added

- **More than 64,000 stations**, found by name, place or style as you type, with filters for
  country, language, style, quality and format, and sorted by popularity, votes, what is
  trending or name. Home shows your favourites, what you played and what is popular where you
  are; Browse goes by style, country and language. Show all beside a shelf opens all of it.
- **Favourites** in folders of your own, **History** of the songs and stations you heard
  (searchable, with export), and stations added by their address. Favourites come in from
  playlists, and go out as a backup.
- **Now playing**: the station, the song and its cover (from MusicBrainz, iTunes or Deezer; a
  remix or an edit with no cover of its own shows the song's), the songs played before on the station (Show all lists every one History keeps) and a
  choice of the station's streams. It slides up
  from the playing bar; a click on the bar's picture opens it and closes it again. A backdrop in
  the colours of the song's cover is on at first (Settings, Appearance turns it off), and so is
  the player in the cover's colours: Now playing, the playing bar under it, the Radiobox icon in the
  side panel and the small player take their accent from the cover, fading as the song changes. The station's
  picture shows until a cover is found, which then fades in; a small station logo is shown sharp
  on its own colours, never stretched to a blur.
- **A visualizer that moves with the sound**, in seven looks or off: bars, a wave, fading bars, a
  ring, a glow, a mirror and lights in columns; also full screen.
- **A sleep timer**, **a wake-up alarm** that plays a station, **an equalizer** and the same
  loudness on every station, and **a small player** that stays on top. The wheel over the
  sound button changes the volume.
- **Start from the command line**: `radiobox --version` shows the version, and
  `radiobox --profile <name>` keeps settings and data apart from the usual ones.
  `radiobox --play-stop` and `radiobox --next` play, stop or change to the next favourite
  (also from the launcher's menu), and `radiobox <address, playlist file or words>` adds the
  station, imports the list or looks for the words. Playlist files open with Radiobox.
- **A welcome at the first start**: where you are and what you listen to, for Home.
- **A radio recorder**: the sound as the station sends it, each song as its own file named
  after the artist and title, or one file until you stop. Playing another station or pressing
  Stop ends the recording, and Radiobox says what it saved.
- **Radiobox always shows what it is doing**: setting up the station list at the first start,
  updating it, checking imported stations, restoring a backup, a vote, the sleep timer's last
  minute and the alarm.
- **Settings** for playing, recording, the station list, the desktop and the look (dark at
  first, or light, or as the desktop is), with eight accent colours to choose from, each kept
  and used at once. What Radiobox sends, and where, has a switch of its own for each.
- **The tray**: closing the window keeps the station playing, and the radio by the clock
  plays, stops, records, changes to one of the first nine favourites, sets the sleep timer
  and quits. Radiobox can start with the computer, in the tray.
- **Keyboard shortcuts** for playing, the stations and the window, listed in Keyboard
  shortcuts and in Settings.
