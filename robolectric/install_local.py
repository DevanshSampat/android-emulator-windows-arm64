"""Deploy native Windows ARM64 Robolectric runtime plugin & Gradle init hook locally."""
import os
import shutil

ROOT = os.path.dirname(os.path.abspath(__file__))
JAR_SRC = os.path.join(ROOT, "dist", "robolectric-windows-arm64.jar")
INIT_SRC = os.path.join(ROOT, "gradle", "android-studio-arm64-robolectric.init.gradle")

assert os.path.isfile(JAR_SRC), f"Missing {JAR_SRC}; run build_plugin.py first"
assert os.path.isfile(INIT_SRC), f"Missing {INIT_SRC}"

# 1. Install into %LOCALAPPDATA%\Android\Sdk\emulator\robolectric-arm64
sdk_robo_dir = os.path.join(os.environ["LOCALAPPDATA"], "Android", "Sdk", "emulator", "robolectric-arm64")
os.makedirs(sdk_robo_dir, exist_ok=True)
shutil.copy2(JAR_SRC, os.path.join(sdk_robo_dir, "robolectric-windows-arm64.jar"))
shutil.copy2(INIT_SRC, os.path.join(sdk_robo_dir, "android-studio-arm64-robolectric.init.gradle"))
print(f"[1/3] Installed plugin & init script to: {sdk_robo_dir}")

# 2. Install into %USERPROFILE%\.gradle\init.d
gradle_init_dir = os.path.join(os.path.expanduser("~"), ".gradle", "init.d")
os.makedirs(gradle_init_dir, exist_ok=True)
dst_init = os.path.join(gradle_init_dir, "android-studio-arm64-robolectric.init.gradle")
shutil.copy2(INIT_SRC, dst_init)
print(f"[2/3] Installed global Gradle init hook to: {dst_init}")

# 3. Also copy into C:\Program Files\Android\Android Studio\plugins\robolectric-arm64 if writable
studio_robo_dir = r"C:\Program Files\Android\Android Studio\plugins\robolectric-arm64"
try:
    os.makedirs(studio_robo_dir, exist_ok=True)
    shutil.copy2(JAR_SRC, os.path.join(studio_robo_dir, "robolectric-windows-arm64.jar"))
    shutil.copy2(INIT_SRC, os.path.join(studio_robo_dir, "android-studio-arm64-robolectric.init.gradle"))
    print(f"[3/3] Installed plugin to Android Studio plugins dir: {studio_robo_dir}")
except PermissionError:
    print(f"[3/3] Skipped {studio_robo_dir} (admin required; active via SDK directory & installer)")

print("Deployment complete!")
