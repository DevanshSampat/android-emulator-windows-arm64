# ARM64 replacements for small JNI libraries in Android Studio

Some of Studio's plugins load small JNI libraries that Google ships for x64 only. An ARM64 IDE
can't load them, so the features behind them fall back or fail. This folder rebuilds them for
Windows ARM64, from their Java declarations and the behaviour Studio expects. Building needs a host
C compiler (for a test) and downloads llvm-mingw and the library sources.

| Library | Studio path | Used for | Without it |
|---|---|---|---|
| `image_converter.dll` | `plugins/android/resources/native` | Converting emulator frames from RGB888 to ARGB for the Running Devices panel (`com.android.emulator.ImageConverter`) | Studio uses its Java fallback, which reads every byte through `ByteString.byteAt()` |
| `webp_jni.dll` | `plugins/webp/lib/libwebp/win` | Reading and writing WebP images: the image editor, Convert to WebP, device frames (`com.google.webp.libwebpJNI`) | WebP images don't open and can't be created |
| `ots_jni.dll` | `plugins/android/resources/native` | Checking font files with the OpenType Sanitizer before Studio loads them into `java.awt.Font` (`com.android.tools.idea.fonts.FontSanitizer`) | Fonts can't be previewed: `FontSanitizer` throws `FontSanitizerUnavailableException` |
| `jni_object_tagger.dll` | `plugins/android/resources/native` | A JVMTI agent Studio attaches to itself to walk its heap for its memory usage reports (`com.android.tools.idea.diagnostics.heap`) | Studio can't collect those reports |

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

```bash
studio-natives/build.sh <idea-arm64>    # Linux or WSL; writes studio-natives/dist/
```

`dist/` is laid out like Studio's install folder. `installer/assemble_studio.py` copies it over the
assembled Studio, and stops if a file in it does not replace one Google ships.
