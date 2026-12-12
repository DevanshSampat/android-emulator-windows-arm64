"""Assemble Android Studio for Windows ARM64 from Google's release and JetBrains' ARM64 natives.

usage: assemble_studio.py <studio> <idea> <layoutlib_dir> <out> --clion DIR --llamacpp ZIP [--label TEXT] [--jbr DIR]

  <studio>         Google's Android Studio for Windows, extracted (the folder holding product-info.json)
  <idea>           IntelliJ IDEA for Windows ARM64 on the same platform build, extracted
  <layoutlib_dir>  folder with ARM64 layoutlib_jni.dll and libandroid_runtime.dll
  <out>            output folder, replaced
  --clion DIR      CLion for Windows ARM64 on the same platform build, extracted: its clangd and LLDB
                   replace Studio's x64 ones
  --llamacpp ZIP   llama.cpp's official llama-<build>-bin-win-cpu-arm64.zip for the same commit as the
                   Gemini plugin's x64 llama-server (b9660 for Rabbit 3)
  --jbr DIR        an ARM64 JetBrains Runtime to use instead of IntelliJ's, for when Studio ships a
                   newer runtime than the matching IntelliJ (JetBrains publishes each JBR build for
                   windows-aarch64); it must be the same version as Studio's

Google's Java code is used unchanged: it is the same on every platform. Only the parts that load
into the IDE's own process have to be ARM64: the Java runtime, the launcher and its helpers, and the
JNI libraries. Each one is taken from IntelliJ only after checking that IntelliJ is on the same
platform build, so the native and Java halves match. clangd and LLDB come from CLion, which runs the
same C++ and debugger code as Studio; the Profiler's trace processor and traceconv are built from
Perfetto (../perfetto); the Gemini plugin's llama-server is llama.cpp's own ARM64 release. simpleperf,
which Studio starts as a separate process, stays x64 and runs under emulation.
"""
import argparse
import ctypes
import json
import os
import re
import shutil
import struct
import sys
import zipfile
from ctypes import wintypes

ap = argparse.ArgumentParser()
ap.add_argument('studio')
ap.add_argument('idea')
ap.add_argument('layoutlib')
ap.add_argument('out')
ap.add_argument('--label', default='Unofficial Windows ARM64 build')
ap.add_argument('--jbr', help="ARM64 JetBrains Runtime folder (holding release) to use instead of IntelliJ's")
ap.add_argument('--clion', required=True, help='CLion for Windows ARM64 on the same platform build, extracted '
                '(at least product-info.json, bin/clang/win/aarch64 and bin/lldb/win/aarch64)')
ap.add_argument('--llamacpp', required=True, help="llama.cpp's llama-<build>-bin-win-cpu-arm64.zip for the "
                "release Studio's Gemini plugin ships")
a = ap.parse_args()


def info(root):
    with open(os.path.join(root, 'product-info.json'), encoding='utf8') as f:
        return json.load(f)


def machine(p):
    with open(p, 'rb') as f:
        d = f.read(1024)
        if d[:2] != b'MZ':
            return None
        f.seek(struct.unpack_from('<I', d, 0x3c)[0] + 4)
        return struct.unpack('<H', f.read(2))[0]


ARM64 = 0xAA64

# 1. Same platform build, or the natives would not match the Java code calling them.
s_info, i_info = info(a.studio), info(a.idea)
platform = s_info['buildNumber'].split('.')[:3]
if i_info['buildNumber'].split('.')[:3] != platform:
    sys.exit('platform mismatch: Studio %s, IntelliJ %s' % (s_info['buildNumber'], i_info['buildNumber']))
# CLion supplies clangd and LLDB. JetBrains publishes CLion builds of the same branch and platform build
# (262.10968) but not of every bug-fix build, so only the first two parts have to match.
c_info = info(a.clion)
if c_info['buildNumber'].split('.')[:2] != platform[:2]:
    sys.exit('platform mismatch: Studio %s, CLion %s' % (s_info['buildNumber'], c_info['buildNumber']))


def release(jbr):
    r = {}
    for line in open(os.path.join(jbr, 'release'), encoding='utf8'):
        if '=' in line:
            k, v = line.split('=', 1)
            r[k] = v.strip().strip('"')
    return r


