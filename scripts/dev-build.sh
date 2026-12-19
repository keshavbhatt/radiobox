#!/usr/bin/env bash
# Builds Radiobox on the host against the KDE Qt 6.11 SDK snap (kde-qt6-core24-sdk), the Qt the
# shipped snap runs with from the kf6-core24 content snap, using the cmake snap the snap build
# uses. What compiles here is what ships.
#
#   scripts/dev-build.sh                  # RelWithDebInfo into build/app
#   scripts/dev-build.sh --tests          # and run the tests afterwards
#   RADIOBOX_BUILD_TYPE=Debug scripts/dev-build.sh
#   RADIOBOX_CMAKE_ARGS="-DRADIOBOX_WERROR=ON" scripts/dev-build.sh
#   RADIOBOX_JOBS=4 scripts/dev-build.sh # fewer parallel jobs (default: every core)
#   RADIOBOX_BUILD_DIR=/tmp/rb scripts/dev-build.sh
set -euo pipefail

DIR="$(cd "$(dirname "$0")/.." && pwd)"
SDK=/snap/kde-qt6-core24-sdk/current
SDK_LIB="$SDK/usr/lib/x86_64-linux-gnu"
BUILD="${RADIOBOX_BUILD_DIR:-$DIR/build/app}"
CMAKE=/snap/cmake/current/bin/cmake
JOBS="${RADIOBOX_JOBS:-$(nproc)}"

# shellcheck source=scripts/snap-runtime-env.sh
source "$DIR/scripts/snap-runtime-env.sh"

if [ ! -d "$SDK_LIB/cmake/Qt6" ]; then
    echo "Qt SDK snap missing: sudo snap install kde-qt6-core24-sdk" >&2; exit 1
fi
if [ ! -x "$CMAKE" ]; then
    echo "cmake snap missing: sudo snap install cmake --classic" >&2; exit 1
fi
if [ ! -d "$RADIOBOX_RT/usr/lib/x86_64-linux-gnu" ]; then
    echo "kf6-core24 runtime snap missing (to run and test): sudo snap install kf6-core24" >&2; exit 1
fi

mkdir -p "$BUILD"
radiobox_prepare_core24_farm "$BUILD"
radiobox_find_host_player "$BUILD"

# The SDK's build tools (moc, rcc, ...) run on the SDK's libraries; the few of those the host
# lacks are linked in from core24 or the runtime snap.
sdk_path="$SDK_LIB:$SDK_LIB/libproxy"
build_libs="$BUILD/build-libs"
mkdir -p "$build_libs"
missing="$(for tool in "$SDK"/usr/bin/qt6/* "$SDK"/usr/lib/qt6/libexec/*; do
    [ -x "$tool" ] && LD_LIBRARY_PATH="$sdk_path" ldd "$tool" 2>/dev/null
done | awk '/=> not found/ {print $1}' | sort -u)"
for lib in $missing; do
    for from in "$RADIOBOX_CORE24_LIB" "$RADIOBOX_RT/usr/lib/x86_64-linux-gnu"; do
        if [ -e "$from/$lib" ]; then
            ln -sf "$from/$lib" "$build_libs/$lib"
            break
        fi
    done
done
export LD_LIBRARY_PATH="$sdk_path:$build_libs${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

# The SDK keeps its CMake packages under lib/x86_64-linux-gnu, which CMake searches only on a
# Debian-style host; naming "$SDK_LIB/cmake" keeps Qt's tools (moc, rcc) from coming from a Qt on
# the host, and -U drops any found there before. The SDK's bare include directory goes after the
# host's libc headers.
link_path="$SDK_LIB:$RADIOBOX_RT/usr/lib/x86_64-linux-gnu:$RADIOBOX_CORE24_LIB"
read -r -a EXTRA_ARGS <<< "${RADIOBOX_CMAKE_ARGS:-}"
"$CMAKE" -S "$DIR" -B "$BUILD" -G Ninja \
    -U 'Qt6*Tools_DIR' \
    -DCMAKE_BUILD_TYPE="${RADIOBOX_BUILD_TYPE:-RelWithDebInfo}" \
    -DCMAKE_PREFIX_PATH="$SDK_LIB/cmake;$SDK/usr" \
    -DQt6_DIR="$SDK_LIB/cmake/Qt6" \
    -DCMAKE_CXX_FLAGS="-idirafter $SDK/usr/include" \
    -DCMAKE_EXE_LINKER_FLAGS="-Wl,-rpath-link,$link_path -Wl,--allow-shlib-undefined" \
    -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-rpath-link,$link_path" \
    -DRADIOBOX_SNAP_RUNTIME="$RADIOBOX_RT" \
    -DRADIOBOX_SNAP_RUNTIME_LIB_PATH="$(radiobox_runtime_lib_path "$BUILD")" \
    -DRADIOBOX_TEST_LIBMPV="${RADIOBOX_HOST_LIBMPV:-}" \
    "${EXTRA_ARGS[@]}"
"$CMAKE" --build "$BUILD" -j"$JOBS"

# clangd and IDEs look for compile_commands.json at the top of the repository.
ln -sf "$BUILD/compile_commands.json" "$DIR/compile_commands.json"

if [ "${1:-}" = "--tests" ]; then
    "$DIR/scripts/dev-run.sh" --ctest -j"$JOBS"
fi
