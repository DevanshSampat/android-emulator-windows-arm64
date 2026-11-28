# Native Robolectric Runtime for Windows 11 ARM64 (`aarch64`)

Enables out-of-the-box **Robolectric Native Runtime (`RNG` + Native SQLite + ICU)** on **Android Studio for Windows ARM64** across both modern (`SDK >= 35`, `$$robo$$...$nativeBinding`) and legacy (`SDK <= 34`, `org.robolectric.nativeruntime.*Natives`) Android SDK targets, and across OpenJDK 17/21 as well as Android Studio's bundled ARM64 JetBrains Runtime 25.

## Why This Exists

Upstream Robolectric (`org.robolectric:nativeruntime` / `DefaultNativeRuntimeLoader`) rejects Windows 11 ARM64 (`os.arch = aarch64`) with:

```text
The Robolectric native runtime is not supported on Windows 11 (aarch64)
```

In addition, `org.conscrypt:conscrypt-openjdk-uber` ships native libraries only for `windows-x86_64`, causing `AndroidTestEnvironment.createConscryptProvider()` to fail on Windows ARM64 JVMs unless `ConscryptMode` defaults to `OFF`.

## Architecture

1. **Reuse of Native ARM64 Android HostRuntime (`libandroid_runtime.dll`):**
   Android Studio for Windows ARM64 already ships an AOSP-built `PE32+ ARM64` (`0xAA64`) `libandroid_runtime.dll` + `icudt78l.dat` + system fonts + hyphenation data under `plugins/design-tools/resources/layoutlib/data`, compiled with `HostRuntime` (`core_native_classes`, `graphics_native_classes`, `$$robo$$${method}$nativeBinding`).
2. **Native ARM64 JNI Compatibility Shim (`native/robolectric_jni_shim.cpp` -> `robolectric_jni_shim.dll`):**
   - Intercepts `JNI_OnLoad` in-place on HotSpot's genuine thread `JNIEnv*` (preserving HotSpot's `JavaThread::thread_from_jni_env` invariant).
   - Absorbs missing classes, fields, methods, and `RegisterNatives` mismatches across Android SDK versions via `WindowsArm64ShimDummy`.
   - Adapts Android 17 vs. SDK <= 36 native ABI differences via C++ thunks (`Bitmap.<init>` leading `bitmapId` stripping, `SQLiteConnection.nativeClose`, `HardwareRenderer.nCreateProxy` / `nSyncAndDrawFrame` 12->14 `frameInfo` padding / `nIsDrawingEnabled` / `preload` / `setupShadersDiskCache`, and `ImageDecoder.nDecodeBitmap`).
   - Bridges legacy SDK <= 34 `org.robolectric.nativeruntime.*Natives` classes (`CanvasNatives`, `PaintNatives`, `TypefaceNatives`, `FontFamilyBuilderNatives`, `LineBreakerNatives`, `SQLiteConnectionNatives`, etc.) directly to the native HostRuntime implementations.
   - Pins itself (`GET_MODULE_HANDLE_EX_FLAG_PIN`) so persistent JNI hooks survive multi-sandbox classloader GC on JDK 17–25.
3. **ServiceLoader Plugins (`robolectric-windows-arm64.jar`):**
   - `org.robolectric.nativeruntime.WindowsArm64NativeRuntimeLoader` (`@Priority(100)` `NativeRuntimeLoader`): Activates on Windows `aarch64`/`arm64`, configures `icu.data.path` and `font_location`, loads `libandroid_runtime.dll` + `robolectric_jni_shim.dll`, and isolates additional Robolectric sandboxes in per-sandbox copies.
   - `org.robolectric.plugins.WindowsArm64ConscryptModeConfigurer` (`@Priority(100)` `Configurer`): Defaults `ConscryptMode` to `OFF` on Windows ARM64 while honoring explicit `@ConscryptMode` annotations.
4. **Zero-Config Global Gradle Init Hook (`gradle/android-studio-arm64-robolectric.init.gradle`):**
   Installed to `%USERPROFILE%\.gradle\init.d\android-studio-arm64-robolectric.init.gradle`. Automatically attaches `robolectric-windows-arm64.jar` to `Test` tasks on Windows ARM64, passes `robolectric.arm64.layoutlib.data` and `robolectric.conscryptMode=OFF`, and adds `--enable-native-access=ALL-UNNAMED` on JDK 24+.

## Building & Verifying

1. **Compile `robolectric_jni_shim.dll` (via WSL2 `llvm-mingw` `aarch64-w64-windows-gnu`):**
   ```bash
   /opt/llvm-mingw/bin/clang++ -target aarch64-w64-windows-gnu -shared -O2 -std=gnu++20 \
     -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00 -D__USE_MINGW_ANSI_STDIO=1 \
     -I"$HOME/layoutlib/src/libnativehelper/include_jni" \
     native/robolectric_jni_shim.cpp -o dist/robolectric_jni_shim.dll \
     -Wl,--kill-at -static-libstdc++ -Wl,-Bstatic -lc++ -lunwind -Wl,-Bdynamic -lucrt -lkernel32
   ```
2. **Build `dist/robolectric-windows-arm64.jar`:**
   ```powershell
   python build_plugin.py
   ```
3. **Run Multi-JVM & Multi-SDK Verification Suite (OpenJDK 17 + Studio JBR 25, SDK 35 + SDK 34):**
   ```powershell
   python verify_suite.py
   ```
4. **Install Locally on Current Machine:**
   ```powershell
   python install_local.py
   ```

## Installer & Distribution Integration

- `android-emulator-windows-arm64/installer/stage.py`: Stages `robolectric-arm64/robolectric-windows-arm64.jar` and `android-studio-arm64-robolectric.init.gradle` into `emulator.7z`.
- `android-emulator-windows-arm64/installer/assemble_studio.py`: Bundles `plugins/robolectric-arm64/` into the assembled Android Studio ARM64 tree.
- `AndroidStudioInstaller.nsi`: Installs `android-studio-arm64-robolectric.init.gradle` into `$PROFILE\.gradle\init.d\` during setup and removes it cleanly during uninstall.
