# ARM64 replacements for small JNI libraries in Android Studio

Some of Studio's plugins load small JNI libraries that Google ships for x64 only. An ARM64 IDE
can't load them, so the features behind them fall back or fail. This folder rebuilds them for
Windows ARM64, from Google's source where AOSP publishes it, otherwise from their Java declarations
and the behaviour Studio expects, along with the standalone Profiler launcher. Building needs a host
C compiler (for a test) and downloads llvm-mingw and the library sources.

| Library | Studio path | Used for | Without it |
|---|---|---|---|
| `image_converter.dll` | `plugins/android/resources/native` | Converting emulator frames from RGB888 to ARGB for the Running Devices panel (`com.android.emulator.ImageConverter`) | Studio uses its Java fallback, which reads every byte through `ByteString.byteAt()` |
| `webp_jni.dll` | `plugins/webp/lib/libwebp/win` | Reading and writing WebP images: the image editor, Convert to WebP, device frames (`com.google.webp.libwebpJNI`) | WebP images don't open and can't be created |
| `ots_jni.dll` | `plugins/android/resources/native` | Checking font files with the OpenType Sanitizer before Studio loads them into `java.awt.Font` (`com.android.tools.idea.fonts.FontSanitizer`) | Fonts can't be previewed: `FontSanitizer` throws `FontSanitizerUnavailableException` |
| `jni_object_tagger.dll` | `plugins/android/resources/native` | A JVMTI agent Studio attaches to itself to walk its heap for its memory usage reports (`com.android.tools.idea.diagnostics.heap`) | Studio can't collect those reports |
| `video_decoder.dll` | `plugins/android/resources/native` | Decoding a mirrored device's screen with the operating system's hardware decoder (Media Foundation), for H.264, HEVC, VP8 and VP9 (`com.android.tools.idea.streaming.device.OsVideoDecoder`) | Studio decodes with FFmpeg on the CPU |
| `profiler.exe` | `bin` | The standalone Profiler launcher, which starts `profiler.bat` | Runs under x64 emulation |

`image_converter.dll` converts 16 pixels per step with NEON (`ld3`/`st4`). `image_converter/test.c`
checks it, on the build host, against the formula of Studio's Java fallback for every tail length and
unaligned sources.

`webp_jni.dll` is libwebp (currently 1.6.0, checked by SHA-256) linked with the Java wrapper that
libwebp ships in `swig/libwebp_java_wrap.c`, which is the binding Studio's `libwebpJNI` class
declares. libwebp enables its NEON code on ARM64 by itself. Studio's
`WebpNativeLibHelper.getDecoderVersion()` returns a fixed "1.3.2" whatever the library is.

`ots_jni.dll` is [OTS](https://github.com/khaledhosny/ots) 9.3.0 with zlib, brotli and woff2 (for
WOFF and WOFF2), all checked by SHA-256 and linked statically, plus `ots_jni/ots_jni.cc`, which
implements `nSanitize`: it returns the sanitized font, or null when OTS rejects it. It is built
without Graphite tables, like Google's x64 library. On 961 inputs (Windows' fonts, OTF, WOFF and
WOFF2 fonts, and truncated, bit-flipped and random data) it returns byte-identical results to
Google's x64 `ots_jni.dll`.

`jni_object_tagger.dll` is Google's own source (`jni_object_tagger/`, from AOSP; see its README),
compiled unchanged. Loaded the way Studio loads it (a self-attach and `loadAgentPath`), it passes
the same checks with the same results as Google's x64 build: object tags and sizes, loaded classes
and static fields, the native search stack and node map, and a heap walk through a cycle.

`video_decoder.dll` is Google's own source (`video_decoder/`, from AOSP; see its README) with one
patch, `neon-nv12.patch`: Google converts each decoded NV12 frame to BGRA one pixel at a time, which
took about 9 ms of a 15.5 ms frame at 1440x3120; the patch converts 16 pixels per step with NEON
using the same integer math, bringing the frame to 8.4 ms. The hardware decode itself takes under
half a millisecond, and the rest is copying the frame back from the GPU. `libcxx_compat.h` lets the
source's MinGW block, written for GCC's C++ library, compile against llvm-mingw's. Driven through
its JNI functions with H.264, HEVC, VP8 and VP9 streams at a size that needs cropping, every frame
matches FFmpeg's decode (55 dB PSNR) and the output is bit-identical to Google's x64 build. In
Studio, mirroring a phone decodes on the GPU through it. AV1 is reported unsupported when the
system has no AV1 decoder, and Studio then uses FFmpeg.

`profiler.exe` (`profiler/profiler.c`) does what Google's launcher does, which ships without source:
it starts `profiler.bat` from its own folder with no console window, passes no arguments and does
not wait. `installer/assemble_studio.py` gives it the icons and manifest of Google's.

```bash
studio-natives/build.sh <idea-arm64>    # Linux or WSL; writes studio-natives/dist/
```

`dist/` is laid out like Studio's install folder. `installer/assemble_studio.py` copies it over the
assembled Studio, and stops if a file in it does not replace one Google ships.
