"""Build ARM64 trace_processor_daemon.exe, traceconv.exe and trace-processor.exe for Android Studio.

usage: python perfetto\\build.py --bazel <bazel.exe> --llvm <LLVM for Windows ARM64>

Runs on Windows ARM64 with Visual Studio (C++ ARM64 build tools and a Windows SDK). <bazel.exe> is
Bazel 9.3.0 for windows-arm64; <LLVM> is an LLVM release for aarch64-pc-windows-msvc (clang-cl).
Output: perfetto\\dist\\, laid out like Studio's install folder; installer\\assemble_studio.py copies it.
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys

ap = argparse.ArgumentParser()
ap.add_argument('--bazel', required=True)
ap.add_argument('--llvm', required=True)
ap.add_argument('--output-user-root', default=os.path.join(os.environ.get('SystemDrive', 'C:') + os.sep, 'bzl'),
                help='short folder for Bazel output; long paths break some of gRPC\'s files')
a = ap.parse_args()

here = os.path.dirname(os.path.abspath(__file__))
llvm = os.path.abspath(a.llvm)
if not os.path.isfile(os.path.join(llvm, 'bin', 'clang-cl.exe')):
    sys.exit('no bin\\clang-cl.exe in ' + llvm)

# Bazel target -> path in Studio's install folder
TARGETS = {
    '//trace_processor_daemon:trace_processor_daemon': 'trace_processor_daemon/trace_processor_daemon.exe',
    '//:traceconv': 'traceconv/traceconv.exe',
    '//sherlock_trace_processor:sherlock_trace_processor': 'trace_processor_server/trace-processor.exe',
}
base = [a.bazel, '--output_user_root=' + a.output_user_root]
env = ['--repo_env=BAZEL_LLVM=' + llvm]
subprocess.check_call(base + ['build'] + env + list(TARGETS), cwd=here)
execroot = subprocess.check_output(base + ['info'] + env + ['execution_root'], cwd=here, text=True).strip()


def machine(p):
    with open(p, 'rb') as f:
        d = f.read(1024)
        f.seek(struct.unpack_from('<I', d, 0x3c)[0] + 4)
        return struct.unpack('<H', f.read(2))[0]


dist = os.path.join(here, 'dist')
if os.path.exists(dist):
    # Bazel's outputs are read-only, which Windows will not delete without clearing that first.
    shutil.rmtree(dist, onexc=lambda f, p, e: (os.chmod(p, 0o644), f(p)))
for target, rel in TARGETS.items():
    files = subprocess.check_output(base + ['cquery'] + env + ['--output=files', target], cwd=here, text=True).split()
    src = os.path.normpath(os.path.join(execroot, [f for f in files if f.endswith('.exe')][0]))
    if machine(src) != 0xAA64:
        sys.exit(src + ' is not ARM64')
    dst = os.path.join(dist, 'plugins', 'android', 'resources', *rel.split('/'))
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copyfile(src, dst)  # without Bazel's read-only attribute
    print('built', os.path.relpath(dst, here))
