#!/usr/bin/env python3
"""Test termination, selection and failure paths in the production payload entry point."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

root=Path(__file__).resolve().parent
(root/'build').mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(prefix='qssr-single-run-') as directory:
    output=root/'build'/('single-run-test-sanitized' if '--sanitize' in sys.argv else 'single-run-test')
    flags=['-std=c11','-O2','-D_DEFAULT_SOURCE','-D_POSIX_C_SOURCE=200809L',
           '-Wall','-Wextra','-Werror','-Wno-unused-function',f'-DQM_ROOT="{directory}"',
           '-I',str(root/'tests/shims'),'-I',str(root/'src'),'-I',str(root/'third_party')]
    if '--sanitize' in sys.argv:
        flags+=['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']
    subprocess.run([os.environ.get('CC','clang'),*flags,str(root/'tests/single_run.c'),
                    str(root/'src/game_name.c'),'-o',str(output)],check=True)
    for scenario in ('success','cached','none','invalid','system','multiple','sysctl','malformed',
                     'metadata','changed','conversion'):
        # A stale stop file from the old watcher must not suppress a new single run.
        (Path(directory)/'stop').write_text('legacy watcher stop\n')
        subprocess.run([str(output),scenario],check=True)