JBR = a.jbr or os.path.join(a.idea, 'jbr')
s_jbr, a_jbr = release(os.path.join(a.studio, 'jbr')), release(JBR)
if s_jbr['JAVA_VERSION'] != a_jbr['JAVA_VERSION']:
    sys.exit("runtime mismatch: %s vs %s (pass --jbr with an ARM64 JBR of Studio's version)"
             % (s_jbr['JAVA_VERSION'], a_jbr['JAVA_VERSION']))
if a_jbr.get('OS_ARCH') != 'aarch64':
    sys.exit('runtime is not ARM64: ' + JBR)
print('Studio', s_info['version'], '| IntelliJ', i_info['buildNumber'], '| runtime', a_jbr['JAVA_VERSION'],
      a_jbr.get('JAVA_RUNTIME_VERSION', ''), '(--jbr)' if a.jbr else '(IntelliJ)')

# 2. Start from Google's tree.
if os.path.exists(a.out):
    shutil.rmtree(a.out)
shutil.copytree(a.studio, a.out)
S, I, O = a.studio, a.idea, a.out


def put(src, dst, need_arm64=True):
    if need_arm64 and machine(src) not in (ARM64, None):
        sys.exit('not ARM64: ' + src)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copy2(src, dst)


# 3. Java runtime.
shutil.rmtree(os.path.join(O, 'jbr'))
shutil.copytree(JBR, os.path.join(O, 'jbr'))

# 4. Launcher helpers.
for f in ('WinProcessListHelper.exe', 'WinShellIntegrationBridge.dll', 'elevator.exe', 'fsnotifier.exe',
          'launcher.exe', 'restarter.exe'):
    put(os.path.join(I, 'bin', f), os.path.join(O, 'bin', f))

# 5. JNI libraries loaded into the IDE. Studio's launch configuration points JNA at lib/jna/amd64,
# so the ARM64 library goes there as well as under aarch64.
put(os.path.join(I, 'lib', 'jna', 'aarch64', 'jnidispatch.dll'), os.path.join(O, 'lib', 'jna', 'amd64', 'jnidispatch.dll'))
put(os.path.join(I, 'lib', 'jna', 'aarch64', 'jnidispatch.dll'), os.path.join(O, 'lib', 'jna', 'aarch64', 'jnidispatch.dll'))
put(os.path.join(I, 'lib', 'native', 'win-aarch64', 'sqliteij.dll'), os.path.join(O, 'lib', 'native', 'win-aarch64', 'sqliteij.dll'))
for f in os.listdir(os.path.join(I, 'lib', 'pty4j', 'win', 'aarch64')):
    put(os.path.join(I, 'lib', 'pty4j', 'win', 'aarch64', f), os.path.join(O, 'lib', 'pty4j', 'win', 'aarch64', f))
for f in os.listdir(os.path.join(I, 'lib', 'skiko-awt-runtime-all')):
    if 'arm64' in f:
        put(os.path.join(I, 'lib', 'skiko-awt-runtime-all', f), os.path.join(O, 'lib', 'skiko-awt-runtime-all', f))
lib64 = os.path.join(O, 'plugins', 'design-tools', 'resources', 'layoutlib', 'data', 'win', 'lib64')
for f in ('layoutlib_jni.dll', 'libandroid_runtime.dll'):
    put(os.path.join(a.layoutlib, f), os.path.join(lib64, f))

# 5b. Native ARM64 Robolectric plugin & Gradle init script (in-repo ../robolectric or sibling repo).
here = os.path.dirname(os.path.abspath(__file__))
for robo_repo in (os.path.normpath(os.path.join(here, '..', 'robolectric')),
                  os.path.normpath(os.path.join(here, '..', '..', 'robolectric-windows-arm64'))):
    if os.path.isfile(os.path.join(robo_repo, 'dist', 'robolectric-windows-arm64.jar')):
        put(os.path.join(robo_repo, 'dist', 'robolectric-windows-arm64.jar'),
            os.path.join(O, 'plugins', 'robolectric-arm64', 'robolectric-windows-arm64.jar'), need_arm64=False)
        put(os.path.join(robo_repo, 'gradle', 'android-studio-arm64-robolectric.init.gradle'),
            os.path.join(O, 'plugins', 'robolectric-arm64', 'android-studio-arm64-robolectric.init.gradle'), need_arm64=False)
        break

