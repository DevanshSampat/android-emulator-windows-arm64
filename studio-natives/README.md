# ARM64 replacements for small JNI libraries in Android Studio

Some of Studio's plugins load small JNI libraries that Google ships for x64 only. An ARM64 IDE
can't load them, so the features behind them fall back or fail. This folder rebuilds them for
Windows ARM64, from their Java declarations and the behaviour Studio expects.

| Library | Studio path | Used for | Without it |
|---|---|---|---|
| `image_converter.dll` | `plugins/android/resources/native` | Converting emulator frames from RGB888 to ARGB for the Running Devices panel (`com.android.emulator.ImageConverter`) | Studio uses its Java fallback, which reads every byte through `ByteString.byteAt()` |
| `webp_jni.dll` | `plugins/webp/lib/libwebp/win` | Reading and writing WebP images: the image editor, Convert to WebP, device frames (`com.google.webp.libwebpJNI`) | WebP images don't open and can't be created |

`image_converter.dll` converts 16 pixels per step with NEON (`ld3`/`st4`). `image_converter/test.c`
checks it, on the build host, against the formula of Studio's Java fallback for every tail length and
unaligned sources.

`webp_jni.dll` is libwebp (currently 1.6.0, checked by SHA-256) linked with the Java wrapper that
libwebp ships in `swig/libwebp_java_wrap.c`, which is the binding Studio's `libwebpJNI` class
declares. libwebp enables its NEON code on ARM64 by itself. Studio's
`WebpNativeLibHelper.getDecoderVersion()` returns a fixed "1.3.2" whatever the library is.

```bash
studio-natives/build.sh <idea-arm64>    # Linux or WSL; writes studio-natives/dist/
```

`dist/` is laid out like Studio's install folder. `installer/assemble_studio.py` copies it over the
assembled Studio, and stops if a file in it does not replace one Google ships.
