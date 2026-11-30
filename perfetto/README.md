# ARM64 Perfetto tools for Android Studio

Studio's Profiler loads and queries traces through three programs built on Perfetto's trace processor,
which Google ships for Windows x64 only:

| Program | Studio path | Used for |
|---|---|---|
| `trace_processor_daemon.exe` | `plugins/android/resources/trace_processor_daemon` | A gRPC server around the trace processor: the Profiler sends it CPU, memory, frame and heap-dump traces and queries them (`com.android.tools.profiler.perfetto.proto.TraceProcessorService`) |
| `trace-processor.exe` | `plugins/android/resources/trace_processor_server` | The "sherlock" trace processor, a token-authenticated gRPC server that runs SQL over a loaded trace for Studio's newer Profiler analysis (`com.google.gapid.proto.service.Gapid`) |
| `traceconv.exe` | `plugins/android/resources/traceconv` | Perfetto's trace converter; Studio runs `traceconv bundle` to symbolize and deobfuscate traces |

Without ARM64 builds they run under Windows' x64 emulation, which makes loading and querying large
traces slower.

This folder builds all three the way Studio's own build does: with Bazel, from Perfetto 59.1 with
Google's six patches (`patches/`), gRPC 1.83.0, protobuf 35.1 and Abseil 20260817.0, compiled with
clang-cl as C++17 with a static C runtime. Three patches of ours fix Windows ARM64 problems (see
`patches/README.md`).

`trace_processor_daemon/` and `sherlock_trace_processor/` are Google's sources, unchanged apart from
their BUILD files and three one-line headers each that forward the `proto/...` includes, from AOSP
`platform/tools/base` (`profiler/native/trace_processor_daemon` and `profiler/native/sherlock`) at
7f4a3669e50234c3ed844c575215b4f045b8ce59 (2026-11-18, Apache License 2.0). The daemon's gRPC service and
all 61 of its message types match the ones Rabbit 3's Profiler is built with; the sherlock server's
two calls Studio makes (`LoadCapture`, `PerfettoQuery`) do too.

```bat
python perfetto\build.py --bazel <bazel-9.3.0-windows-arm64.exe> --llvm <clang+llvm-*-aarch64-pc-windows-msvc>
```

It needs Windows ARM64 with Visual Studio's ARM64 C++ build tools and a Windows SDK, Bazel 9.3.0 for
`windows-arm64`, an LLVM release for `aarch64-pc-windows-msvc`, and, as any Bazel build on Windows,
long paths (`LongPathsEnabled`) and Developer Mode (for symlinks) turned on. It writes `dist/`, laid
out like Studio's install folder; `installer/assemble_studio.py` copies it over the assembled Studio.
