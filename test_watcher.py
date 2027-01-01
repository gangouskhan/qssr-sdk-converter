#!/usr/bin/env python3
"""Exercise production process discovery with local OS metadata fixtures."""
from pathlib import Path
import os
import subprocess
import sys

root=Path(__file__).resolve().parent
(root/'build').mkdir(exist_ok=True)
flags=['-std=c11','-O2','-D_DEFAULT_SOURCE','-D_POSIX_C_SOURCE=200809L',
       '-Wall','-Wextra','-Werror','-Wno-unused-function','-ffunction-sections','-fdata-sections',
       '-I',str(root/'tests/shims'),'-I',str(root/'src'),'-I',str(root/'third_party'),'-Wl,--gc-sections']
if '--sanitize' in sys.argv:
    flags+=['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']
output=root/'build'/('watcher-test-sanitized' if '--sanitize' in sys.argv else 'watcher-test')
subprocess.run([os.environ.get('CC','clang'),*flags,str(root/'tests/watcher.c'),str(root/'src/game_name.c'),'-o',str(output)],check=True)
subprocess.run([str(output)],check=True)
