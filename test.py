#!/usr/bin/env python3
"""Run the real converter on temporary mounted-game fixtures and the supplied PRX."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import tempfile
from build import build

ROOT = Path(__file__).resolve().parent
TITLE = 'PPSA94708'
ME = (0x08050001, 0x02000009)
GTA = (0x10590001, 0x07000038)
ORIGINAL = (0x13090001, 0x12000064)
ME_HASH = '9267ce92705b29a8ac285814a865f32ee4efe175107d7b2a4f1696622bc05a04'
GTA_HASH = '89d8da43dc893ac2679e505c4cf1073c755f90b03c8b1b6da483a09afcd954a8'
SOURCE_HASH = '3e038374368d196c9bc42cc0167e80a63f29d4413d7110e4233b3bfb3ae25a18'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def parameter(pair, kind=0x61000001, self_container=False, compressed=False):
    size = 96 if kind == 0x61000001 else 32
    magic = 0x4942524f if kind == 0x61000001 else 0x3c13f4bf
    record = struct.pack('<Q4I', size, magic, 5, *pair).ljust(size, b'\0')
    ident = b'\x7fELF\x02\x01\x01'.ljust(16, b'\0')
    count = 2 if self_container else 1
    elf = struct.pack('<16sHHIQQQI6H', ident, 0xfe10, 62, 1, 0, 64, 0, 0, 64, 56, count, 0, 0, 0)
    if not self_container:
        header = struct.pack('<II6Q', kind, 4, 128, 0x4000, 0, size, size, 8)
        return (elf + header).ljust(128, b'\0') + record
    header = struct.pack('<II6Q', 1, 4, 0x4000, 0x4000, 0, size, size, 0x4000)
    header += struct.pack('<II6Q', kind, 4, 0x4000, 0x4000, 0, size, size, 8)
    self_header = struct.pack('<I12sQH3H', 0xeef51454, b'\0' * 12, 256 + size, 1, 0, 0, 0)
    segment = struct.pack('<4Q', 0x800 | (2 if compressed else 0), 256, size, size)
    return (self_header + segment + elf + header).ljust(256, b'\0') + record


def game(sandbox, pair=ME, title=TITLE, name='Mass Effect', suffix='000', metadata=None, self_container=False):
    app = sandbox / f'{title}_{suffix}/app0'
    (app / 'sce_sys').mkdir(parents=True, exist_ok=True)
    (app / 'sce_module').mkdir(exist_ok=True)
    (app / 'eboot.bin').write_bytes(parameter(pair, self_container=self_container))
    data = {'titleId': title, 'contentVersion': '01.000.019',
            'localizedParameters': {'defaultLanguage': 'en-US', 'en-US': {'titleName': name}}}
    (app / 'sce_sys/param.json').write_text(json.dumps(metadata or data))
    return app


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path, required=True)
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    executable = build(host=True, sanitize=args.sanitize)
    original = args.reference.read_bytes()
    assert len(original) == 927818 and digest(original) == SOURCE_HASH
    env = os.environ.copy()
    env['ASAN_OPTIONS'] = 'detect_leaks=1:halt_on_error=1'
    env['UBSAN_OPTIONS'] = 'halt_on_error=1:print_stacktrace=1'
    checks = 0
    with tempfile.TemporaryDirectory(prefix='qssr-matcher-tests-') as temp:
        temp = Path(temp)

        def fixture(name):
            root = temp / name / 'qssrconversion'
            (root / 'original').mkdir(parents=True)
            source = root / 'original/libScePsmlMfsr2b.prx'
            source.write_bytes(original)
            sandbox = temp / name / 'sandbox'
            sandbox.mkdir()
            return root, source, sandbox

        def run(root, sandbox, ok=True, title=TITLE):
            nonlocal checks
            result = subprocess.run([str(executable), '--root', str(root), '--sandbox', str(sandbox),
                                     '--title', title], capture_output=True, text=True, env=env)
            assert (result.returncode == 0) == ok, (result.returncode, result.stdout, result.stderr)
            checks += 1
            return result

        root, source, sandbox = fixture('real-matches')
        app = game(sandbox)
        original_stat = source.stat()
        run(root, sandbox)
        target = root / 'Mass Effect/libScePsmlMfsr2b.prx'
        assert digest(target.read_bytes()) == ME_HASH
        assert target.stat().st_mode & 0o777 == 0o755
        meta = json.loads((target.parent / 'match.json').read_text())
        assert meta['title_id'] == TITLE and meta['game_name'] == 'Mass Effect'
        assert meta['game_version'] == '01.000.019' and meta['changed_byte_count'] == 4
        assert meta['sdk_words'] == ['0x08050001', '0x02000009'] and not meta['cache_reused']
        assert target.parent.name != TITLE
        target.chmod(0o400)
        run(root, sandbox)
        meta = json.loads((target.parent / 'match.json').read_text())
        assert meta['cache_reused'] and target.stat().st_mode & 0o777 == 0o755
        assert digest(source.read_bytes()) == SOURCE_HASH
        assert source.stat().st_mtime_ns == original_stat.st_mtime_ns
        assert source.stat().st_mode == original_stat.st_mode
        print('Mass Effect exact console hash, named folder, 0755 cache repair and original preservation passed', flush=True)

        (app / 'eboot.bin').write_bytes(parameter(GTA))
        run(root, sandbox)
        assert digest(target.read_bytes()) == GTA_HASH
        (app / 'eboot.bin').write_bytes(parameter(ORIGINAL))
        run(root, sandbox)
        assert target.read_bytes() == original
        print('SDK changes replace only the generated copy; GTA hash and identical-SDK copy passed', flush=True)

        cases = [
            ('Grand Theft Auto VI', 'Grand Theft Auto VI'),
            ('  Mass  Effect. ', 'Mass Effect'),
            ('Ratchet & Clank: Rift Apart', 'Ratchet & Clank_ Rift Apart'),
            ('\u65e5\u672c\u8a9e \U0001f680', '\u65e5\u672c\u8a9e \U0001f680'),
            ('../../Mass/Effect', '.._.._Mass_Effect'),
        ]
        for index, (name, folder) in enumerate(cases):
            root, source, sandbox = fixture('name-' + str(index))
            game(sandbox, name=name)
            run(root, sandbox)
            target = root / folder / 'libScePsmlMfsr2b.prx'
            assert target.is_file() and target.resolve().is_relative_to(root.resolve())
            assert digest(target.read_bytes()) == ME_HASH
        print('Real title names, UTF-8/surrogate pairs, whitespace and folder containment passed', flush=True)

        root, source, sandbox = fixture('language')
        data = {'titleId': TITLE, 'contentVersion': '01.000.019', 'localizedParameters': {
            'defaultLanguage': 'ja-JP', 'ja-JP': {'titleName': '\u65e5\u672c\u8a9e'},
            'en-US': {'titleName': 'Mass Effect'}, 'en-GB': {'titleName': 'Mass Effect UK'}}}
        game(sandbox, metadata=data)
        run(root, sandbox)
        assert (root / 'Mass Effect/libScePsmlMfsr2b.prx').is_file()
        print('Installed English title preference over a different default language passed', flush=True)

        real_parameters = args.reference.parent / 'sce_sys/param.json'
        if real_parameters.is_file():
            data = json.loads(real_parameters.read_text())
            root, source, sandbox = fixture('real-parameters')
            game(sandbox, title=data['titleId'], metadata=data)
            run(root, sandbox, title=data['titleId'])
            result = list(root.glob('*/match.json'))
            assert len(result) == 1
            assert json.loads(result[0].read_text())['game_name'] == 'CONTROL Resonant'
            print('Full supplied CONTROL param.json selected its real installed title', flush=True)

        for index, name in enumerate(['.', '..', 'Original', TITLE, 'x' * 250]):
            root, source, sandbox = fixture('invalid-name-' + str(index))
            game(sandbox, name=name)
            run(root, sandbox, ok=False)
            assert set(p.name for p in root.iterdir()) == {'original'}
        root, source, sandbox = fixture('mismatched-title')
        app = game(sandbox)
        (app / 'sce_sys/param.json').write_text('{"titleId":"PPSA01547","titleName":"Mass Effect"}')
        run(root, sandbox, ok=False)
        (app / 'sce_sys/param.json').write_text('{"titleId":"PPSA94708","titleId":"PPSA94708","titleName":"Mass Effect"}')
        run(root, sandbox, ok=False)
        (app / 'sce_sys/param.json').write_text('{"titleId":"PPSA94708","titleName":"Mass Effect"}{}')
        run(root, sandbox, ok=False)
        print('Missing/ambiguous identities, reserved names, overlong names and multiple JSON roots rejected', flush=True)

        root, source, sandbox = fixture('reference')
        app = game(sandbox, self_container=True)
        (app / 'sce_module/libc.prx').write_bytes(parameter(GTA, kind=0x61000002))
        run(root, sandbox)
        target = root / 'Mass Effect/libScePsmlMfsr2b.prx'
        assert digest(target.read_bytes()) == ME_HASH
        (app / 'eboot.bin').write_bytes(b'unreadable')
        run(root, sandbox)
        assert digest(target.read_bytes()) == GTA_HASH
        meta = json.loads((target.parent / 'match.json').read_text())
        assert meta['reference_kind'] == 'libc module'
        print('Readable SELF mapping, process-first reference selection and libc fallback passed', flush=True)

        root, source, sandbox = fixture('conflicting-mounts')
        game(sandbox)
        game(sandbox, pair=GTA, suffix='001')
        result = run(root, sandbox, ok=False)
        assert 'disagree' in result.stderr
        assert not (root / 'Mass Effect').exists()
        print('Conflicting mounted SDK pairs rejected without publishing a module', flush=True)

        root, source, sandbox = fixture('invalid-original')
        game(sandbox)
        corrupted = bytearray(original);corrupted[0x2000] ^= 1
        source.write_bytes(corrupted)
        run(root, sandbox, ok=False)
        assert not (root / 'Mass Effect').exists()
        source.unlink();source.symlink_to(args.reference.resolve())
        run(root, sandbox, ok=False)
        print('Corrupted and symlinked originals rejected', flush=True)

        root, source, sandbox = fixture('invalid-output')
        game(sandbox)
        output = root / 'Mass Effect';output.mkdir()
        target = output / 'libScePsmlMfsr2b.prx'
        target.write_bytes(b'user file')
        run(root, sandbox, ok=False)
        assert target.read_bytes() == b'user file'
        target.unlink()
        outside = temp / 'outside.prx';outside.write_bytes(original)
        target.symlink_to(outside)
        run(root, sandbox, ok=False)
        assert digest(outside.read_bytes()) == SOURCE_HASH
        target.unlink();output.rmdir();output.symlink_to(temp, target_is_directory=True)
        run(root, sandbox, ok=False)
        print('Existing unrelated files and symlink escapes preserved and rejected', flush=True)

        root, source, sandbox = fixture('linked-output')
        game(sandbox);run(root, sandbox)
        target = root / 'Mass Effect/libScePsmlMfsr2b.prx'
        linked = temp / 'linked.prx';os.link(target, linked)
        run(root, sandbox, ok=False)
        assert digest(linked.read_bytes()) == ME_HASH
        print('Hard-linked output rejected without changing its contents', flush=True)

        root, source, sandbox = fixture('corrupt-cache')
        game(sandbox);run(root, sandbox)
        target = root / 'Mass Effect/libScePsmlMfsr2b.prx'
        data = bytearray(target.read_bytes());data[0x3000] ^= 1;target.write_bytes(data)
        run(root, sandbox, ok=False)
        assert target.read_bytes() == data
        print('Cache corruption outside SDK fields rejected without overwriting it', flush=True)

        root, source, sandbox = fixture('metadata-symlink')
        game(sandbox)
        output = root / 'Mass Effect';output.mkdir()
        outside = temp / 'outside.json';outside.write_text('preserve')
        (output / 'match.json').symlink_to(outside)
        run(root, sandbox, ok=False)
        assert outside.read_text() == 'preserve'
        assert not list(output.glob('.module-*')) and not list(output.glob('.match-*'))
        print('Manifest symlink rejected and temporary files cleaned up', flush=True)

    assert digest(args.reference.read_bytes()) == SOURCE_HASH
    print(f'All {checks} converter invocations passed' + (' under ASan/UBSan' if args.sanitize else ''), flush=True)


if __name__ == '__main__':
    main()
