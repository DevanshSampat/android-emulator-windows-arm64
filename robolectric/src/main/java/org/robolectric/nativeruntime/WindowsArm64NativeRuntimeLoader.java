package org.robolectric.nativeruntime;

import android.os.Build;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.lang.reflect.Method;
import java.net.URISyntaxException;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collection;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.stream.Stream;
import javax.annotation.Priority;
import org.robolectric.pluginapi.NativeRuntimeLoader;
import org.robolectric.shadow.api.Shadow;
import org.robolectric.util.PerfStatsCollector;
import org.robolectric.util.ReflectionHelpers;
import org.robolectric.util.ReflectionHelpers.ClassParameter;
import org.robolectric.util.TempDirectory;

/**
 * Native Windows 11 ARM64 (aarch64) implementation of Robolectric's {@link NativeRuntimeLoader}.
 *
 * <p>Registered via {@code META-INF/services/org.robolectric.pluginapi.NativeRuntimeLoader} with
 * {@code @Priority(100)} so it supersedes {@link DefaultNativeRuntimeLoader}
 * ({@code @Priority(Integer.MIN_VALUE)}) automatically on Windows ARM64 JVMs while delegating to
 * {@link DefaultNativeRuntimeLoader} on all other OS/architecture combinations.
 */
@Priority(100)
public class WindowsArm64NativeRuntimeLoader extends DefaultNativeRuntimeLoader {

  private static final int SDK_P = 28;
  private static final int SDK_VANILLA_ICE_CREAM = 35;
  private static final int SDK_BAKLAVA = 36;

  private static final String SHIM_RESOURCE_PATH =
      "/native/windows/aarch64/robolectric_jni_shim.dll";
  private static final String PRIMARY_DLL_CLAIMED_PROP = "robolectric.arm64.primary.dll.claimed";

  private static final List<String> FALLBACK_CORE_NATIVES =
      Arrays.asList(
          "android.animation.PropertyValuesHolder",
          "android.database.CursorWindow",
          "android.database.sqlite.SQLiteConnection",
          "android.database.sqlite.SQLiteRawStatement",
          "android.media.ImageReader",
          "android.os.SystemProperties",
          "android.text.Hyphenator",
          "android.view.Surface",
          "com.android.internal.util.VirtualRefBasePtr",
          "libcore.util.NativeAllocationRegistry");

  private static final List<String> FALLBACK_RESOURCE_NATIVES =
      Arrays.asList(
          "android.content.res.ApkAssets",
          "android.content.res.AssetManager",
          "android.content.res.StringBlock",
          "android.content.res.XmlBlock");

  private static final List<String> FALLBACK_GRAPHICS_NATIVES =
      Arrays.asList(
          "android.graphics.Bitmap",
          "android.graphics.BitmapFactory",
          "android.graphics.BitmapRegionDecoder",
          "android.graphics.ByteBufferStreamAdaptor",
          "android.graphics.Camera",
          "android.graphics.Canvas",
          "android.graphics.CanvasProperty",
          "android.graphics.Color",
          "android.graphics.ColorFilter",
          "android.graphics.ColorSpace",
          "android.graphics.CreateJavaOutputStreamAdaptor",
          "android.graphics.DrawFilter",
          "android.graphics.FontFamily",
          "android.graphics.Gainmap",
          "android.graphics.Graphics",
          "android.graphics.HardwareRenderer",
          "android.graphics.HardwareRendererObserver",
          "android.graphics.ImageDecoder",
          "android.graphics.Interpolator",
          "android.graphics.MaskFilter",
          "android.graphics.Matrix",
          "android.graphics.NinePatch",
          "android.graphics.Paint",
          "android.graphics.Path",
          "android.graphics.PathEffect",
          "android.graphics.PathIterator",
          "android.graphics.PathMeasure",
          "android.graphics.Picture",
          "android.graphics.RecordingCanvas",
          "android.graphics.Region",
          "android.graphics.RenderEffect",
          "android.graphics.RenderNode",
          "android.graphics.Shader",
          "android.graphics.Typeface",
          "android.graphics.YuvImage",
          "android.graphics.animation.NativeInterpolatorFactory",
          "android.graphics.animation.RenderNodeAnimator",
          "android.graphics.drawable.AnimatedVectorDrawable",
          "android.graphics.drawable.AnimatedImageDrawable",
          "android.graphics.drawable.VectorDrawable",
          "android.graphics.fonts.Font",
          "android.graphics.fonts.FontFamily",
          "android.graphics.text.LineBreaker",
          "android.graphics.text.MeasuredText",
          "android.graphics.text.TextRunShaper",
          "android.util.PathParser");

