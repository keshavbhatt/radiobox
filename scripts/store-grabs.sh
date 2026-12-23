#!/bin/bash
# Grabs the store screenshots at 1920 x 1080, dark but for the first, from the demo stations (made-up names, covers and
# logos, DOCS/mocks/rb/img/logos/make_logos.py; no real station's logo), into dist/screenshots/1920x1080. Run from the repository.
set -euo pipefail
out=dist/screenshots/1920x1080
covers=$PWD/DOCS/mocks/rb/img
mkdir -p "$out"
grab() {
    # Times as the approved pictures show them (24 hours), whatever the locale of whoever grabs.
    LC_ALL='' LC_TIME=en_GB.UTF-8 RADIOBOX_DEMO_LOGOS="$covers/logos" QT_SCALE_FACTOR=1.25 RADIOBOX_DEBUG_THEME="${3:-dark}" RADIOBOX_DEBUG_WINDOW_SIZE=1536x864 \
        RADIOBOX_DEBUG_OPEN="$2" RADIOBOX_DEBUG_GRAB="$out/$1.png" QT_QPA_PLATFORM=offscreen \
        timeout -s KILL 60 scripts/dev-run.sh -- --profile store-grabs --demo >/dev/null 2>&1 || true
    [ -s "$out/$1.png" ] || { echo "no grab: $1" >&2; exit 1; }
}
grab 01-now-playing "bar:playing;cover:$covers/cover-lyon.jpg;now-playing;wait:1800" light
grab 02-home "home;wait:1500"
grab 03-search "search:jazz;wait:1800"
grab 04-favourites "fav:list;wait:1500"
grab 05-history "hist:songs;wait:1500"
grab 06-full-screen "bar:playing;cover:$covers/cover-a.jpg;now-playing;player:viz-glow;player:full;wait:1800"
grab 07-dark "bar:playing;cover:$covers/cover-a.jpg;now-playing;player:viz-lights;wait:1800"
