#!/usr/bin/env bash
# Builds the player library (libmpv) for the packages from the pinned sources in sources.tsv.
# FFmpeg is cut down to what internet radio needs and linked into libmpv statically; mpv is built
# without its video outputs, keeping the software render API the visualizer draws from.
#
#   build-libmpv.sh linux <work dir> <prefix> [<libdir>]  libmpv.so.2, installed under DESTDIR
#   build-libmpv.sh linux-deps <work dir> <prefix>        libplacebo and libass for linux, see below
#   build-libmpv.sh mingw64 <work dir> <prefix>           libmpv-2.dll in <prefix>/bin, built on
#                                                         Linux with the MinGW-w64 cross compiler
#   build-libmpv.sh ffmpeg-flags <linux|mingw64>          the FFmpeg configure options
#   build-libmpv.sh mpv-flags <linux|mingw64>             the mpv meson options
#
# linux takes libass, libplacebo, the sound servers' client libraries, GnuTLS and zlib from the
# system through pkg-config. mingw64 also builds libass with its font libraries and libplacebo,
# all static, so the DLL needs nothing but Windows itself.
#
# Where the system's libplacebo or libass is older than mpv needs (Ubuntu 22.04, the AppImage's
# base), linux-deps builds both first from the pins into <work dir>/deps, where linux finds them
# with the same work dir, and installs the two shared libraries into <prefix>/lib under DESTDIR
# with their licences. harfbuzz and fribidi are linked into libass and hidden there, so a
# program's own copies of them never meet these. MPV_PIPEWIRE=disabled leaves out mpv's PipeWire
# output where the system's PipeWire is too old for it; its PulseAudio output plays through
# PipeWire as well.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
pins="$here/sources.tsv"
jobs=$(nproc 2>/dev/null || echo 2)
cross=x86_64-w64-mingw32

ffmpeg_flags() {
    local platform="$1"
    # shellcheck disable=SC2054 # the commas belong to the options
    local flags=(
        --enable-static --disable-shared --enable-pic
        --disable-programs --disable-doc --disable-debug
        --disable-autodetect --disable-iconv --disable-avdevice
        --disable-everything
        # Streams: plain and TLS HTTP (ICY metadata is part of http), HLS with AES-128 segments.
        # file is for writing recordings (mpv's dump-cache opens its output through it); the app
        # never gives the player an address that is not http, https, mms, rtsp or rtmp. udp is
        # there because FFmpeg 8's TLS code (DTLS) calls into it and libmpv would not load.
        --enable-protocol=crypto,data,file,http,httpproxy,https,tcp,tls,udp
        --enable-demuxer=aac,flac,hls,matroska,mov,mp3,mpegts,ogg,wav
        # MP3, AAC (LC, HE-AAC and HE-AACv2 in one decoder; LATM as some HLS streams send it),
        # Opus, Vorbis, FLAC, and plain PCM.
        --enable-decoder=aac,aac_latm,flac,mp3,mp3float,opus,vorbis,pcm_f32le,pcm_s16be,pcm_s16le,pcm_s24le
        --enable-parser=aac,aac_latm,flac,mpegaudio,opus,vorbis
        # Recordings keep the station's own packets: .mp3, .m4a (ipod), .ogg, .opus, .flac, and
        # .mka for any other codec. ADTS AAC needs aac_adtstoasc to go into .m4a.
        --enable-muxer=flac,ipod,matroska,matroska_audio,mp3,mp4,ogg,opus
        --enable-bsf=aac_adtstoasc,null
        # The equalizer, the loudness meter, the visualizer's graphs, and what lavfi inserts to
        # convert between them.
        --enable-filter=aformat,anull,aresample,asplit,ebur128,equalizer,firequalizer,format,fps,null,overlay,pad,scale,setpts,showcqt,showwaves
    )
    case "$platform" in
        linux) flags+=(--enable-gnutls --enable-zlib) ;;
        mingw64) flags+=(--enable-schannel --enable-w32threads) ;;
        *) echo "unknown platform $platform" >&2; return 2 ;;
    esac
    printf '%s\n' "${flags[@]}"
}

