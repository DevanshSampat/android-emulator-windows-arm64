#!/usr/bin/env bash
# Build ARM64 replacements for small x64-only JNI libraries and helpers in Android Studio.
#
# usage: studio-natives/build.sh <idea>
#   <idea>  IntelliJ IDEA for Windows ARM64, extracted (for jbr/include/jni.h)
#
# Runs on Linux (x86_64 or aarch64, WSL included) and needs bash, curl and a host C compiler (cc)
# for the tests. Output: studio-natives/dist/, laid out like Studio's install folder;
# installer/assemble_studio.py copies it over the assembled Studio.
#
# Libraries (see README.md):
#   image_converter.dll  plugins/android/resources/native  emulator frames, RGB888 -> ARGB (NEON)
#   webp_jni.dll         plugins/webp/lib/libwebp/win      WebP decode and encode (libwebp + its SWIG JNI wrapper)
#   ots_jni.dll          plugins/android/resources/native  font sanitizing (OpenType Sanitizer)
#   jni_object_tagger.dll plugins/android/resources/native JVMTI agent for Studio's own memory reports
#   video_decoder.dll    plugins/android/resources/native  hardware video decoding for device mirroring
#   profiler.exe         bin                               standalone Profiler launcher
set -euo pipefail

LLVM_MINGW=20261117
LIBWEBP=1.6.0
LIBWEBP_SHA256=e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564
OTS=9.3.0
OTS_SHA256=23814f8e90ee77379f54e86a012c09bba2d133940e5257546b29cf087a73beec
ZLIB=1.3.2      # the version and hash OTS's own zlib.wrap pins
ZLIB_SHA256=d7a0654783a4da529d1bb793b7ad9c3318020af77667bcae35f95d0e42a792f3
BROTLI=1.2.1
BROTLI_SHA256=98d35d11a78dc453aebb7d10c3748f3f73ff78c8267c0dc697b8631f67bf7e8f
WOFF2=1.0.2     # the version and hash OTS's own google-woff2.wrap pins
WOFF2_SHA256=add272bb09e6384a4833ffca4896350fdb16e0ca22df68c0384773c67a175594

[ $# -eq 1 ] || { sed -n '2,17p' "$0"; exit 2; }
IDEA=$(realpath "$1")
HERE=$(cd "$(dirname "$0")" && pwd)
WORK=${WORK:-$HERE/build}
DIST=$HERE/dist
[ -f "$IDEA/jbr/include/jni.h" ] || { echo "missing: $IDEA/jbr/include/jni.h"; exit 1; }
mkdir -p "$WORK"; cd "$WORK"

# Toolchain: llvm-mingw, as in ffmpeg/build.sh.
case "$(uname -m)" in aarch64|arm64) HOSTARCH=aarch64 ;; x86_64) HOSTARCH=x86_64 ;; *) echo "unsupported host"; exit 1 ;; esac
TC=llvm-mingw-$LLVM_MINGW-ucrt-ubuntu-22.04-$HOSTARCH
if [ ! -x "$TC/bin/aarch64-w64-mingw32-clang" ]; then
    curl -fL -o tc.tar.xz "https://github.com/mstorsjo/llvm-mingw/releases/download/$LLVM_MINGW/$TC.tar.xz"
    rm -rf "$TC" && tar xJf tc.tar.xz && rm tc.tar.xz
fi
export PATH=$WORK/$TC/bin:$PATH
CC=aarch64-w64-mingw32-clang
CXX=aarch64-w64-mingw32-clang++
mkdir -p include && cp "$IDEA/jbr/include/jni.h" "$IDEA/jbr/include/jvmti.h" "$IDEA/jbr/include/win32/jni_md.h" include/

# Host build of the same sources for the tests (a stand-in jni_md.h; the tests call no JNI).
mkdir -p host-include
cp "$IDEA/jbr/include/jni.h" host-include/
cat > host-include/jni_md.h <<'EOF'
#define JNIEXPORT __attribute__((visibility("default")))
#define JNIIMPORT
#define JNICALL
typedef int jint;
typedef long long jlong;
typedef signed char jbyte;
EOF

fetch() {  # folder, url, sha256: downloads and unpacks a source release once, checking its hash
    local dir=$1 url=$2 sha=$3
    [ -d "$dir" ] && return
    curl -fL -o src.tar "$url"
    echo "$sha  src.tar" | sha256sum -c -
    rm -rf "$dir.tmp" && mkdir "$dir.tmp" && tar xf src.tar -C "$dir.tmp" --strip-components=1
    mv "$dir.tmp" "$dir" && rm src.tar
}

rm -rf "$DIST"
dll() {  # name, destination folder in Studio, sources...
    local name=$1 dest=$2; shift 2
    mkdir -p "$DIST/$dest" tmp
    $CC -O3 -s -shared -Iinclude -Wl,--no-insert-timestamp "$@" -o "tmp/$name"
    mv "tmp/$name" "$DIST/$dest/$name"
    echo "built $dest/$name"
}

# image_converter.dll
cc -O2 -Ihost-include "$HERE/image_converter/test.c" "$HERE/image_converter/image_converter.c" -o image_converter_test
./image_converter_test
dll image_converter.dll plugins/android/resources/native "$HERE/image_converter/image_converter.c"

