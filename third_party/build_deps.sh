#!/bin/sh
set -e
cd "$(dirname "$0")"
T=$(pwd); P=$T/prefix; CM=${CMAKE:-/root/.tools/cmake}
mkdir -p src build "$P/lib" "$P/include"
mkdir -p dl
while read -r h u; do
  f=dl/$(basename "$u")
  [ -f "$f" ] || curl -fsSL -o "$f" "$u"
  echo "$h  $f" | sha256sum -c - >/dev/null || { echo "bad checksum: $f"; exit 1; }
done <<'EOF2'
ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269 https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz
bde832a5e3344dc723cfe9cc37f8e54bde04565bfe6f136bc1bd31ab352e9fab https://github.com/libarchive/libarchive/releases/download/v3.8.1/libarchive-3.8.1.tar.gz
507825b599356c10dca1cd720c9d0d0c9d5400b9de300af00e4d1ea150795543 https://github.com/tukaani-project/xz/releases/download/v5.8.1/xz-5.8.1.tar.gz
9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23 https://zlib.net/fossils/zlib-1.3.1.tar.gz
eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3 https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz
EOF2
for f in dl/*.tar.gz; do d=src/$(basename "$f" .tar.gz); [ -d "$d" ] || tar xzf "$f" -C src; done
CF="-Os -ffunction-sections -fdata-sections"
C="-DCMAKE_TOOLCHAIN_FILE=$T/toolchain.cmake -DCMAKE_BUILD_TYPE=MinSizeRel -DCMAKE_INSTALL_PREFIX=$P -DBUILD_SHARED_LIBS=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5"
$CM -S src/zlib-1.3.1 -B build/zlib $C -DZLIB_BUILD_EXAMPLES=OFF >/dev/null && $CM --build build/zlib -j8 >/dev/null && $CM --install build/zlib >/dev/null
rm -f "$P/lib/libzlib.dll.a" "$P/bin/libzlib.dll"; cp "$P/lib/libzlibstatic.a" "$P/lib/libz.a"
B=src/bzip2-1.0.8
for s in blocksort huffman crctable randtable compress decompress bzlib; do x86_64-w64-mingw32-gcc $CF -D_FILE_OFFSET_BITS=64 -c $B/$s.c -o build/bz_$s.o; done
x86_64-w64-mingw32-ar rcs "$P/lib/libbz2.a" build/bz_*.o; cp $B/bzlib.h "$P/include/"
$CM -S src/xz-5.8.1 -B build/xz $C -DXZ_NLS=OFF -DXZ_TOOL_XZ=OFF -DXZ_TOOL_XZDEC=OFF -DXZ_TOOL_LZMADEC=OFF -DXZ_TOOL_LZMAINFO=OFF -DXZ_TOOL_SCRIPTS=OFF -DXZ_DOC=OFF -DXZ_THREADS=vista >/dev/null && $CM --build build/xz -j8 >/dev/null && $CM --install build/xz >/dev/null
Z=src/zstd-1.5.7/lib; mkdir -p build/zstd
for f in $Z/common/*.c $Z/compress/*.c $Z/decompress/*.c; do x86_64-w64-mingw32-gcc $CF -DZSTD_DISABLE_ASM -DZSTD_MULTITHREAD=0 -I$Z -I$Z/common -c $f -o build/zstd/$(basename $f .c).o; done
x86_64-w64-mingw32-ar rcs "$P/lib/libzstd.a" build/zstd/*.o; cp $Z/zstd.h $Z/zstd_errors.h $Z/zdict.h "$P/include/"
$CM -S src/libarchive-3.8.1 -B build/la $C -DENABLE_TEST=OFF -DENABLE_TAR=OFF -DENABLE_CPIO=OFF -DENABLE_CAT=OFF -DENABLE_UNZIP=OFF -DENABLE_OPENSSL=OFF -DENABLE_LIBB2=OFF -DENABLE_LZ4=OFF -DENABLE_LZO=OFF -DENABLE_NETTLE=OFF -DENABLE_MBEDTLS=OFF -DENABLE_LIBXML2=OFF -DENABLE_EXPAT=OFF -DENABLE_PCREPOSIX=OFF -DENABLE_PCRE2POSIX=OFF -DENABLE_ICONV=OFF -DENABLE_CNG=ON -DENABLE_ACL=OFF -DENABLE_XATTR=OFF -DENABLE_ZSTD=ON -DENABLE_LZMA=ON -DENABLE_BZip2=ON -DENABLE_ZLIB=ON -DZLIB_LIBRARY=$P/lib/libz.a -DZLIB_INCLUDE_DIR=$P/include -DBZIP2_LIBRARIES=$P/lib/libbz2.a -DBZIP2_INCLUDE_DIR=$P/include -DLIBLZMA_LIBRARY=$P/lib/liblzma.a -DLIBLZMA_INCLUDE_DIR=$P/include -DZSTD_LIBRARY=$P/lib/libzstd.a -DZSTD_INCLUDE_DIR=$P/include > build/la_cfg.log 2>&1 && $CM --build build/la -j8 > build/la_build.log 2>&1 && $CM --install build/la >/dev/null
grep -E "Found (ZLIB|BZip2|LibLZMA|ZSTD)|ZSTD|lzma|bzip" build/la_cfg.log | head -12
ls -l "$P/lib"/*.a