mpv_flags() {
    local platform="$1"
    local flags=(
        -Dlibmpv=true -Dcplayer=false -Dgpl=false -Dtests=false -Dbuild-date=false
        -Dauto_features=disabled -Dlua=disabled -Dgl=disabled
    )
    case "$platform" in
        # The FFmpeg inside stays private to libmpv, so another FFmpeg in the same process
        # (a runtime's own) never takes its place.
        linux) flags+=("-Dpipewire=${MPV_PIPEWIRE:-enabled}" -Dpulse=enabled -Dalsa=enabled -Diconv=enabled -Dzlib=enabled
                       "-Dc_link_args=-Wl,-Bsymbolic,--exclude-libs,ALL") ;;
        mingw64) flags+=(-Dwasapi=enabled -Dwin32-threads=enabled) ;;
        *) echo "unknown platform $platform" >&2; return 2 ;;
    esac
    printf '%s\n' "${flags[@]}"
}

pin() {  # pin <name> <field: version|url|hash>
    awk -F '\t' -v name="$1" -v field="$2" '
        $1 == name { print (field == "version" ? $2 : field == "url" ? $3 : $4); found = 1 }
        END { exit !found }' "$pins"
}

fetch() {  # fetch <name>: unpacks the pinned source into $work/src/<name>, checked
    local name="$1" url hash version file
    url=$(pin "$name" url)
    hash=$(pin "$name" hash)
    version=$(pin "$name" version)
    rm -rf "$work/src/$name"
    mkdir -p "$work/dl" "$work/src/$name"
    if [[ "$url" == *.git ]]; then
        git clone --quiet --depth 1 --branch "v$version" --recurse-submodules --shallow-submodules \
            "$url" "$work/src/$name"
        [ "$(git -C "$work/src/$name" rev-parse HEAD)" = "$hash" ] ||
            { echo "$name v$version is not commit $hash" >&2; exit 1; }
    else
        file="$work/dl/${url##*/}"
        [ -f "$file" ] || curl -fsSL --retry 3 --retry-delay 5 -o "$file" "$url"
        echo "$hash  $file" | sha256sum -c --quiet - ||
            { echo "$name: $file does not match its pinned SHA-256" >&2; rm -f "$file"; exit 1; }
        tar -xf "$file" -C "$work/src/$name" --strip-components=1
    fi
}

meson_build() {  # meson_build <name> <options...>: builds and installs into $deps
    local name="$1"; shift
    meson setup "$work/build/$name" "$work/src/$name" --cross-file "$work/cross.txt" \
        --prefix="$deps" --libdir=lib --buildtype=release -Ddefault_library=static "$@"
    meson compile -C "$work/build/$name" -j "$jobs"
    DESTDIR="" meson install -C "$work/build/$name" --quiet
}

# The libraries built on the way (FFmpeg, and on Windows the font and shader libraries) go into
# $deps whatever DESTDIR says: the snap sets it for libmpv's own install, and mpv looked for
# FFmpeg in $deps and did not find it there.
build_ffmpeg() {  # build_ffmpeg <platform> <extra configure options...>
    local platform="$1"; shift
    fetch ffmpeg
    mkdir -p "$work/build/ffmpeg"
    local flags
    mapfile -t flags < <(ffmpeg_flags "$platform")
    (cd "$work/build/ffmpeg" &&
        "$work/src/ffmpeg/configure" --prefix="$deps" "${flags[@]}" "$@" &&
        make -j"$jobs" && make install DESTDIR=)
}

licences() {  # licences <dest>: the licence texts of what libmpv carries
    install -Dm644 "$work/src/mpv/LICENSE.LGPL" "$1/mpv/LICENSE.LGPL"
    install -Dm644 "$work/src/ffmpeg/COPYING.LGPLv2.1" "$1/ffmpeg/COPYING.LGPLv2.1"
}

