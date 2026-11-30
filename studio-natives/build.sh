#!/usr/bin/env bash
# Build ARM64 replacements for small x64-only JNI libraries in Android Studio's plugins.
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
set -euo pipefail

LLVM_MINGW=20261117
LIBWEBP=1.6.0
LIBWEBP_SHA256=e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564

[ $# -eq 1 ] || { sed -n '2,12p' "$0"; exit 2; }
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
mkdir -p include && cp "$IDEA/jbr/include/jni.h" "$IDEA/jbr/include/win32/jni_md.h" include/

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
if [ ! -f "$WEBP/swig/libwebp_java_wrap.c" ]; then
    curl -fL -o webp.tar.gz "https://storage.googleapis.com/downloads.webmproject.org/releases/webp/$WEBP.tar.gz"
    echo "$LIBWEBP_SHA256  webp.tar.gz" | sha256sum -c -
    rm -rf "$WEBP" && tar xzf webp.tar.gz && rm webp.tar.gz
fi
dll webp_jni.dll plugins/webp/lib/libwebp/win -I"$WEBP" -I"$WEBP/src" -Wno-unused-function \
    "$WEBP/swig/libwebp_java_wrap.c" "$WEBP"/src/{dec,dsp,enc,utils}/*.c "$WEBP"/sharpyuv/*.c

echo "done: $DIST"