# 5c. Device mirroring decodes the device's screen and audio with bytedeco's FFmpeg, whose jars
# carry natives for windows-x86_64 only; on ARM64 JavaCPP finds nothing and the Running Devices
# panel fails with "Failed to initialize the device agent". Add the ARM64 FFmpeg and JNI libraries
# and JavaCPP's windows-arm64 properties, built by ../ffmpeg/build.sh, to the same jars under
# windows-arm64 folders, so the plugin's classpath does not change.
ffdist = os.path.normpath(os.path.join(here, '..', 'ffmpeg', 'dist'))
if not os.path.isdir(ffdist):
    sys.exit('missing ' + ffdist + ': run ffmpeg/build.sh <studio> <idea> first (device mirroring needs it)')
add = {}
for d, _, fs in os.walk(ffdist):
    for f in fs:
        p = os.path.join(d, f)
        if f.lower().endswith('.dll') and machine(p) != ARM64:
            sys.exit('not ARM64: ' + p)
        add[os.path.relpath(p, ffdist).replace(os.sep, '/')] = p
alib = os.path.join(O, 'plugins', 'android', 'lib')
for prefix, pattern in (('org/bytedeco/ffmpeg/', 'ffmpeg-'), ('org/bytedeco/javacpp/', 'javacpp-')):
    found = [f for f in os.listdir(alib) if f.startswith(pattern) and f.endswith('-windows-x86_64.jar')]
    if len(found) != 1:
        sys.exit('expected one ' + pattern + '*-windows-x86_64.jar in ' + alib + ', found ' + str(found))
    jar = os.path.join(alib, found[0])
    mine = {k: v for k, v in add.items() if k.startswith(prefix)}
    if not mine:
        sys.exit('nothing in ' + ffdist + ' for ' + found[0])
    src = zipfile.ZipFile(jar)
    tmp = jar + '.tmp'
    with zipfile.ZipFile(tmp, 'w') as dst:
        for zi in src.infolist():
            if zi.filename in mine or '/windows-arm64/' in zi.filename:
                continue
            dst.writestr(zi, src.read(zi.filename), compress_type=zi.compress_type)
        for arc in sorted(mine):
            dst.write(mine[arc], arc, compress_type=zipfile.ZIP_DEFLATED)
    src.close()
    os.replace(tmp, jar)
    print('device mirroring:', found[0], '+', len(mine), 'windows-arm64 entries')

# 5d. ARM64 builds of small x64-only JNI libraries, from ../studio-natives/build.sh. Its dist folder
# is laid out like Studio's; each file must replace one Google ships.
snd = os.path.normpath(os.path.join(here, '..', 'studio-natives', 'dist'))
if not os.path.isdir(snd):
    sys.exit('missing ' + snd + ': run studio-natives/build.sh <idea> first')
for d, _, fs in os.walk(snd):
    for f in fs:
        rel = os.path.relpath(os.path.join(d, f), snd)
        if not os.path.isfile(os.path.join(O, rel)):
            sys.exit('studio-natives: ' + rel + ' is not in Studio; nothing to replace')
        put(os.path.join(d, f), os.path.join(O, rel))
        print('studio-natives:', rel.replace(os.sep, '/'))

# 5e. ARM64 builds of the Profiler's Perfetto tools (trace_processor_daemon, traceconv), from
# ../perfetto/build.py. Like studio-natives, each file must replace one Google ships.
pd = os.path.normpath(os.path.join(here, '..', 'perfetto', 'dist'))
if not os.path.isdir(pd):
    sys.exit('missing ' + pd + ': run perfetto/build.py first')
for d, _, fs in os.walk(pd):
    for f in fs:
        rel = os.path.relpath(os.path.join(d, f), pd)
        if not os.path.isfile(os.path.join(O, rel)):
            sys.exit('perfetto: ' + rel + ' is not in Studio; nothing to replace')
        put(os.path.join(d, f), os.path.join(O, rel))
        print('perfetto:', rel.replace(os.sep, '/'))

