#!/bin/sh
set -e
cd "$(dirname "$0")"
CC=${CC:-x86_64-w64-mingw32-gcc}
WINDRES=${WINDRES:-x86_64-w64-mingw32-windres}
P=third_party/prefix
mkdir -p out
$WINDRES -I res res/app.rc -O coff -o out/res.o
$CC -Os -std=gnu11 -municode -mwindows -s -flto -ffunction-sections -fdata-sections \
  -fno-asynchronous-unwind-tables -Wall -Wextra -Wno-unused-parameter -Wno-missing-braces -Wno-missing-field-initializers -Wno-cast-function-type -Wno-misleading-indentation \
  -I$P/include -DLIBARCHIVE_STATIC \
  src/main.c src/ui.c src/gfx.c src/strings.c src/extract.c src/assoc.c out/res.o \
  -o out/PixPack.exe -Wl,--gc-sections -static -static-libgcc \
  -L$P/lib -larchive -lzstd -llzma -lbz2 -lz \
  -lgdi32 -lshell32 -lole32 -luuid -lwinmm -ladvapi32 -lshlwapi -lbcrypt -lcrypt32 -lxmllite
ls -l out/PixPack.exe