# webp_jni.dll: libwebp's own Java wrapper (swig/libwebp_java_wrap.c), which Studio's
# com.google.webp.libwebpJNI binds to, linked with libwebp's decoder, encoder and sharpyuv.
# NEON is enabled by libwebp itself on aarch64.
WEBP=libwebp-$LIBWEBP
fetch "$WEBP" "https://storage.googleapis.com/downloads.webmproject.org/releases/webp/$WEBP.tar.gz" "$LIBWEBP_SHA256"
dll webp_jni.dll plugins/webp/lib/libwebp/win -I"$WEBP" -I"$WEBP/src" -Wno-unused-function \
    "$WEBP/swig/libwebp_java_wrap.c" "$WEBP"/src/{dec,dsp,enc,utils}/*.c "$WEBP"/sharpyuv/*.c

# ots_jni.dll: OpenType Sanitizer with zlib (WOFF) and brotli + woff2 (WOFF2), statically linked,
# built like OTS's meson defaults (gvar synthesis, COLR cycle check) but without Graphite tables,
# as Google's ots_jni.dll is. ots_jni/ots_jni.cc is the JNI entry point.
fetch ots-$OTS "https://github.com/khaledhosny/ots/releases/download/v$OTS/ots-$OTS.tar.xz" "$OTS_SHA256"
fetch zlib-$ZLIB "https://github.com/madler/zlib/releases/download/v$ZLIB/zlib-$ZLIB.tar.xz" "$ZLIB_SHA256"
fetch brotli-$BROTLI "https://github.com/google/brotli/archive/refs/tags/v$BROTLI.tar.gz" "$BROTLI_SHA256"
fetch woff2-$WOFF2 "https://github.com/google/woff2/archive/v$WOFF2.tar.gz" "$WOFF2_SHA256"
rm -rf ots-obj && mkdir ots-obj
for f in zlib-$ZLIB/{adler32,crc32,inffast,inflate,inftrees,uncompr,zutil}.c \
        brotli-$BROTLI/c/common/*.c brotli-$BROTLI/c/dec/*.c; do
    $CC -O2 -Ibrotli-$BROTLI/c/include -c "$f" -o "ots-obj/$(echo "$f" | tr / _).o"
done
for f in woff2-$WOFF2/src/{woff2_dec,woff2_common,woff2_out,table_tags,variable_length}.cc \
        $(ls ots-$OTS/src/*.cc | grep -v -E '/(feat|glat|gloc|sile|silf|sill)\.cc$') "$HERE/ots_jni/ots_jni.cc"; do
    $CXX -O2 -std=c++14 -Iinclude -Iots-$OTS/include -Iots-$OTS/src -Iwoff2-$WOFF2/include \
        -Ibrotli-$BROTLI/c/include -Izlib-$ZLIB -DOTS_SYNTHESIZE_MISSING_GVAR=1 -DOTS_COLR_CYCLE_CHECK=1 \
        -Wno-unused-parameter -c "$f" -o "ots-obj/$(echo "$f" | tr / _).o"
done
mkdir -p "$DIST/plugins/android/resources/native" tmp
$CXX -s -shared -static -Wl,--no-insert-timestamp ots-obj/*.o -o tmp/ots_jni.dll
mv tmp/ots_jni.dll "$DIST/plugins/android/resources/native/ots_jni.dll"
echo "built plugins/android/resources/native/ots_jni.dll"

# jni_object_tagger.dll: Google's own source (jni_object_tagger/, see its README), a JVMTI agent that
# Studio attaches to itself to tag and walk its heap for its memory usage reports.
$CXX -O2 -s -shared -static -Iinclude -Wl,--no-insert-timestamp \
    "$HERE/jni_object_tagger/jniObjectTagger.cpp" -o tmp/jni_object_tagger.dll
mv tmp/jni_object_tagger.dll "$DIST/plugins/android/resources/native/jni_object_tagger.dll"
echo "built plugins/android/resources/native/jni_object_tagger.dll"

# video_decoder.dll: Google's own source (video_decoder/, see its README), Studio's hardware video
# decoder for device mirroring through Media Foundation (OsVideoDecoder), linked as Google links it.
# neon-nv12.patch adds a bit-identical NEON NV12 -> BGRA conversion; libcxx_compat.h lets the source's
# MinGW (libstdc++) block compile against llvm-mingw's libc++.
rm -rf video_decoder && mkdir video_decoder && cp "$HERE/video_decoder/VideoDecoderWin.cc" video_decoder/
patch -s -p1 -d video_decoder --no-backup-if-mismatch < "$HERE/video_decoder/neon-nv12.patch"
$CXX -O2 -std=c++20 -s -shared -static -DNDEBUG -Iinclude -include "$HERE/video_decoder/libcxx_compat.h" \
    -Wl,--no-insert-timestamp video_decoder/VideoDecoderWin.cc -lmfplat -lmfuuid -lole32 -ld3d11 -o tmp/video_decoder.dll
mv tmp/video_decoder.dll "$DIST/plugins/android/resources/native/video_decoder.dll"
echo "built plugins/android/resources/native/video_decoder.dll"

# bin/profiler.exe: the standalone Profiler launcher (profiler/profiler.c). installer/assemble_studio.py
# gives it the icons and manifest of Google's.
mkdir -p "$DIST/bin"
$CC -O2 -s -municode -mwindows -Wl,--no-insert-timestamp "$HERE/profiler/profiler.c" -o tmp/profiler.exe
mv tmp/profiler.exe "$DIST/bin/profiler.exe"
echo "built bin/profiler.exe"

echo "done: $DIST"
