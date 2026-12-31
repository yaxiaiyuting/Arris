"""Set up a private scratch copy of the Linux preview build scripts. No downloads."""
import hashlib
from pathlib import Path
import shlex
import subprocess

root = Path(__file__).resolve().parent
if (root / '../../../src/apple').resolve().is_dir():
    raise SystemExit('Copy the preview directory to an empty build directory first')
if any(ch.isspace() or ch in '#$:;' for ch in str(root)):
    raise SystemExit('Use a work path without spaces or shell/Ninja special characters')
inc = Path(subprocess.check_output(['clang', '-print-resource-dir'], text=True).strip()) / 'include'
sysroot = root / 'zig/libc/include/any-macos-any'
flags = (root / 'cppflags').read_text().replace('/usr/lib/clang/23/include', str(inc))
flags = flags.replace('-isystem zig/', '-isystem ' + str(root / 'zig') + '/')
(root / 'cxx-flags').write_text(flags)

def wrapper(name, command):
    output = root / name
    output.write_text('#!/bin/bash\nexec ' + shlex.join(command) + ' "$@"\n')
    output.chmod(0o755)

for name, arch in [('ios', 'arm64-apple-ios18.0'), ('mac', 'arm64-apple-macos14.4'),
                   ('intel', 'x86_64-apple-macos14.4')]:
    target = '--target=' + arch
    wrapper(name + '-cc', ['clang', target, '-nostdinc', '-isystem', str(inc),
                           '-isystem', str(sysroot), '-fblocks', '-fvisibility=hidden', '-O2'])
    wrapper(name + '-cxx', ['clang++', target, '@' + str(root / 'cxx-flags'),
                            '-fvisibility-inlines-hidden', '-fvisibility=hidden'])
# These are link-time import declarations. Only a real SDK and device can
# validate symbol availability. No Apple system library is bundled.
symbols = (root / 'zig/libc/darwin/libSystem.tbd').read_text()
symbols = symbols.replace('x86_64-macos', 'x86_64-ios-simulator')
symbols = symbols.replace('arm64-macos', 'arm64-ios').replace('arm64e-macos', 'arm64e-ios')
if hashlib.sha256(symbols.encode()).hexdigest() != '1f4fc922c70367b3fcd3fb21f4e0c87ead39e6e6431e0a280ae07ba53d47501a':
    raise SystemExit('Unexpected libSystem definitions. Check the Zig 0.15.2 source input.')
(root / 'iosSystem.tbd').write_text(symbols)