build_linux() {
    local prefix="$1" libdir="${2:-lib}"
    deps="$work/deps"
    build_ffmpeg linux
    fetch mpv
    local flags
    mapfile -t flags < <(mpv_flags linux)
    PKG_CONFIG_PATH="$deps/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}" \
        meson setup "$work/build/mpv" "$work/src/mpv" --prefix="$prefix" --libdir="$libdir" \
        --buildtype=release "${flags[@]}"
    meson compile -C "$work/build/mpv" -j "$jobs"
    meson install -C "$work/build/mpv" --quiet

    local lib="${DESTDIR:-}$prefix/$libdir/libmpv.so.2"
    if objdump -p "$lib" | grep -E 'NEEDED +lib(av|sw)'; then
        echo "libmpv links a shared FFmpeg" >&2; exit 1
    fi
    if nm -D --defined-only "$lib" | grep -qE ' (av|avcodec|avformat|avfilter|swr|sws)_'; then
        echo "libmpv exports FFmpeg's functions" >&2; exit 1
    fi
    LD_LIBRARY_PATH="$deps/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
        python3 -I -c 'import ctypes, sys; v = ctypes.CDLL(sys.argv[1]).mpv_client_api_version(); print("libmpv client API", v >> 16, ".", v & 0xffff); sys.exit(v >> 16 != 2)' "$lib"
    licences "${DESTDIR:-}$prefix/share/licenses"
}

native_build() {  # native_build <name> <prefix> <options...>: builds and installs into <prefix>
    local name="$1" into="$2"; shift 2
    meson setup "$work/build/$name" "$work/src/$name" --prefix="$into" --libdir=lib \
        --buildtype=release "$@"
    meson compile -C "$work/build/$name" -j "$jobs"
    DESTDIR="" meson install -C "$work/build/$name" --quiet
}

