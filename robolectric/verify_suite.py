import os
import subprocess

ROOT = os.path.dirname(os.path.abspath(__file__))
PLUGIN_JAR = os.path.join(ROOT, "dist", "robolectric-windows-arm64.jar")
TEST_SRC = os.path.join(ROOT, "verify", "WindowsArm64RobolectricVerifyTest.java")
TEST_CLASSES = os.path.join(ROOT, "build", "verify-classes")
os.makedirs(TEST_CLASSES, exist_ok=True)

JDK17 = r"C:\Program Files\Microsoft\jdk-17.0.20.101-hotspot"
JBR25 = r"C:\Program Files\Android\Android Studio\jbr"

# Collect full Robolectric + JUnit4 + AndroidX/Guava dependencies from ~/.gradle/caches
gradle_files = os.path.expanduser(r"~\.gradle\caches\modules-2\files-2.1")
wanted_groups = [
    "org.robolectric",
    "junit",
    "org.hamcrest",
    "com.google.guava",
    "com.google.auto.value",
    "com.google.errorprone",
    "javax.annotation",
    "javax.inject",
    "jakarta.inject",
    "org.ow2.asm",
    "org.bouncycastle",
    "org.conscrypt",
    "com.almworks.sqlite4java",
    "com.ibm.icu",
    "androidx.test",
    "androidx.annotation",
]

cp = [PLUGIN_JAR, TEST_CLASSES]
seen_names = set()
import zipfile
aar_classes_dir = os.path.join(ROOT, "build", "aar-jars")
os.makedirs(aar_classes_dir, exist_ok=True)

for grp in wanted_groups:
    gdir = os.path.join(gradle_files, grp)
    if not os.path.isdir(gdir):
        continue
    for r, _, files in os.walk(gdir):
        for fn in sorted(files):
            if fn.endswith(".jar") and not fn.endswith(("-sources.jar", "-javadoc.jar")):
                cp.append(os.path.join(r, fn))
            elif fn.endswith(".aar"):
                aar_p = os.path.join(r, fn)
                out_j = os.path.join(aar_classes_dir, fn[:-4] + ".jar")
                if not os.path.isfile(out_j):
                    with zipfile.ZipFile(aar_p) as zf:
                        if "classes.jar" in zf.namelist():
                            with open(out_j, "wb") as wf:
                                wf.write(zf.read("classes.jar"))
                if os.path.isfile(out_j):
                    cp.append(out_j)

# Find SDK stub android.jar (just like AGP puts on unit test runtime classpath)
import glob
sdk_jars = sorted(glob.glob(os.path.expanduser(r"~\AppData\Local\Android\Sdk\platforms\android-*\android.jar")))
assert sdk_jars, "No android.jar found in Android SDK platforms/"
compile_cp = ";".join([sdk_jars[-1]] + cp)
javac = os.path.join(JDK17, "bin", "javac.exe")
print("1. Compiling WindowsArm64RobolectricVerifyTest.java...")
res_c = subprocess.run([javac, "--release", "17", "-cp", compile_cp, "-d", TEST_CLASSES, TEST_SRC], capture_output=True, text=True)
if res_c.returncode != 0:
    print("JAVAC FAILED:\n", res_c.stderr)
    raise SystemExit(1)

run_cp = ";".join(cp + [sdk_jars[-1]])
for label, jdk_home, extra_jvm in [
    ("ARM64 OpenJDK 17 (Gradle Default)", JDK17, []),
    ("ARM64 JetBrains Runtime 25 (Android Studio Bundled JBR)", JBR25, ["--enable-native-access=ALL-UNNAMED"]),
]:
    java_exe = os.path.join(jdk_home, "bin", "java.exe")
    print(f"\n=== Running Verification Suite on {label} ===")
    cmd = (
        [java_exe]
        + extra_jvm
        + [
            "--add-opens=java.base/java.lang=ALL-UNNAMED",
            "--add-opens=java.base/java.io=ALL-UNNAMED",
            "--add-opens=java.base/java.util=ALL-UNNAMED",
            "-Drobolectric.conscryptMode=OFF",
            "-cp",
            run_cp,
            "org.junit.runner.JUnitCore",
            "org.robolectric.arm64.verify.WindowsArm64RobolectricVerifyTest",
        ]
    )
    res = subprocess.run(cmd, capture_output=True, text=True)
    print(f"Exit code: {res.returncode} (0x{res.returncode & 0xffffffff:08X})")
    print("STDOUT:\n", res.stdout)
    if res.stderr:
        print("STDERR:\n", res.stderr)
    if res.returncode != 0:
        raise SystemExit(res.returncode)

print("\nALL VERIFICATION SUITES PASSED ON BOTH JDK 17 AND JBR 25 (NATIVE WINDOWS ARM64)!")
