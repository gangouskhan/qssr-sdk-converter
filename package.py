#!/usr/bin/env python3
"""Package the public ELF and source; no original module is accepted."""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import tarfile
import zipfile

ROOT=Path(__file__).resolve().parent


def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()


def package(output):
    output=output.resolve();output.mkdir(parents=True,exist_ok=True)
    binary=ROOT/'build/QSSR.SDK.Matcher.elf'
    info=json.loads((ROOT/'build/build-info.json').read_text())
    if sha(binary)!=info['elf_sha256']:raise ValueError('Build-info/ELF digest mismatch')
    files=[]
    for path in sorted(ROOT.rglob('*')):
        rel=path.relative_to(ROOT)
        if not path.is_file() or path.is_symlink() or any(p in {'.git','build','dist','__pycache__'} for p in rel.parts):continue
        if path.suffix.lower() in {'.prx','.sprx','.elf','.bin','.pyc'}:raise ValueError('Unexpected binary in source tree')
        path.read_text(encoding='utf-8')
        files.append(path)
    source=output/f"qssr-sdk-converter-{info['version']}-source.tar.gz"
    with tarfile.open(source,'w:gz') as tar:
        for path in files:tar.add(path,arcname=str(Path('qssr-sdk-converter')/path.relative_to(ROOT)),recursive=False)
    shutil.copy2(binary,output/binary.name)
    shutil.copy2(ROOT/'build/build-info.json',output/'build-info.json')
    archive=output/f"qssr-sdk-converter-{info['version']}.zip"
    with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED) as z:
        z.write(binary,'qssrconversion/QSSR.SDK.Matcher.elf')
        z.writestr('qssrconversion/original/',b'')
        for name in ('README.md','LICENSE','SDK-LICENSE','THIRD_PARTY_NOTICES.md'):
            z.write(ROOT/name,'qssrconversion/'+name)
        z.write(ROOT/'third_party/bearssl/LICENSE','qssrconversion/BearSSL-LICENSE')
        z.write(ROOT/'build/build-info.json','qssrconversion/build-info.json')
        z.write(source,source.name)
    with zipfile.ZipFile(archive) as z:
        if z.testzip():raise ValueError('ZIP integrity check failed')
        if any(n.lower().endswith(('.prx','.sprx','.bin')) for n in z.namelist()):raise ValueError('Unexpected module/game binary')
    manifest={str(p.relative_to(ROOT)):sha(p) for p in files}
    (output/'source-manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    assets=[p for p in sorted(output.iterdir()) if p.is_file() and p.name not in ('SHA256SUMS','release-verification.json')]
    (output/'SHA256SUMS').write_text(''.join(sha(p)+'  '+p.name+'\n' for p in assets))
    receipt={'version':info['version'],'elf_sha256':sha(binary),'source_files':len(files),'module_included':False,'research_captures_included':False,'elf_bytes':binary.stat().st_size,'archive':archive.name,'archive_sha256':sha(archive),'sdk_runtime_sha256':info['sdk_runtime_sha256'],'native_console_tested':info.get('console_tested',False)}
    (output/'release-verification.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print(json.dumps(receipt,indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',type=Path,default=ROOT/'dist')
    package(p.parse_args().output)
