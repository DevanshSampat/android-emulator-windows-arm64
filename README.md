# Android Emulator for Windows ARM64

Runs Android Virtual Devices natively on Windows 11 ARM64 PCs (Snapdragon X and similar), using
QEMU with Windows Hypervisor Platform (WHPX) and Android's gfxstream renderer. It replaces the
stock emulator inside Android Studio, so AVDs are created and started the normal way.

**To just use it**, install the bundled Android Studio from
[android-studio-arm64-releases](https://github.com/DevanshSampat/android-studio-arm64-releases/releases/latest).
This repository holds the source.

## Status

Stock ARM64 system images boot with no per-image patching. The bridge adapts them at boot.

| Form factor | Tested on |
|---|---|
| Phone | Android 8.0, 8.1, 9, 10, 11, 12, 13, 14, 16 and 17 (Pixel 2, 7, 8a, 9a, 10 Pro) |
| TV | Android 12 and 14 (720p, 4K) |
| Wear OS | Android 17 |

Working: display, touch, networking, adb, location, video playback, Google sign-in, Extended
Controls, and guest vsync that follows the host monitor's refresh rate.

### Known limitations

- Google publishes no ARM64 TV images for API 28 to 30 or API 35, so those cannot run.
- There is no audio device yet.
- Android 8 to 11: sensors and fingerprint are off. On Android 8.1, startup waits 30 s on
  NetworkPolicy (the kernel has no `xt_qtaguid`, and 8.1 then never signals its init). On
  Android 9 and 10, shared storage (`/sdcard`) is one directory open to every app, because the
  kernel has no sdcardfs. The Android 8 to 10 images ship Google Play services from 2020, too
  old for current Google sign-in; Google publishes no ARM64 Play Store image for Android 8.
- A device switched to a different system image needs its data wiped first.
- Video uses software decoders in the guest, so high resolutions depend on the host CPU.
- The 4K TV AVD renders at about 14 fps.
- Scrolling on a phone AVD shows about 116 to 118 distinct frames per second on a 120 Hz monitor
  (Pixel 10 Pro, Settings). Each frame still waits for the host GPU to finish, because the guest
  has no native fence sync.
- An intermittent freeze was seen on Android 13 and could not be reproduced on demand: a reply to
  the graphics allocator goes missing and the display stops. See `docs/ARCHITECTURE.md`.
- Tested across Snapdragon X, X Plus and X Elite PCs.

## How it works

```
Android Studio
   | gRPC (display, input, Extended Controls)
Bridge (WhpxEmulatorBridge)  --starts-->  QEMU + WHPX  --runs-->  Stock Android image
   |                                                                  |
   | shared frame file                                                | GL commands
Renderer (GfxstreamPipeServer + gfxstream) <---- TCP through slirp --- gfx_forwarder
```

| Folder | Contents |
|---|---|
| `bridge/` | `emulator.exe` launcher, gRPC emulator service, QEMU launch, Extended Controls |
| `renderer/` | Hosts gfxstream, relays guest GL traffic, captures frames. `renderer/arm64/` builds the native ARM64 gfxstream and ANGLE it runs on |
| `guest/` | `whpx_init` (first-stage init), GL forwarder, address-space stubs, agents, boot scripts |
| `image-tools/` | Builds the per-image ramdisk and patches stock vendor binaries at first boot |
| `robolectric/` | Native Windows ARM64 Robolectric runtime loader, JNI compatibility shim and Gradle init script |
| `installer/` | Assembles the distributable emulator and the NSIS installer |
| `docs/` | Architecture |

Stock images expect goldfish devices that do not exist here. At first boot, `gfx_autopatch.py`
retargets those paths in the image's vendor binaries, and the result is cached per image.

## Building

Requires Windows 11 ARM64, Android Studio, the .NET Framework 4 compiler, and WSL with
`gcc-aarch64-linux-gnu` and `nsis`.

```bat
:: bridge\ and renderer\ (javac from Android Studio's JBR; classpath is Studio's gRPC and proto jars).
:: lib64-arm64 (gfxstream and ANGLE for ARM64): see renderer\arm64\README.md.
:: The native renderer needs Roslyn (Visual Studio's csc) for ARM64; the x64 fallback builds with either.
csc -platform:arm64 -optimize+ -unsafe -noconfig -nostdlib -r:mscorlib.dll -r:System.dll -r:System.Core.dll -out:GfxstreamPipeServer.exe GfxstreamPipeServer.cs
csc -platform:x64 -optimize+ -unsafe -out:GfxstreamPipeServer.x64.exe GfxstreamPipeServer.cs
csc -optimize+ -out:WhpxLauncher.exe WhpxLauncher.cs
javac -nowarn -cp <studio jars> WhpxExtendedControls.java WhpxEmulatorBridge.java WhpxDragSmoother.java
```

```sh
# guest/
wsl -d Ubuntu -- bash build_whpx_init.sh
# guest/kernel/: kernel_whpx_stimer and modules_whpx_6_1_stimer (Google's android14-6.1 plus
# whpx_stimer.c; fetches the kernel source on first run, about 5 minutes on 12 cores)
wsl -d Ubuntu -- bash build_kernel.sh /mnt/c/Users/<you>/AppData/Local/Android/Sdk/emulator/whpx_bridge
# installer/: QEMU (MSYS2 clangarm64 build, currently 11.1.3) with exactly the DLLs it loads
wsl -d Ubuntu -- python3 fetch_qemu.py ~/qemu-work <output dir>
```

`whpx_bridge` lives in `<sdk>\emulator`, and `WhpxLauncher.exe` is copied to
`<sdk>\emulator\emulator.exe`. Everything is resolved relative to that folder.

### Android Studio

The installer's Android Studio is Google's Windows release with every part that loads into the
IDE process replaced by an ARM64 build: the JetBrains Runtime, the launcher and its helpers, and
the JNA, Skiko, pty4j and SQLite libraries from IntelliJ IDEA for Windows ARM64 on the same
platform build, plus ARM64 Layoutlib from
[layoutlib-windows-arm64](https://github.com/DevanshSampat/layoutlib-windows-arm64) and a native
ARM64 Robolectric runtime (`robolectric/`) that reuses Layoutlib's `libandroid_runtime.dll` for
unit tests, ARM64 FFmpeg and JavaCPP libraries for device mirroring (`ffmpeg/`), and ARM64
builds of small x64-only JNI libraries and helpers, such as the emulator frame converter, the WebP
codec, the hardware video decoder for device mirroring and the standalone Profiler launcher
(`studio-natives/`).
The tools Studio starts for C/C++ are ARM64 too: clangd and LLDB (its debugger frontend, `liblldb`
and Python) come from CLion for Windows ARM64 on the same platform build, since Studio's C/C++
support and native debugger are CLion's. So are the Profiler's trace processor and trace converter,
built from Perfetto the way Studio's own build does (`perfetto/`). The Gemini plugin's
`llama-server`, which runs local models, is llama.cpp's own Windows ARM64 release of the version
Google ships.
Google's Java code is used unchanged. Compose tool windows, such as the Gemini agent
panel, are set to present through Skiko's own Direct3D 12 swapchain instead of copying each frame
into Swing, so they run at the display's refresh rate; this takes a launch option and a one-string
change in Jewel, which otherwise turns the copy path back on.

First build the native libraries, on Linux or in WSL (see `ffmpeg/README.md` and
`studio-natives/README.md`):

```bash
ffmpeg/build.sh <google-studio> <idea-arm64>
studio-natives/build.sh <idea-arm64>
```

and the Perfetto tools, on Windows ARM64 (see `perfetto/README.md`):

```bat
python perfetto\build.py --bazel <bazel-9.3.0-windows-arm64.exe> --llvm <clang+llvm-aarch64-pc-windows-msvc>
```

Then assemble Studio:

```bat
python installer\assemble_studio.py <google-studio> <idea-arm64> <layoutlib-dlls> <out> --clion <clion-arm64> --llamacpp <llama-b9660-bin-win-cpu-arm64.zip>
python installer\skinconv.py <out>\plugins\android\resources\device-art-resources
```

`<clion-arm64>` is CLion for Windows ARM64 extracted (`product-info.json`, `bin\clang\win\aarch64` and
`bin\lldb\win\aarch64` are enough). `--llamacpp` is the Windows ARM64 CPU asset of the
[llama.cpp release](https://github.com/ggml-org/llama.cpp/releases/tag/b9660) that Studio's Gemini
plugin ships for x64. The script stops if Studio, IntelliJ and CLion are on different platform
builds, if llama.cpp is not the commit Studio ships, if the Java runtimes differ, and if any x64
DLL that is not on its list of known-unavailable libraries would load into the IDE.

These are **not in this repository** and ship in the installer: QEMU for Windows ARM64, the native
gfxstream and ANGLE libraries (built from source as in `renderer/arm64`), the Android Emulator's
x64 gfxstream for the fallback renderer, prebuilt kernels and kernel modules, a Python runtime with
`lz4` and `capstone`, and the patched guest libraries.

## Licences

The code here is under the Apache License 2.0. The installer also carries third-party software
under its own terms, including QEMU (GPL v2, licence files alongside the binaries, source at
[qemu.org](https://www.qemu.org/download/)), Android components (Apache 2.0), and the native
graphics libraries: gfxstream (Apache 2.0), ANGLE (BSD 3-Clause) and the Vulkan loader
(Apache 2.0), with the components built into them listed in `renderer/arm64/NOTICE.txt`, which
also ships in `emulator\lib64-arm64`.

This project is not affiliated with or endorsed by Google.
