#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Cross-build with MinGW-w64 on Linux: ./build_mingw.sh  ->  bin/x64
# (releases are 64-bit only; ./build_mingw.sh x86 additionally builds bin/x86)
set -e
cd "$(dirname "$0")"

SRC="src/main.cpp src/settings.cpp src/matrix_view.cpp src/saver.cpp src/config_dialog.cpp src/i18n.cpp"
FLAGS="-std=c++17 -O2 -Wall -Wextra -municode -mwindows -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX"
LIBS="-ld2d1 -ldwrite -lwindowscodecs -ldwmapi -lcomctl32 -lcomdlg32 -lwinmm -lole32 -luuid"
LDFLAGS="-static -static-libgcc -static-libstdc++ -s"

build() {
    arch=$1; prefix=$2
    mkdir -p "bin/$arch" "obj/$arch"
    ${prefix}-windres -I src src/DigitalRainScreenSaver.rc -O coff -o "obj/$arch/resource.o"
    ${prefix}-g++ $FLAGS $SRC "obj/$arch/resource.o" -o "bin/$arch/DigitalRainScreenSaver.scr" $LDFLAGS $LIBS
    echo "built bin/$arch/DigitalRainScreenSaver.scr"
}

build x64 x86_64-w64-mingw32
if [ "$1" = "x86" ]; then build x86 i686-w64-mingw32; fi
