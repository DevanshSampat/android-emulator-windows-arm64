# ARM64 replacements for small JNI libraries in Android Studio

Some of Studio's plugins load small JNI libraries that Google ships for x64 only. An ARM64 IDE
can't load them, so the features behind them fall back or fail. This folder rebuilds them for
Windows ARM64, from their Java declarations and the behaviour Studio expects.

| Library | Studio path | Used for | Without it |
|---|---|---|---|
| `image_converter.dll` | `plugins/android/resources/native` | Converting emulator frames from RGB888 to ARGB for the Running Devices panel (`com.android.emulator.ImageConverter`) | Studio uses its Java fallback, which reads every byte through `ByteString.byteAt()` |

`image_converter.dll` converts 16 pixels per step with NEON (`ld3`/`st4`). `image_converter/test.c`
checks it, on the build host, against the formula of Studio's Java fallback for every tail length and
unaligned sources.

```bash
studio-natives/build.sh <idea-arm64>    # Linux or WSL; writes studio-natives/dist/
```

`dist/` is laid out like Studio's install folder. `installer/assemble_studio.py` copies it over the
assembled Studio, and stops if a file in it does not replace one Google ships.
