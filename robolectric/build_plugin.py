import glob
import os
import shutil
import subprocess
import zipfile

ROOT = os.path.dirname(os.path.abspath(__file__))
DIST = os.path.join(ROOT, "dist")
BUILD = os.path.join(ROOT, "build")
os.makedirs(DIST, exist_ok=True)
os.makedirs(BUILD, exist_ok=True)

STUDIO_DIR = os.environ.get("ANDROID_STUDIO_DIR", r"C:\Program Files\Android\Android Studio")
JBR_DIR = os.path.join(STUDIO_DIR, "jbr")
JAVAC = os.path.join(JBR_DIR, "bin", "javac.exe")

# Convert Windows drive path (e.g. C:\foo\bar) to WSL /mnt/c/foo/bar dynamically.
WSL_ROOT = "/mnt/" + ROOT[0].lower() + ROOT[2:].replace("\\", "/")
LAYOUTLIB_WSL_SRC = os.environ.get("LAYOUTLIB_WSL_SRC", "$HOME/layoutlib/src")

print("1. Compiling native ARM64 robolectric_jni_shim.dll via LLVM-MinGW...")
wsl_cmd = (
    f'set -e; '
    f'SRC_DIR="{LAYOUTLIB_WSL_SRC}"; '
    f'if [ ! -d "$SRC_DIR/libnativehelper/include_jni" ]; then '
    f'  for d in /home/*/layoutlib/src; do [ -d "$d/libnativehelper/include_jni" ] && SRC_DIR="$d" && break; done; '
    f'fi; '
    f'CLANGXX="$SRC_DIR/prebuilts/clang/host/linux-arm64/clang-r584948b/bin/clang++"; '
    f'if [ -x "$CLANGXX" ]; then '
    f'  "$CLANGXX" -target aarch64-w64-windows-gnu --sysroot /opt/llvm-mingw/aarch64-w64-mingw32 '
    f'  -O2 -std=gnu++20 -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00 -D__USE_MINGW_ANSI_STDIO=1 -D_LIBCPP_HAS_THREAD_API_WIN32=1 '
    f'  -nostdinc++ -I"$SRC_DIR/prebuilts/clang/host/linux-x86/clang-r584948b/include/aarch64-w64-windows-gnu/c++/v1" '
    f'  -isystem /opt/llvm-mingw/aarch64-w64-mingw32/include -I"$SRC_DIR/libnativehelper/include_jni" '
    f'  -shared -fuse-ld=/opt/llvm-mingw/bin/ld.lld -B/opt/llvm-mingw/aarch64-w64-mingw32/bin -L/opt/llvm-mingw/aarch64-w64-mingw32/lib '
    f'  -rtlib=compiler-rt -nostdlib++ "{WSL_ROOT}/native/robolectric_jni_shim.cpp" '
    f'  /opt/llvm-mingw/aarch64-w64-mingw32/lib/libc++.a /opt/llvm-mingw/aarch64-w64-mingw32/lib/libunwind.a -lucrt -lkernel32 '
    f'  -o "{WSL_ROOT}/dist/robolectric_jni_shim.dll"; '
    f'else '
    f'  /opt/llvm-mingw/bin/clang++ -target aarch64-w64-windows-gnu -shared -O2 -std=gnu++20 '
    f'  -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00 -D__USE_MINGW_ANSI_STDIO=1 '
    f'  -I"$SRC_DIR/libnativehelper/include_jni" "{WSL_ROOT}/native/robolectric_jni_shim.cpp" '
    f'  -o "{WSL_ROOT}/dist/robolectric_jni_shim.dll" '
    f'  -Wl,--kill-at -static-libstdc++ -Wl,-Bstatic -lc++ -lunwind -Wl,-Bdynamic -lucrt -lkernel32; '
    f'fi'
)

res = subprocess.run(["wsl", "-d", "Ubuntu", "--", "bash", "-s"], input=wsl_cmd, capture_output=True, text=True)
if res.returncode != 0:
    print("CLANGXX STDOUT:", res.stdout)
    print("CLANGXX STDERR:", res.stderr)
    raise SystemExit(res.returncode)

shim_dll = os.path.join(DIST, "robolectric_jni_shim.dll")
print(f"   Built {shim_dll} ({os.path.getsize(shim_dll)} bytes)")