build_linux_deps() {
    local prefix="$1" text="$work/text"
    deps="$work/deps"
    local dest="${DESTDIR:-}$prefix"
    fetch libplacebo
    native_build libplacebo "$deps" -Ddefault_library=shared -Dvulkan=disabled -Dopengl=disabled \
        -Dd3d11=disabled -Dglslang=disabled -Dshaderc=disabled -Dlcms=disabled -Ddovi=disabled \
        -Dlibdovi=disabled -Dunwind=disabled -Dxxhash=disabled -Ddemos=false -Dtests=false
    fetch fribidi
    native_build fribidi "$text" -Ddefault_library=static -Ddocs=false -Dbin=false -Dtests=false
    fetch harfbuzz
    native_build harfbuzz "$text" -Ddefault_library=static -Dauto_features=disabled -Dtests=disabled \
        -Ddocs=disabled -Dutilities=disabled
    fetch libass
    PKG_CONFIG_PATH="$text/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}" \
        native_build libass "$deps" -Ddefault_library=shared -Dauto_features=disabled -Dfontconfig=enabled \
        -Dasm=enabled -Dc_link_args="-Wl,-Bsymbolic,--exclude-libs,ALL"
    # libass.pc names harfbuzz and fribidi as private requirements; mpv's configure looks for them.
    mkdir -p "$deps/lib/pkgconfig"
    cp "$text"/lib/pkgconfig/*.pc "$deps/lib/pkgconfig/"

    mkdir -p "$dest/lib"
    cp -P "$deps"/lib/libplacebo.so.* "$deps"/lib/libass.so.* "$dest/lib/"
    local name
    for name in fribidi harfbuzz libass libplacebo; do
        find "$work/src/$name" -maxdepth 1 \( -iname 'COPYING*' -o -iname 'LICENSE*' \) \
            -type f -exec install -Dm644 -t "$dest/share/licenses/$name" {} +
    done
}

build_mingw64() {
    local prefix="$1"
    deps="$work/deps"
    mkdir -p "$deps"
    cat > "$work/cross.txt" <<EOF
[binaries]
c = '$cross-gcc-posix'
cpp = '$cross-g++-posix'
ar = '$cross-ar'
strip = '$cross-strip'
windres = '$cross-windres'
dlltool = '$cross-dlltool'
pkg-config = 'pkg-config'
[properties]
pkg_config_libdir = '$deps/lib/pkgconfig'
[host_machine]
system = 'windows'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
EOF
    export PKG_CONFIG_LIBDIR="$deps/lib/pkgconfig"
    unset PKG_CONFIG_PATH

    fetch freetype
    meson_build freetype -Dharfbuzz=disabled -Dzlib=disabled -Dpng=disabled -Dbzip2=disabled \
        -Dbrotli=disabled -Dtests=disabled
    fetch fribidi
    meson_build fribidi -Ddocs=false -Dbin=false -Dtests=false
    fetch harfbuzz
    meson_build harfbuzz -Dfreetype=enabled -Dglib=disabled -Dgobject=disabled -Dcairo=disabled \
        -Dchafa=disabled -Dicu=disabled -Dintrospection=disabled -Ddocs=disabled -Dtests=disabled \
        -Dutilities=disabled
    fetch libass
    meson_build libass -Dfontconfig=disabled -Ddirectwrite=enabled -Dasm=disabled -Dlibunibreak=disabled \
        -Dtest=disabled -Dcompare=disabled -Dprofile=disabled -Dfuzz=disabled -Dcheckasm=disabled
    fetch libplacebo
    meson_build libplacebo -Dvulkan=disabled -Dopengl=disabled -Dd3d11=disabled -Dglslang=disabled \
        -Dshaderc=disabled -Dlcms=disabled -Ddovi=disabled -Dlibdovi=disabled -Dunwind=disabled \
        -Dxxhash=disabled -Ddemos=false -Dtests=false

    build_ffmpeg mingw64 --enable-cross-compile --cross-prefix="$cross-" --cc="$cross-gcc-posix" \
        --cxx="$cross-g++-posix" --target-os=mingw32 --arch=x86_64 --pkg-config=pkg-config

    fetch mpv
    local flags
    mapfile -t flags < <(mpv_flags mingw64)
    # -static: libgcc, libstdc++ (libplacebo) and winpthreads go inside the DLL. mpv links with the
    # C compiler, which leaves libstdc++ out: libplacebo's number conversions need it named.
    meson setup "$work/build/mpv" "$work/src/mpv" --cross-file "$work/cross.txt" --prefix="$prefix" \
        --buildtype=release -Ddefault_library=shared -Dprefer_static=true \
        -Dc_link_args="-static -lstdc++" -Dcpp_link_args=-static "${flags[@]}"
    meson compile -C "$work/build/mpv" -j "$jobs"
    meson install -C "$work/build/mpv" --quiet

    local dll="$prefix/bin/libmpv-2.dll" imports
    imports=$("$cross-objdump" -p "$dll" | awk '/DLL Name:/ { print $3 }')
    echo "libmpv-2.dll imports: ${imports//$'\n'/ }"
    if grep -iqvE '^(advapi32|avrt|bcrypt|comctl32|crypt32|dwmapi|dwrite|gdi32|imm32|kernel32|msvcrt|ncrypt|ntdll|ole32|oleaut32|secur32|shcore|shell32|shlwapi|user32|userenv|uuid|uxtheme|version|winmm|ws2_32|api-ms-win-[a-z0-9-]+)\.dll$' <<< "$imports"; then
        echo "libmpv-2.dll needs a DLL Windows does not have" >&2; exit 1
    fi
    licences "$prefix/share/licenses"
    local name
    for name in freetype fribidi harfbuzz libass libplacebo; do
        find "$work/src/$name" -maxdepth 1 \( -iname 'COPYING*' -o -iname 'LICENSE*' -o -name 'LICENSE.TXT' \) \
            -type f -exec install -Dm644 -t "$prefix/share/licenses/$name" {} +
    done
    "$cross-strip" --strip-unneeded "$dll"
}

case "${1:-}" in
    ffmpeg-flags) ffmpeg_flags "${2:?platform}" ;;
    mpv-flags) mpv_flags "${2:?platform}" ;;
    linux)
        work=$(mkdir -p "${2:?work dir}" && cd "$2" && pwd)
        build_linux "${3:?prefix}" "${4:-lib}" ;;
    linux-deps)
        work=$(mkdir -p "${2:?work dir}" && cd "$2" && pwd)
        build_linux_deps "${3:?prefix}" ;;
    mingw64)
        work=$(mkdir -p "${2:?work dir}" && cd "$2" && pwd)
        mkdir -p "${3:?prefix}"
        build_mingw64 "$(cd "$3" && pwd)" ;;
    *) sed -n '2,23p' "$0" >&2; exit 2 ;;
esac