# 6. Launchers: IntelliJ's ARM64 launchers with Studio's icons and version resources. Studio ships
# the same launcher twice, as studio64.exe and studio.exe, like IntelliJ's idea64.exe and idea.exe.
RT_ICON, RT_GROUP_ICON, RT_VERSION = 3, 14, 16
k32 = ctypes.WinDLL('kernel32', use_last_error=True)
k32.LoadLibraryExW.restype = wintypes.HMODULE
k32.LoadLibraryExW.argtypes = [wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
k32.FindResourceExW.restype = wintypes.HRSRC
k32.FindResourceExW.argtypes = [wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p, wintypes.WORD]
k32.LoadResource.restype = wintypes.HGLOBAL
k32.LoadResource.argtypes = [wintypes.HMODULE, wintypes.HRSRC]
k32.LockResource.restype = ctypes.c_void_p
k32.LockResource.argtypes = [wintypes.HGLOBAL]
k32.SizeofResource.restype = wintypes.DWORD
k32.SizeofResource.argtypes = [wintypes.HMODULE, wintypes.HRSRC]
k32.BeginUpdateResourceW.restype = wintypes.HANDLE
k32.BeginUpdateResourceW.argtypes = [wintypes.LPCWSTR, wintypes.BOOL]
k32.UpdateResourceW.restype = wintypes.BOOL
k32.UpdateResourceW.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, wintypes.WORD, ctypes.c_void_p, wintypes.DWORD]
k32.EndUpdateResourceW.restype = wintypes.BOOL
k32.EndUpdateResourceW.argtypes = [wintypes.HANDLE, wintypes.BOOL]
k32.FreeLibrary.argtypes = [wintypes.HMODULE]
EnumNameProc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p)
EnumLangProc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p, wintypes.WORD, ctypes.c_void_p)
k32.EnumResourceNamesW.argtypes = [wintypes.HMODULE, ctypes.c_void_p, EnumNameProc, ctypes.c_void_p]
k32.EnumResourceLanguagesW.argtypes = [wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p, EnumLangProc, ctypes.c_void_p]


def resources(path, types):
    """[(type, name id, language, bytes)] for integer-named resources of the given types."""
    h = k32.LoadLibraryExW(path, None, 0x2 | 0x20)  # as data file and image resource
    if not h:
        sys.exit('cannot read resources of %s (%d)' % (path, ctypes.get_last_error()))
    out = []
    for t in types:
        names = []
        k32.EnumResourceNamesW(h, t, EnumNameProc(lambda m, ty, n, p: names.append(n) or True), None)
        for n in names:
            if n is None or n >> 16:
                continue  # string names are not used by these resource types here
            langs = []
            k32.EnumResourceLanguagesW(h, t, n, EnumLangProc(lambda m, ty, nn, lang, p: langs.append(lang) or True), None)
            for lang in langs:
                r = k32.FindResourceExW(h, t, n, lang)
                size = k32.SizeofResource(h, r)
                out.append((t, n, lang, ctypes.string_at(k32.LockResource(k32.LoadResource(h, r)), size)))
    k32.FreeLibrary(h)
    return out


for target, source in (('studio64.exe', 'idea64.exe'), ('studio.exe', 'idea.exe')):
    exe = os.path.join(O, 'bin', target)
    shutil.copy2(os.path.join(I, 'bin', source), exe)
    old = resources(exe, (RT_ICON, RT_GROUP_ICON, RT_VERSION))
    new = resources(os.path.join(S, 'bin', target), (RT_ICON, RT_GROUP_ICON, RT_VERSION))
    hu = k32.BeginUpdateResourceW(exe, False)
    for t, n, lang, _ in old:
        k32.UpdateResourceW(hu, t, n, lang, None, 0)
    for t, n, lang, data in new:
        buf = ctypes.create_string_buffer(data, len(data))
        if not k32.UpdateResourceW(hu, t, n, lang, buf, len(data)):
            sys.exit('UpdateResource failed (%d)' % ctypes.get_last_error())
    if not k32.EndUpdateResourceW(hu, False):
        sys.exit('EndUpdateResource failed (%d)' % ctypes.get_last_error())
    if machine(exe) != ARM64:
        sys.exit(target + ' is not ARM64 after patching')
    print('launcher %s: %d resources replaced by %d from Studio' % (target, len(old), len(new)))

