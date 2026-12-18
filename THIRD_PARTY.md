# Third-party software

What Radiobird is built with or carries, and under which licence. The program itself is
GPL-3.0-or-later.

| Component | Licence | Where | Used for |
|---|---|---|---|
| Qt 6.11 (Core, Network, Widgets, Gui, Svg, Test) | LGPL-3.0-only | the system, or the KDE runtime of the snap and the Flatpak | the program |
| libmpv 2 (client API 2.5) | GPL-2.0-or-later, or LGPL-2.1-or-later when built without its GPL parts | loaded while the app runs: the system's, or the one in the package | playing streams |
| mpv client headers `client.h` and `render.h` 0.41.0 | ISC | `libs/mpv/include` | calling libmpv; the render call feeds the visualizer |
| ktechpit-style | MIT | `libs/ktechpit-style` (git subtree) | the look and the shared sheets |
| Lucide icons, in ktechpit-style and the app | ISC | `libs/ktechpit-style/resources/icons`, `src/ui/resources/glyphs` | interface icons |
| KtechpitApps | MIT | `libs/ktechpit-apps` (git subtree) | "More apps from Ktechpit" |

Licence texts are in `LICENSES/`; `REUSE.toml` maps every file to its licence.

The app loads libmpv while it runs and links nothing of it. A dev build uses the computer's own
libmpv; to use another build, name its file in the environment variable `RADIOBIRD_LIBMPV`.
