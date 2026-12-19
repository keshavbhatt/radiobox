# Third-party software

What Radiobird is built with or carries, and under which licence. The program itself is
GPL-3.0-or-later.

| Component | Licence | Where | Used for |
|---|---|---|---|
| Qt 6.11 (Core, Network, Widgets, Gui, Svg, Test) | LGPL-3.0-only | the system, or the KDE runtime of the snap and the Flatpak | the program |
| libmpv 2 (client API 2.5) | GPL-2.0-or-later, or LGPL-2.1-or-later when built without its GPL parts | loaded while the app runs: the system's, or the one in the package | playing streams |
| FFmpeg 8.1.4 (libavcodec, libavformat, libavfilter, libavutil, libswresample, libswscale) | LGPL-2.1-or-later | linked into the packages' libmpv, built from `packaging/player` | stream protocols, decoders, recording, the sound filters |
| libplacebo | LGPL-2.1-or-later | the snap (Ubuntu's), built into the Flatpak and the Windows libmpv | required by libmpv |
| libass 0.17 | ISC | the snap (Ubuntu's), built into the Flatpak and the Windows libmpv | required by libmpv |
| FreeType 2.14.1, FriBidi 1.0.16, HarfBuzz 12.2.0 | FTL, LGPL-2.1-or-later, MIT | built into the Windows libmpv only (libass needs them) | text shaping for libass |
| GnuTLS | LGPL-2.1-or-later | the system on Linux (Windows uses its own Schannel) | HTTPS streams |
| mpv client headers `client.h` and `render.h` 0.41.0 | ISC | `libs/mpv/include` | calling libmpv; the render call feeds the visualizer |
| ktechpit-style | MIT | `libs/ktechpit-style` (git subtree) | the look and the shared sheets |
| Lucide icons, in ktechpit-style and the app | ISC | `libs/ktechpit-style/resources/icons`, `src/ui/resources/glyphs` | interface icons |
| KtechpitApps | MIT | `libs/ktechpit-apps` (git subtree) | "More apps from Ktechpit" |

Licence texts are in `LICENSES/`; `REUSE.toml` maps every file to its licence.

The app loads libmpv while it runs and links nothing of it. A dev build uses the computer's own
libmpv; to use another build, name its file in the environment variable `RADIOBIRD_LIBMPV`.
The snap, the Flatpak and the Windows package carry a libmpv built without its GPL parts from
the pinned sources in `packaging/player/sources.tsv`, with the licence texts of everything inside
it under `share/licenses`; the AUR package uses the distribution's mpv.
