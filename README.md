# Radiobird

Radiobird is an internet radio player for the Linux desktop: find a station from anywhere in
the world, play it with one click and keep the ones you like. It is free and open source, with
no ads and no sign-in.

**Status: in development.** There is no window yet and no release; nothing is in a store.

## Building

Radiobird is a Qt 6.11 Widgets app in C++20, built with CMake and Ninja. It plays through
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
`RADIOBIRD_CMAKE_ARGS="-DRADIOBIRD_WERROR=ON" scripts/dev-build.sh` turns warnings into errors,
as CI does. To use a libmpv of your own, name its file in `RADIOBIRD_LIBMPV`.

### Plain build (your system's Qt)

With Qt 6.11 or newer, CMake 3.21 or newer and Ninja installed:

```sh
cmake -S . -B build/host -G Ninja
cmake --build build/host
ctest --test-dir build/host --output-on-failure
```

Qt's Linguist tools (qttools) are needed too. After changing words in the window, refresh the
translation files with `cmake --build build/host --target update_translations`:
`translations/radiobird.ts` is the list a new language starts from, and
`translations/radiobird_en.ts` holds the English plural forms ("1 station", "12 stations").

## Licence

Radiobird is free software under the GNU General Public License, version 3 or later
(`GPL-3.0-or-later`); see `LICENSES/` and `REUSE.toml`. The parts from elsewhere and their
licences are listed in `THIRD_PARTY.md`.
