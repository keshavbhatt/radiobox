#!/usr/bin/env bash
# Grabs the window in named states into a folder, headless, on the fake data, with a home and a
# profile that are thrown away afterwards. For comparing with the mocks.
#
#   scripts/screenshots.sh <folder>                      every screen, dark and light, both sizes
#   scripts/screenshots.sh <folder> home bar-connecting  only these, dark and light, both sizes
#   THEMES=dark SIZES=1280x800 scripts/screenshots.sh <folder> menu-main
#
# A screen is home, home-hover, home-first, browse, favourites, history, recordings,
# now-playing, settings, menu-main, menu-station, or bar-<state> with a state of the playing bar
# (nothing, stopped, connecting, playing, nosong, reconnecting, error, recording, sleep,
# equalizer, rec-wait, saving, muted). A screen may also be given as <name>=<step>;<step> with the steps
# of RADIOBOX_DEBUG_OPEN (src/app/debug_hooks.h). Pictures are <screen>-<theme>-<width>.png.
# Uses the build in RADIOBOX_BUILD_DIR (build/app by default) and the invented stations of the
# mocks (--demo); REAL=1 grabs the real station list instead.
set -euo pipefail

DIR="$(cd "$(dirname "$0")/.." && pwd)"
[ $# -ge 1 ] || { sed -n '2,16p' "$0" >&2; exit 2; }
out="$(mkdir -p "$1" && cd "$1" && pwd)"
shift

declare -A STEPS=(
    [home]="home" [home-hover]="home:hover" [home-first]="home:first-start"
    [browse]="browse" [favourites]="favourites" [history]="history" [recordings]="recordings"
    [now-playing]="now-playing" [settings]="settings"
    [menu-main]="menu:main" [menu-station]="menu:station"
)
# The shell page of the mocks by its index, then states it does not draw.
STEPS+=(
    [shell-0]="home:first-start;shell:welcome" [shell-1]="bar:playing;menu:main"
    [shell-2]="bar:playing;player:alarm-on;menu:main" [shell-3]="bar:playing;shell:tray"
    [shell-4]="bar:playing;shell:close" [shell-5]="bar:playing;shell:settings-0"
    [shell-6]="bar:playing;shell:settings-1" [shell-7]="bar:playing;shell:settings-2"
    [shell-8]="bar:playing;shell:settings-2-end" [shell-9]="bar:playing;shell:settings-3"
    [shell-10]="bar:playing;shell:shortcuts" [shell-appearance]="bar:playing;shell:settings-4"
    [shell-11]="bar:playing;shell:list-updating;shell:settings-2"
    [shell-12]="bar:playing;shell:list-failed;shell:settings-2" [shell-13]="bar:playing;shell:hidden"
    [shell-14]="bar:playing;shell:notray;shell:settings-3" [shell-15]="bar:playing;shell:settings-5"
    [shell-whatsnew]="bar:playing;shell:whatsnew" [shell-about]="bar:playing;shell:about"
    [shell-report]="bar:playing;shell:report" [shell-moreapps]="bar:playing;shell:moreapps"
)
for state in nothing stopped connecting playing nosong reconnecting error recording sleep equalizer rec-wait saving muted; do
    STEPS[bar-$state]="bar:$state"
done

screens=("$@")
if [ ${#screens[@]} -eq 0 ]; then
    mapfile -t screens < <(printf '%s\n' "${!STEPS[@]}" | sort)
fi
read -r -a themes <<< "${THEMES:-dark light}"
read -r -a sizes <<< "${SIZES:-1280x800 1024x640}"

home="$(mktemp -d)"
trap 'rm -rf "$home"' EXIT
mkdir -m 700 -p "$home/run"
# The offscreen screen is 800 by 600 unless told otherwise, and a menu is kept on its screen.
cat > "$home/screen.json" <<'JSON'
{ "screens": [ { "name": "grab", "x": 0, "y": 0, "width": 2560, "height": 1600, "logicalDpi": 96, "dpr": 1 } ] }
JSON
demo=(--demo)
[ "${REAL:-0}" = 1 ] && demo=()
failed=0
for screen in "${screens[@]}"; do
    if [[ "$screen" == *=* ]]; then
        steps="${screen#*=}"
        screen="${screen%%=*}"
    else
        steps="${STEPS[$screen]:-}"
    fi
    if [ -z "$steps" ]; then
        echo "no screen called $screen" >&2
        failed=1
        continue
    fi
    for theme in "${themes[@]}"; do
        for size in "${sizes[@]}"; do
            file="$out/$screen-$theme-${size%x*}.png"
            rm -f "$file"
            log="$home/log"
            HOME="$home" XDG_CONFIG_HOME="$home/config" XDG_DATA_HOME="$home/data" XDG_CACHE_HOME="$home/cache" \
                XDG_RUNTIME_DIR="$home/run" QT_QPA_PLATFORM="offscreen:configfile=$home/screen.json" QT_QPA_PLATFORMTHEME=none \
                RADIOBOX_DEBUG_THEME="$theme" RADIOBOX_DEBUG_WINDOW_SIZE="$size" \
                RADIOBOX_DEBUG_OPEN="$steps" RADIOBOX_DEBUG_GRAB="$file" RADIOBOX_DEBUG_GRAB_MS=600 \
                timeout 60 "$DIR/scripts/dev-run.sh" -- --profile screenshots "${demo[@]}" > "$log" 2>&1 || true
            grep -E "fault:|RADIOBOX_DEBUG_OPEN|Warning|warning" "$log" >&2 || true
            if [ -f "$file" ]; then
                echo "$file"
            else
                tail -n 20 "$log" >&2
                echo "no picture: $screen $theme $size" >&2
                failed=1
            fi
        done
    done
done
exit $failed
