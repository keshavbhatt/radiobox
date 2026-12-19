# Packaging

Radiobird is packaged as a snap, a Flatpak, a Windows MSIX for the Microsoft Store and an AUR
package. The snap and the MSIX are built by GitHub Actions; the Flatpak by Flathub.

| Package | Files | Player library |
|---|---|---|
| Snap | `snap/snapcraft.yaml`, `.github/workflows/snap.yml` | its own libmpv |
| Flatpak | `packaging/flatpak/com.ktechpit.radiobird.yml` | its own libmpv (modules) |
| Windows MSIX | `packaging/windows/`, `.github/workflows/windows.yml` | its own `libmpv-2.dll` |
| AUR | `packaging/aur/PKGBUILD` (`radiobird-git`) | the distribution's mpv |

## The player library

The app loads libmpv while it runs. The snap, the Flatpak and the MSIX carry one built for
sound only: `packaging/player/build-libmpv.sh` builds FFmpeg with just the protocols, formats,
codecs and filters internet radio needs (HTTP, HTTPS, HLS; MP3, AAC and HE-AAC, Opus, Vorbis,
FLAC; the recording formats; the equalizer, loudness and visualizer filters), links it into
libmpv statically, and builds mpv without its GPL parts and without video outputs, keeping the
software render API the visualizer uses. Its sources are pinned with SHA-256 (or a git commit)
in `packaging/player/sources.tsv`.

```
packaging/player/build-libmpv.sh linux <work dir> <prefix> [<libdir>]   # libmpv.so.2
packaging/player/build-libmpv.sh mingw64 <work dir> <prefix>            # libmpv-2.dll, cross-built
packaging/player/build-libmpv.sh ffmpeg-flags linux                     # the options it uses
```

The Flatpak manifest lists the same sources and options as modules; after changing either,
run `python3 packaging/player/check.py` (CI does too), which fails when they differ.

## Station list

The packages ship the station list the app starts with (`data/stations.seed`, made by
`scripts/fetch-stations.py` while building). Flathub builds without network, so the Flatpak
fetches it at the first start instead.

## Checks without building

```
snapcraft expand-extensions
flatpak run --command=flatpak-builder-lint org.flatpak.Builder manifest packaging/flatpak/com.ktechpit.radiobird.yml
appstreamcli validate --pedantic dist/linux/com.ktechpit.radiobird.metainfo.xml
desktop-file-validate dist/linux/com.ktechpit.radiobird.desktop
python3 packaging/player/check.py
namcap packaging/aur/PKGBUILD
```

## Windows logos

`packaging/windows/make-assets.sh` draws `packaging/windows/Assets` from the app icon; run it
when the icon changes.
