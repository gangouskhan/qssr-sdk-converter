#!/usr/bin/env python3
"""Build the standalone PS5 ELF or the offline host converter."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import re
import subprocess

ROOT = Path(__file__).resolve().parent
SDK_REV = 'dfcd88c5b30c6afd60a8ee771e46fef23e6a6aa0'
VERSION = re.search(r'^#define QM_VERSION "([^"]+)"', (ROOT / 'src/matcher.h').read_text(), re.M).group(1)


def build(host=False, sanitize=False, sdk=None):
    output = ROOT / 'build'
    output.mkdir(exist_ok=True)
    ssl = ROOT / 'third_party/bearssl'
    flags = ['-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
             '-I', str(ROOT / 'src'), '-I', str(ROOT / 'third_party'),
             '-I', str(ssl / 'inc'), '-I', str(ssl / 'src')]
    sources = [ROOT / 'src/matcher.c', ROOT / 'src/game_name.c',
               ROOT / ('src/host_cli.c' if host else 'src/main.c'),
               ssl / 'src/hash/sha2small.c', ssl / 'src/codec/dec32be.c', ssl / 'src/codec/enc32be.c']
    if host:
        compiler = os.environ.get('CC', 'clang')
        flags += ['-D_DEFAULT_SOURCE', '-D_POSIX_C_SOURCE=200809L']
        if sanitize:
            flags += ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']
        target = output / ('matcher-host-sanitized' if sanitize else 'matcher-host')
    else:
        if not sdk:
            raise ValueError('--sdk must point to an installed PS5 payload SDK')
        sdk = Path(sdk).resolve()
        source = sdk.parent / 'sdk'
        if (source / '.git').exists():
            revision = subprocess.check_output(['git', '-C', str(source), 'rev-parse', 'HEAD'], text=True).strip()
            if revision != SDK_REV:
                raise ValueError('Expected PS5 payload SDK source revision ' + SDK_REV)
        compiler = str(sdk / 'bin/prospero-clang')
        runtime_sha = hashlib.sha256((sdk / 'target/lib/libc.a').read_bytes()).hexdigest()
        expected_runtime = 'a499b922a9cb482f43764000f4749b16754eafc8a66d8dcee42ce758cbfb3310'
        if runtime_sha != expected_runtime:
            raise ValueError('This release requires the firmware-14.42-capable SDK runtime documented in README.md')
        flags += ['-Wl,--build-id=sha1', '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections', '-Wl,-z,max-page-size=0x4000']
        target = output / 'QSSR.SDK.Matcher.elf'
    subprocess.run([compiler, *flags, *map(str, sources), '-o', str(target)], check=True, cwd=ROOT)
    if not host:
        info = {'version': VERSION, 'sdk_commit': SDK_REV, 'elf_bytes': target.stat().st_size,
                'elf_sha256': hashlib.sha256(target.read_bytes()).hexdigest(),
                'sdk_runtime_sha256': runtime_sha,
                'data_folder': '/data/qssrconversion', 'game_process_memory_access': False,
                'loads_or_injects_modules': False, 'mode': 'running-game-single-conversion',
                'exits_after_conversion': True, 'console_tested': False}
        info['compiler'] = subprocess.check_output([compiler, '--version'], text=True).splitlines()[0]
        (output / 'build-info.json').write_text(json.dumps(info, indent=2) + '\n')
    print(target, target.stat().st_size, 'bytes', flush=True)
    return target


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--sdk', type=Path)
    p.add_argument('--host', action='store_true')
    p.add_argument('--sanitize', action='store_true')
    a = p.parse_args()
    build(a.host, a.sanitize, a.sdk)