# 6b. bin/profiler.exe, the standalone Profiler launcher, comes from studio-natives (step 5d) and gets
# the icons and manifest of Google's.
RT_MANIFEST = 24
exe = os.path.join(O, 'bin', 'profiler.exe')
if machine(exe) != ARM64:
    sys.exit('bin/profiler.exe is not ARM64: studio-natives/dist is missing it')
hu = k32.BeginUpdateResourceW(exe, False)
new = resources(os.path.join(S, 'bin', 'profiler.exe'), (RT_ICON, RT_GROUP_ICON, RT_MANIFEST))
for t, n, lang, data in new:
    buf = ctypes.create_string_buffer(data, len(data))
    if not k32.UpdateResourceW(hu, t, n, lang, buf, len(data)):
        sys.exit('UpdateResource failed (%d)' % ctypes.get_last_error())
if not k32.EndUpdateResourceW(hu, False):
    sys.exit('EndUpdateResource failed (%d)' % ctypes.get_last_error())
print('launcher profiler.exe: %d resources from Studio' % len(new))

# 6c. clangd from CLion. Studio's C/C++ support (CIDR) looks for clangd in
# plugins/cidr-clangd/bin/clang/win/<arch>/bin, so on ARM64 it needs an aarch64 folder; Google ships
# only x64, and without it there is no clangd at all. CLion's is the same JetBrains clangd fork, built
# for ARM64; its clangd.exe loads clazyPlugin.dll from beside it.
C = a.clion
for f in ('clangd.exe', 'clazyPlugin.dll'):
    put(os.path.join(C, 'bin', 'clang', 'win', 'aarch64', 'bin', f),
        os.path.join(O, 'plugins', 'cidr-clangd', 'bin', 'clang', 'win', 'aarch64', 'bin', f))
print('clangd: CLion', c_info['buildNumber'], 'aarch64')

# 6d. LLDB from CLion. Studio's native debugger runs lldb/bin/LLDBFrontend.exe, JetBrains' frontend, which
# Google links against its own x64 liblldb and Python 3.13. CLion ships the same frontend for ARM64 with
# JetBrains' liblldb (which has the remote-android platform) and an embedded Python 3.10 that finds
# its standard library and the lldb module through python310._pth, so PYTHONHOME does not matter.
# The device-side lldb-server builds (android/), Studio's scripts (shared/) and c++filt (no DLLs) stay;
# llvm-symbolizer, used by the Profiler, becomes CLion's ARM64 one. lldb-dap and minidump_stackwalk,
# which nothing in Studio runs, go: as x64 programs they could not use the ARM64 runtime DLLs beside them.
L = os.path.join(O, 'plugins', 'android-ndk', 'resources', 'lldb')
KEEP = {'x86_64-linux-android-c++filt.exe'}
for f in os.listdir(os.path.join(L, 'bin')):
    if f not in KEEP:
        os.remove(os.path.join(L, 'bin', f))
for d in ('dlls', 'lib'):
    shutil.rmtree(os.path.join(L, d))
CL = os.path.join(C, 'bin', 'lldb', 'win', 'aarch64')
for d, _, fs in os.walk(CL):
    for f in fs:
        if f.lower() == 'vcruntime140_1.dll':
            continue  # an x64 DLL in CLion's ARM64 folder; ARM64 programs never import it
        put(os.path.join(d, f), os.path.join(L, os.path.relpath(os.path.join(d, f), CL)))
put(os.path.join(C, 'bin', 'clang', 'win', 'aarch64', 'bin', 'llvm-symbolizer.exe'), os.path.join(L, 'bin', 'llvm-symbolizer.exe'))
for f in os.listdir(os.path.join(L, 'bin')):
    if f.lower().endswith(('.exe', '.dll', '.pyd')) and f not in KEEP and machine(os.path.join(L, 'bin', f)) != ARM64:
        sys.exit('lldb/bin/' + f + ' is not ARM64')
print('LLDB: CLion', c_info['buildNumber'], 'aarch64 (LLDBFrontend, liblldb, Python 3.10)')