with open(shim_dll, "rb") as f:
    pe = f.read()
    pe_off = int.from_bytes(pe[0x3C:0x40], "little")
    machine = int.from_bytes(pe[pe_off + 4 : pe_off + 6], "little")
    print(f"   PE Machine: 0x{machine:04X} (expected 0xAA64)")
    assert machine == 0xAA64, f"Unexpected PE machine 0x{machine:04X}"

print("2. Compiling Java plugin classes (--release 11)...")
robo_cache = os.path.expanduser(r"~\.gradle\caches\modules-2\files-2.1\org.robolectric")
guava_cache = os.path.expanduser(r"~\.gradle\caches\modules-2\files-2.1\com.google.guava\guava")
javax_cache = os.path.expanduser(r"~\.gradle\caches\modules-2\files-2.1\javax.annotation\javax.annotation-api")

aa_m2 = sorted(glob.glob(os.path.expanduser(r"~\.m2\repository\org\robolectric\android-all-instrumented\*\android-all-instrumented-*.jar")))
aa_sdk = sorted(glob.glob(os.path.expandvars(r"%LOCALAPPDATA%\Android\Sdk\platforms\android-*\android.jar")))
aa_candidates = (aa_m2[-1:] if aa_m2 else []) + (aa_sdk[-1:] if aa_sdk else [])
assert aa_candidates, "No android-all-instrumented jar or Android SDK platform android.jar found"

cp_jars = [aa_candidates[0]]
for base in [robo_cache, guava_cache, javax_cache]:
    if os.path.isdir(base):
        for r, _, files in os.walk(base):
            for fn in files:
                if fn.endswith(".jar") and "sources" not in fn and "javadoc" not in fn and "dist-compat" not in fn:
                    cp_jars.append(os.path.join(r, fn))

classes_dir = os.path.join(BUILD, "classes")
if os.path.exists(classes_dir):
    shutil.rmtree(classes_dir)
os.makedirs(classes_dir, exist_ok=True)

java_srcs = [
    os.path.join(ROOT, "src", "main", "java", "org", "robolectric", "nativeruntime", "WindowsArm64ShimDummy.java"),
    os.path.join(ROOT, "src", "main", "java", "org", "robolectric", "nativeruntime", "WindowsArm64NativeRuntimeLoader.java"),
    os.path.join(ROOT, "src", "main", "java", "org", "robolectric", "plugins", "WindowsArm64ConscryptModeConfigurer.java"),
]

javac_cmd = [
    JAVAC,
    "--release", "11",
    "-cp", ";".join(cp_jars),
    "-d", classes_dir,
] + java_srcs

res_j = subprocess.run(javac_cmd, capture_output=True, text=True)
if res_j.returncode != 0:
    print("JAVAC STDERR:\n", res_j.stderr)
    raise SystemExit(res_j.returncode)
if res_j.stderr:
    print("JAVAC warnings:\n", res_j.stderr)

out_jar = os.path.join(DIST, "robolectric-windows-arm64.jar")
print(f"3. Packaging {out_jar}...")
with zipfile.ZipFile(out_jar, "w", compression=zipfile.ZIP_DEFLATED) as zf:
    zf.writestr(
        "META-INF/MANIFEST.MF",
        "Manifest-Version: 1.0\r\nImplementation-Title: Robolectric Windows ARM64 Native Runtime Loader\r\nImplementation-Version: 1.0.0\r\n\r\n",
    )
    svc_dir = os.path.join(ROOT, "src", "main", "resources", "META-INF", "services")
    for svc_name in sorted(os.listdir(svc_dir)):
        zf.write(os.path.join(svc_dir, svc_name), f"META-INF/services/{svc_name}")
    zf.write(shim_dll, "native/windows/aarch64/robolectric_jni_shim.dll")
    for r, _, files in os.walk(classes_dir):
        for fn in sorted(files):
            fp = os.path.join(r, fn)
            rel = os.path.relpath(fp, classes_dir).replace("\\", "/")
            zf.write(fp, rel)

print(f"SUCCESS! Built {out_jar} ({os.path.getsize(out_jar)} bytes)")
with zipfile.ZipFile(out_jar, "r") as zf:
    for info in zf.infolist():
        print(f"  {info.filename} ({info.file_size} B)")