  private static final List<String> FALLBACK_DEFERRED_INITIALIZERS =
      Arrays.asList(
          "android.graphics.FontFamily",
          "android.graphics.Path",
          "android.graphics.PathIterator",
          "android.graphics.Typeface",
          "android.graphics.text.MeasuredText$Builder",
          "android.media.ImageReader");

  private TempDirectory shimTempDirectory;

  private static native int nativeLoadHostRuntime(
      String libAndroidRuntimePath,
      String hyphenDataDir,
      Class<?> dummyClass,
      int sdkInt,
      boolean debugLog);

  private static boolean isWindowsArm64() {
    String os = System.getProperty("os.name", "").toLowerCase(Locale.US);
    String arch = System.getProperty("os.arch", "").toLowerCase(Locale.US);
    return os.contains("win") && (arch.equals("aarch64") || arch.equals("arm64"));
  }

  @Override
  public synchronized void ensureLoaded() {
    if (!isWindowsArm64()) {
      super.ensureLoaded();
      return;
    }
    if (loaded.get()) {
      return;
    }
    loaded.set(true);

    PerfStatsCollector.getInstance()
        .measure(
            "loadNativeRuntimeArm64",
            () -> {
              try {
                loadWindowsArm64Runtime();
              } catch (IOException e) {
                throw new AssertionError(
                    "Unable to load Windows ARM64 Robolectric native runtime", e);
              }
            });
  }