# 6e. llama.cpp for the Gemini plugin's local models. Studio runs resources/llamacpp/llama-server.exe
# as its own process, from llama.cpp's official Windows x64 Vulkan release. llama.cpp publishes the same
# release for ARM64 as win-cpu-arm64; it has to be the same commit, which both builds embed in
# llama-common.dll. Google's x64 Vulkan backend and its x64 CPU variants are replaced by the ARM64
# CPU backend: on Snapdragon X the x64 Vulkan build fails to load Gemma 4, and llama.cpp's ARM64
# OpenCL (Adreno) build cannot hold Studio's 128K context and is slower than the CPU backend.
LC = os.path.join(O, 'plugins', 'gemini', 'resources', 'llamacpp')
LLAMA = ('llama-server.exe', 'llama-server-impl.dll', 'llama-common.dll', 'llama.dll', 'mtmd.dll',
         'ggml.dll', 'ggml-base.dll', 'ggml-cpu.dll', 'ggml-rpc.dll', 'libomp140.aarch64.dll')


def llama_commit(data):
    found = set(re.findall(rb'\x00([0-9a-f]{9})\x00', data))
    if len(found) != 1:
        sys.exit('cannot find the llama.cpp commit in llama-common.dll')
    return found.pop().decode()


with open(os.path.join(LC, 'llama-common.dll'), 'rb') as f:
    want = llama_commit(f.read())
with zipfile.ZipFile(a.llamacpp) as z:
    got = llama_commit(z.read('llama-common.dll'))
    if got != want:
        sys.exit(f'--llamacpp is llama.cpp {got}; Studio ships {want}')
    for f in os.listdir(LC):
        if f != 'LICENSE':
            os.remove(os.path.join(LC, f))
    for f in LLAMA:
        with open(os.path.join(LC, f), 'wb') as out:
            out.write(z.read(f))
        if machine(os.path.join(LC, f)) != ARM64:
            sys.exit('llamacpp/' + f + ' is not ARM64')
print('llama.cpp:', want, 'win-cpu-arm64')

# 7. About screen label, so the build is not mistaken for Google's.
jar = os.path.join(O, 'lib', 'resources.jar')
entry = 'idea/AndroidStudioApplicationInfo.xml'
src = zipfile.ZipFile(os.path.join(S, 'lib', 'resources.jar'))
xml = src.read(entry).decode('utf8')
start = xml.index('full="') + len('full="')
end = xml.index('"', start)
if a.label not in xml[start:end]:
    xml = xml[:start] + xml[start:end] + ' (' + a.label + ')' + xml[end:]
tmp = jar + '.tmp'
with zipfile.ZipFile(tmp, 'w') as dst:
    for zi in src.infolist():
        data = xml.encode('utf8') if zi.filename == entry else src.read(zi.filename)
        dst.writestr(zi, data, compress_type=zi.compress_type)
src.close()
os.replace(tmp, jar)
print('About label:', xml[start - 6:xml.index('"', start) + 1])

# 7b. Studio's "Emulator Preview (qemu-next)" (Rabbit 3 and later, on in preview channels) launches
# API 37+ phones from the SDK package emulators;latest, which is Google's x64 engine, instead of
# the emulator package this distribution installs. Turn it off. Studio reads flag overrides from
# system properties named by flag id; product-info.json is used on every launch, unlike the
# .vmoptions file, which a user's own copy replaces.
FLAGS_OFF = ('device.manager.emulator.preview.enabled', 'device.manager.emulator.preview.required')
pinfo = os.path.join(O, 'product-info.json')
with open(pinfo, encoding='utf8') as f:
    pdata = json.load(f)
for launch in pdata.get('launch', []):
    if launch.get('os') == 'Windows':
        launch['arch'] = 'aarch64'  # as in IntelliJ for Windows ARM64; Toolbox and the updater read it
    args = launch.setdefault('additionalJvmArguments', [])
    for flag in FLAGS_OFF:
        args[:] = [x for x in args if not x.startswith('-D' + flag + '=')] + ['-D' + flag + '=false']
with open(pinfo, 'w', encoding='utf8') as f:
    json.dump(pdata, f, indent=2)
