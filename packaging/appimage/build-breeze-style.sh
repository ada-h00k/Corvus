#!/usr/bin/env bash
# Builds the Breeze Qt style (plugin "breeze6") with the KDE Frameworks it needs, against
# the Qt that Corvus is built with, and installs everything into one prefix.
#
# Why build it: on KDE Plasma the native look comes from the Breeze style. The Qt that is
# bundled in the AppImage cannot load the host's Breeze plugin (KDE Frameworks use private
# Qt symbols, which are tied to the exact Qt version), so Qt would fall back to Fusion.
#
# Inputs (environment):
#   QT_PREFIX    prefix of the Qt that is bundled (what CMAKE_PREFIX_PATH needs), e.g. $QT_ROOT_DIR
#   OUT_PREFIX   install prefix for the KDE Frameworks and Breeze
#   WORK_DIR     optional, sources and build trees (default: ./breeze-build)
#   JOBS         optional, parallel build jobs
#
# Result: $OUT_PREFIX/lib/plugins/styles/breeze6.so (path printed at the end) and the
# KDE Frameworks libraries it links to in $OUT_PREFIX/lib.
set -euo pipefail

: "${QT_PREFIX:?}" "${OUT_PREFIX:?}"
work="${WORK_DIR:-$PWD/breeze-build}"
jobs="${JOBS:-$(nproc)}"
mkdir -p "$work" "$OUT_PREFIX"
work="$(cd "$work" && pwd)"
OUT_PREFIX="$(cd "$OUT_PREFIX" && pwd)"

# KDE Frameworks 6.32.0 and Breeze (Plasma 6.8.3) need Qt >= 6.11 and KF6 >= 6.30.
# Every source is pinned to a commit, the tag is only for readability.
declare -A COMMIT=(
    [extra-cmake-modules]=f694cada1ca4cba20bbf3848b2b142ec7f6a5de5
    [kcodecs]=4ad192794723344b9046afbeb5666a237cb7ea2d
    [karchive]=2b7eb248073687419bd89e90470476b9104fd309
    [kconfig]=c6cda9a6f2fe27d944c50a452a05f5211886d51b
    [kcoreaddons]=19b95cd96ca7d81e392661b463dbf55b3c7a9e79
    [kguiaddons]=afa6c3d4149c376612e1f04127d70b57f0d55798
    [kwindowsystem]=870fed584663656db8b5e3d4ec1a7048b5eff25f
    [ki18n]=b067e5b149e26c03af28076d01df4165366da50a
    [kcolorscheme]=173e530a2b3c7f9dfeef8296500c35c3b616bede
    [kwidgetsaddons]=b2f2294e55f317a8c8415b1460ee127e4836ee06
    [kconfigwidgets]=804aca8f31f19cd12c2f7900cd994d61e16ab655
    [kiconthemes]=65ef4f83a9f0eeb622dc26be6ac7f78b59d031cc
    [breeze]=fae34ee82f190146a6320afd3eab6da9e50230dd
)
declare -A TAG=([breeze]=v6.8.3)

cmake_version="$(cmake --version | head -n1 | grep -oE '[0-9]+\.[0-9]+(\.[0-9]+)?')"
if [[ "$(printf '%s\n3.30\n' "$cmake_version" | sort -V | head -n1)" != "3.30" ]]; then
    echo "::error::CMake 3.30 or newer is required for the KDE Frameworks (found $cmake_version)"
    exit 1
fi

export CMAKE_PREFIX_PATH="$OUT_PREFIX:$QT_PREFIX"
export LD_LIBRARY_PATH="$OUT_PREFIX/lib:${QT_PREFIX}/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export PATH="$OUT_PREFIX/bin:$PATH"

fetch() { # name
    local name="$1" tag="${TAG[$1]:-v6.32.0}" dir="$work/src/$1"
    if [[ ! -d "$dir/.git" ]]; then
        mkdir -p "$dir"
        git -C "$dir" init -q
        git -C "$dir" remote add origin "https://github.com/KDE/$name.git"
    fi
    git -C "$dir" fetch -q --depth 1 origin "${COMMIT[$name]}"
    git -C "$dir" checkout -q FETCH_HEAD
    local have
    have="$(git -C "$dir" rev-parse HEAD)"
    if [[ "$have" != "${COMMIT[$name]}" ]]; then
        echo "::error::$name: expected ${COMMIT[$name]} ($tag), got $have"
        exit 1
    fi
}

build() { # name [extra cmake args...]
    local name="$1"; shift
    echo "::group::$name"
    fetch "$name"
    cmake -S "$work/src/$name" -B "$work/build/$name" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$OUT_PREFIX" \
        -DCMAKE_INSTALL_LIBDIR=lib \
        -DBUILD_TESTING=OFF \
        -DBUILD_QCH=OFF \
        -DBUILD_DESIGNERPLUGIN=OFF \
        -DBUILD_PYTHON_BINDINGS=OFF \
        -DBUILD_WITH_QML=OFF \
        "$@"
    cmake --build "$work/build/$name" --parallel "$jobs"
    cmake --install "$work/build/$name"
    echo "::endgroup::"
}

build extra-cmake-modules
build kcodecs
build kconfig
build kcoreaddons
build kguiaddons -DWITH_WAYLAND=OFF
build kwindowsystem -DKWINDOWSYSTEM_QML=OFF -DKWINDOWSYSTEM_WAYLAND=OFF
build ki18n
build kcolorscheme
build kwidgetsaddons
build kconfigwidgets
build karchive -DWITH_BZIP2=OFF -DWITH_LIBLZMA=OFF -DWITH_LIBZSTD=OFF
# The Breeze icons are not needed here: the AppImage ships the icon theme itself.
build kiconthemes -DUSE_BreezeIcons=OFF

# Breeze: only the Qt style. KCMUtils (settings module), the KWin window decoration, the
# wallpapers and the cursors are not needed, and KCMUtils is marked as required in the
# CMake file, so that mark is removed.
echo "::group::breeze"
fetch breeze
sed -i '/find_package(KF6KCMUtils/,/^        )/ s/TYPE REQUIRED/TYPE OPTIONAL/' "$work/src/breeze/CMakeLists.txt"
cmake -S "$work/src/breeze" -B "$work/build/breeze" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$OUT_PREFIX" \
    -DCMAKE_INSTALL_LIBDIR=lib \
    -DBUILD_TESTING=OFF \
    -DBUILD_QT5=OFF \
    -DBUILD_QT6=ON \
    -DBUILD_CURSOR=OFF \
    -DBUILD_WITH_QTQUICK=OFF \
    -DWITH_DECORATIONS=OFF \
    -DWITH_WALLPAPERS=OFF
cmake --build "$work/build/breeze" --parallel "$jobs"
cmake --install "$work/build/breeze"
echo "::endgroup::"

style="$(find "$OUT_PREFIX" -name 'breeze6.so' -path '*styles*' -print -quit)"
if [[ -z "$style" ]]; then
    echo "::error::breeze6.so was not built"
    exit 1
fi
echo "Breeze style: $style"