  private void loadWindowsArm64Runtime() throws IOException {
    Path layoutlibData = locateLayoutlibDataDir();
    Path runtimeDll = layoutlibData.resolve("win").resolve("lib64").resolve("libandroid_runtime.dll");
    if (!Files.isRegularFile(runtimeDll)) {
      throw new IOException("ARM64 libandroid_runtime.dll not found at: " + runtimeDll);
    }

    Path icuFile = findIcuDatFile(layoutlibData.resolve("icu"));
    Path fontsDir = layoutlibData.resolve("fonts");
    Path hyphenDir = layoutlibData.resolve("hyphen-data");

    // Extract a per-sandbox copy of the lightweight JNI shim DLL (~25 KB) so multiple
    // Robolectric SdkSandboxClassLoaders in the same JVM never collide on System.load().
    shimTempDirectory = new TempDirectory("robolectric-arm64-shim");
    Path shimDll = shimTempDirectory.getBasePath().resolve("robolectric_jni_shim.dll");
    try (InputStream in =
        WindowsArm64NativeRuntimeLoader.class.getResourceAsStream(SHIM_RESOURCE_PATH)) {
      if (in == null) {
        throw new IOException("Missing embedded resource " + SHIM_RESOURCE_PATH);
      }
      Files.copy(in, shimDll, StandardCopyOption.REPLACE_EXISTING);
    }
    System.load(shimDll.toAbsolutePath().toString());

    System.setProperty(
        "robolectric.nativeruntime.fontdir",
        fontsDir.toAbsolutePath().toString() + File.separator);
    System.setProperty("icu.locale.default", Locale.getDefault().toLanguageTag());

    Map<String, String> savedProps = new HashMap<>();
    String[] keysToSave = {
      "use_base_native_hostruntime",
      "core_native_classes",
      "graphics_native_classes",
      "method_binding_format",
      "icu.data.path"
    };
    for (String k : keysToSave) {
      savedProps.put(k, System.getProperty(k));
    }

    boolean debug = Boolean.getBoolean("robolectric.arm64.debug");
    int sdkInt = Build.VERSION.SDK_INT;

    try {
      synchronized (System.class) {
        Path effectiveRuntimeDll = runtimeDll;
        if (!"true".equals(System.getProperty(PRIMARY_DLL_CLAIMED_PROP))) {
          System.setProperty(PRIMARY_DLL_CLAIMED_PROP, "true");
        } else {
          // Second or subsequent SdkSandboxClassLoader in the same JVM: copy libandroid_runtime.dll
          // into this sandbox's temp directory (preserving its exact filename for HWUI symbol lookup)
          // so Win32 loads a fresh HMODULE with isolated C++ static globals (gBitmap_class, etc.).
          Path sandboxCopy = shimTempDirectory.getBasePath().resolve("libandroid_runtime.dll");
          Files.copy(
              runtimeDll,
              sandboxCopy,
              StandardCopyOption.COPY_ATTRIBUTES,
              StandardCopyOption.REPLACE_EXISTING);
          effectiveRuntimeDll = sandboxCopy;
        }

        System.setProperty("icu.data.path", icuFile.toAbsolutePath().toString());
        System.setProperty("use_base_native_hostruntime", "true");
        System.setProperty("core_native_classes", String.join(",", resolveCoreNatives(sdkInt)));
        System.setProperty("graphics_native_classes", String.join(",", resolveGraphicsNatives()));
        System.setProperty("method_binding_format", METHOD_BINDING_FORMAT);

        String hyphenPathStr = hyphenDir.toAbsolutePath().toString();
        int rc =
            nativeLoadHostRuntime(
                effectiveRuntimeDll.toAbsolutePath().toString(),
                hyphenPathStr,
                WindowsArm64ShimDummy.class,
                sdkInt,
                debug);
        if (rc < 0) {
          throw new IOException("nativeLoadHostRuntime failed with code " + rc);
        }
      }
    } finally {
      for (Map.Entry<String, String> entry : savedProps.entrySet()) {
        if (entry.getValue() == null) {
          System.clearProperty(entry.getKey());
        } else {
          System.setProperty(entry.getKey(), entry.getValue());
        }
      }
      // Keep icu.data.path populated for any Java-side callers inspecting it.
      System.setProperty("icu.data.path", icuFile.toAbsolutePath().toString());
    }

    String hyphenPathStr = hyphenDir.toAbsolutePath().toString();
    if (sdkInt >= SDK_VANILLA_ICE_CREAM) {
      invokeDeferredInitializersCompat();
      setNativePropertySafe("ro.hyphen.data.dir", hyphenPathStr);
      ReflectionHelpers.callStaticMethod(
          Shadow.class.getClassLoader(),
          "android.graphics.Typeface",
          "loadPreinstalledSystemFontMap");
    } else {
      System.setProperty("hyphen.data.dir", hyphenPathStr);
    }

    if (sdkInt >= SDK_P) {
      ReflectionHelpers.callStaticMethod(
          Shadow.class.getClassLoader(), "android.text.Hyphenator", "init");
    }
  }

  @SuppressWarnings("unchecked")
  private List<String> resolveCoreNatives(int sdkInt) {
    try {
      Method m = DefaultNativeRuntimeLoader.class.getDeclaredMethod("getCoreClassNatives");
      m.setAccessible(true);
      Object res = m.invoke(this);
      if (res instanceof Collection) {
        return new ArrayList<>((Collection<String>) res);
      }
    } catch (Throwable ignored) {
    }
    List<String> list = new ArrayList<>(FALLBACK_CORE_NATIVES);
    if (sdkInt >= SDK_BAKLAVA) {
      list.addAll(FALLBACK_RESOURCE_NATIVES);
    }
    return list;
  }