print('flags off:', ', '.join(FLAGS_OFF))

# 7c. Compose tool windows (the Gemini agent panel and other Jewel panels) draw into Swing by
# default: skiko renders each frame on the GPU, copies it back to system memory and Swing paints it
# with GDI. On Windows ARM64 that copy holds them near 60 fps with uneven pacing. Turned off, skiko
# presents through its own Direct3D 12 swapchain, synced to the display's refresh rate (120 Hz on
# most Snapdragon X laptops). Studio turns the copy path on in three places, and all three must
# change: product-info.json and studio.bat pass it on the command line, and Jewel sets it again at
# runtime (enableNewSwingCompositing, called before the Gemini panel is created). Jewel's call is
# pointed at an unused property name of the same length, so the class file layout is unchanged.
SWING_PROP = 'compose.swing.render.on.graphics'
with open(pinfo, encoding='utf8') as f:
    pdata = json.load(f)
for launch in pdata.get('launch', []):
    args = launch.setdefault('additionalJvmArguments', [])
    args[:] = [x for x in args if not x.startswith('-D' + SWING_PROP + '=')] + ['-D' + SWING_PROP + '=false']
with open(pinfo, 'w', encoding='utf8') as f:
    json.dump(pdata, f, indent=2)
bat = os.path.join(O, 'bin', 'studio.bat')
with open(bat, 'rb') as f:
    text = f.read()
text = text.replace(('-D' + SWING_PROP + '=true').encode(), ('-D' + SWING_PROP + '=false').encode())
if ('-D' + SWING_PROP + '=').encode() in text.replace(('-D' + SWING_PROP + '=false').encode(), b''):
    sys.exit('studio.bat sets ' + SWING_PROP + ' to a value this script does not expect')
with open(bat, 'wb') as f:
    f.write(text)
jar = os.path.join(O, 'lib', 'intellij.platform.jewel.foundation.jar')
entry = 'org/jetbrains/jewel/foundation/CompatibilityKt.class'
src = zipfile.ZipFile(jar)
cls = src.read(entry)
unused = (SWING_PROP[:-1] + 'z').encode()
if cls.count(SWING_PROP.encode()) == 1:
    cls = cls.replace(SWING_PROP.encode(), unused)
    tmp = jar + '.tmp'
    with zipfile.ZipFile(tmp, 'w') as dst:
        for zi in src.infolist():
            dst.writestr(zi, cls if zi.filename == entry else src.read(zi.filename), compress_type=zi.compress_type)
    src.close()
    os.replace(tmp, jar)
elif cls.count(unused) == 1:
    src.close()  # already done
else:
    sys.exit('Jewel no longer sets ' + SWING_PROP + ' in ' + entry + ' as expected; check this step')
print('Compose panels: native swapchain (' + SWING_PROP + '=false)')

# 8. Nothing that loads into the IDE process may be x64 unless listed here as unavailable.
UNAVAILABLE = {
    # Used by simpleperf's Python scripts through ctypes, never by Studio, which runs simpleperf.exe.
    'plugins/android/resources/simpleperf/windows-x86_64/libsimpleperf_report.dll',
}
problems = []
for d, _, fs in os.walk(O):
    rel = os.path.relpath(d, O).replace(os.sep, '/')
    for f in fs:
        p = os.path.join(d, f)
        r = (rel + '/' + f).lstrip('./')
        if not f.lower().endswith('.dll') or machine(p) in (ARM64, None):
            continue
        if r.startswith(('jbr/', 'lib/jna/amd64', 'lib/native/win-x86_64', 'lib/pty4j/win/x86-64', 'lib/skiko-awt-runtime-all/skiko-windows-x64')):
            continue  # unused on ARM64: the ARM64 copy sits beside it
        if r.startswith(('plugins/android-ndk/resources/lldb/',
                         'plugins/android/resources/simpleperf/windows-x86_64/libwinpthread')):
            continue  # loaded by x64 helper processes, not by the IDE
        if r in UNAVAILABLE:
            continue
        problems.append(r)
if problems:
    sys.exit('x64 DLLs that would load into the IDE:\n  ' + '\n  '.join(problems))
print('done:', O)
