package org.robolectric.plugins;

import java.util.Locale;
import java.util.Properties;
import javax.annotation.Priority;
import org.robolectric.annotation.ConscryptMode;
import org.robolectric.plugins.config.SingleValueConfigurer;

/**
 * Defaults {@link ConscryptMode} to {@link ConscryptMode.Mode#OFF} on Windows ARM64 (aarch64),
 * since upstream {@code conscrypt-openjdk-uber} does not ship a {@code windows-aarch_64} JNI DLL,
 * allowing Robolectric to use the ARM64 JVM's native TLS/JSSE and BouncyCastle providers instead.
 */
@Priority(100)
public class WindowsArm64ConscryptModeConfigurer
    extends SingleValueConfigurer<ConscryptMode, ConscryptMode.Mode> {

  public WindowsArm64ConscryptModeConfigurer(
      Properties systemProperties, PackagePropertiesLoader propertyFileLoader) {
    super(
        ConscryptMode.class,
        ConscryptMode.Mode.class,
        isWindowsArm64() ? ConscryptMode.Mode.OFF : ConscryptMode.Mode.ON,
        propertyFileLoader,
        systemProperties);
  }

  private static boolean isWindowsArm64() {
    String os = System.getProperty("os.name", "").toLowerCase(Locale.US);
    String arch = System.getProperty("os.arch", "").toLowerCase(Locale.US);
    return os.contains("win") && (arch.equals("aarch64") || arch.equals("arm64"));
  }
}