  @SuppressWarnings("unchecked")
  private List<String> resolveGraphicsNatives() {
    List<String> base = FALLBACK_GRAPHICS_NATIVES;
    try {
      Method m = DefaultNativeRuntimeLoader.class.getDeclaredMethod("getGraphicsNatives");
      m.setAccessible(true);
      Object res = m.invoke(this);
      if (res instanceof Collection) {
        base = new ArrayList<>((Collection<String>) res);
      }
    } catch (Throwable ignored) {
    }
    // Register foundational font/geometry/color primitives BEFORE Typeface and Paint so that on
    // SDK <= 34 (where <clinit> is not pre-deferred by android-all) Typeface.<clinit> finds
    // FontNatives, FontFamilyBuilderNatives, and FontsFontFamilyNatives already bound, while every
    // class still receives its genuine jclass and exact jfieldID offsets on JDK 17..25+.
    List<String> priorityFirst =
        Arrays.asList(
            "android.util.PathParser",
            "android.graphics.Matrix",
            "android.graphics.Region",
            "android.graphics.Path",
            "android.graphics.ColorSpace",
            "android.graphics.fonts.FontFileUtil",
            "android.graphics.fonts.Font",
            "android.graphics.fonts.FontFamily",
            "android.graphics.FontFamily");
    List<String> ordered = new ArrayList<>(base.size() + priorityFirst.size());
    for (String p : priorityFirst) {
      if (base.contains(p)) {
        ordered.add(p);
      }
    }
    for (String item : base) {
      if (!priorityFirst.contains(item) || item.equals("android.graphics.FontFamily")) {
        // Note: upstream GRAPHICS_CLASS_NATIVES contains both android.graphics.FontFamily and
        // android.graphics.fonts.FontFamily; preserve all non-duplicate entries in order.
        if (!ordered.contains(item)) {
          ordered.add(item);
        }
      }
    }
    return ordered;
  }

  @SuppressWarnings("unchecked")
  private List<String> resolveDeferredInitializers() {
    try {
      Method m = DefaultNativeRuntimeLoader.class.getDeclaredMethod("getDeferredStaticInitializers");
      m.setAccessible(true);
      Object res = m.invoke(this);
      if (res instanceof Collection) {
        return new ArrayList<>((Collection<String>) res);
      }
    } catch (Throwable ignored) {
    }
    return FALLBACK_DEFERRED_INITIALIZERS;
  }

  private void invokeDeferredInitializersCompat() {
    ClassLoader cl = Shadow.class.getClassLoader();
    for (String className : resolveDeferredInitializers()) {
      try {
        Class<?> cls = Class.forName(className, false, cl);
        Method m = cls.getDeclaredMethod("__staticInitializer__");
        m.setAccessible(true);
        m.invoke(null);
      } catch (Throwable ignored) {
        // Class or deferred initializer does not exist in this SDK version.
      }
    }
  }

  private static void setNativePropertySafe(String key, String value) {
    try {
      String nativeSetMethodName =
          Shadow.directNativeMethodName("android.os.SystemProperties", "native_set");
      ReflectionHelpers.callStaticMethod(
          Shadow.class.getClassLoader(),
          "android.os.SystemProperties",
          nativeSetMethodName,
          ClassParameter.from(String.class, key),
          ClassParameter.from(String.class, value));
    } catch (Throwable ignored) {
    }
  }

  private static Path findIcuDatFile(Path icuDir) throws IOException {
    if (!Files.isDirectory(icuDir)) {
      throw new IOException("ICU directory missing: " + icuDir);
    }
    try (Stream<Path> s = Files.list(icuDir)) {
      return s.filter(p -> p.getFileName().toString().startsWith("icudt")
              && p.getFileName().toString().endsWith(".dat"))
          .findFirst()
          .orElseThrow(() -> new IOException("No icudt*.dat found in " + icuDir));
    }
  }

