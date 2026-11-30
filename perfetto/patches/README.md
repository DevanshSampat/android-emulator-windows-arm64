`perfetto-*.patch`, except the last one below, are Google's patches to Perfetto 59.1, unchanged, from
AOSP `platform/tools/base`, `bazel/bzlmod/`, on `mirror-goog-studio-main` as of 2026-11-18 (Apache
License 2.0). Android Studio's own build applies the same six; `../MODULE.bazel` lists them in the
same order.

Three are ours:

- `perfetto-traceconv-bundle-windows-output.patch` fixes `traceconv bundle`, the mode Studio runs to
  symbolize traces, on Windows. `traceconv` opens the output path for every mode, and bundle mode
  then writes a temporary file and renames it over that path, which Windows refuses while the first
  handle is open ("failed to publish", error 5). Studio's x64 `traceconv` is Perfetto 58.2, from
  before bundle mode wrote through a temporary file.
- `perfetto-sqlite-src-no-version-file.patch` deletes the SQLite source tree's `VERSION` text file
  when Bazel fetches it. Bazel puts repository roots on the include path, which clang-cl takes as
  `/I`, and on Windows' case-insensitive file system that file shadows the C++ `<version>` header.
- `protobuf-upb-no-arm64-asm-on-windows.patch` turns off upb's hand-written ARM64 varint encoder on
  Windows. It puts an alignment directive inside a function, which makes clang-cl crash generating
  SEH unwind info (llvm/llvm-project#47432); upb's guard for this checks `__SEH__`, which MinGW
  defines and clang-cl does not. upb then uses its portable C loop.