  private static boolean isArm64PeDll(Path dll) {
    if (!Files.isRegularFile(dll)) {
      return false;
    }
    try (RandomAccessFile raf = new RandomAccessFile(dll.toFile(), "r")) {
      if (raf.length() < 0x40) {
        return false;
      }
      if (raf.readUnsignedByte() != 'M' || raf.readUnsignedByte() != 'Z') {
        return false;
      }
      raf.seek(0x3C);
      long peOffset = Integer.toUnsignedLong(Integer.reverseBytes(raf.readInt()));
      if (peOffset + 6 > raf.length()) {
        return false;
      }
      raf.seek(peOffset);
      if (raf.readInt() != 0x50450000) { // "PE\0\0" big-endian
        return false;
      }
      int machine = Short.toUnsignedInt(Short.reverseBytes(raf.readShort()));
      return machine == 0xAA64;
    } catch (IOException e) {
      return false;
    }
  }

  private static void addStudioInstallCandidate(List<Path> candidates, Path installDirFile) {
    if (installDirFile != null && Files.isRegularFile(installDirFile)) {
      try {
        String raw =
            new String(Files.readAllBytes(installDirFile), StandardCharsets.UTF_8).trim();
        if (!raw.isEmpty()) {
          candidates.add(
              Paths.get(raw)
                  .resolve("plugins")
                  .resolve("design-tools")
                  .resolve("resources")
                  .resolve("layoutlib")
                  .resolve("data"));
        }
      } catch (IOException | RuntimeException ignored) {
      }
    }
  }

  private static Path locateLayoutlibDataDir() throws IOException {
    List<Path> candidates = new ArrayList<>();

    String propDir = System.getProperty("robolectric.arm64.layoutlib.data");
    if (propDir != null && !propDir.isEmpty()) {
      candidates.add(Paths.get(propDir));
    }

    String envDir = System.getenv("ROBOLECTRIC_ARM64_LAYOUTLIB_DATA");
    if (envDir != null && !envDir.isEmpty()) {
      candidates.add(Paths.get(envDir));
    }

    // Relative to <AndroidStudio>/plugins/robolectric-arm64/robolectric-windows-arm64.jar
    // or studio-install-dir.txt written alongside the SDK copy by the NSIS installer.
    try {
      URL codeUrl =
          WindowsArm64NativeRuntimeLoader.class
              .getProtectionDomain()
              .getCodeSource()
              .getLocation();
      if (codeUrl != null) {
        Path jarPath = Paths.get(codeUrl.toURI()).toAbsolutePath();
        Path jarDir = jarPath.getParent();
        if (jarDir != null) {
          addStudioInstallCandidate(candidates, jarDir.resolve("studio-install-dir.txt"));
          Path pluginsDir = jarDir.getParent();
          if (pluginsDir != null) {
            candidates.add(
                pluginsDir
                    .resolve("design-tools")
                    .resolve("resources")
                    .resolve("layoutlib")
                    .resolve("data"));
          }
        }
      }
    } catch (URISyntaxException | RuntimeException ignored) {
    }

    String localAppData = System.getenv("LOCALAPPDATA");
    if (localAppData != null) {
      addStudioInstallCandidate(
          candidates,
          Paths.get(
              localAppData,
              "Android",
              "Sdk",
              "emulator",
              "robolectric-arm64",
              "studio-install-dir.txt"));
    }

    // Standard Android Studio Windows ARM64 installation locations
    String progFiles = System.getenv("ProgramFiles");
    if (progFiles != null) {
      candidates.add(
          Paths.get(
              progFiles,
              "Android",
              "Android Studio",
              "plugins",
              "design-tools",
              "resources",
              "layoutlib",
              "data"));
    }
    candidates.add(
        Paths.get(
            "C:\\Program Files\\Android\\Android Studio\\plugins\\design-tools\\resources\\layoutlib\\data"));

    for (Path p : candidates) {
      if (p != null
          && isArm64PeDll(p.resolve("win").resolve("lib64").resolve("libandroid_runtime.dll"))) {
        return p;
      }
    }

    throw new IOException(
        "Could not locate Android Studio ARM64 layoutlib/data directory (PE ARM64 0xAA64). Checked: "
            + candidates);
  }
}
