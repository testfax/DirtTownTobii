#!/usr/bin/env python3
"""Build and package the Windows x64 plugin from source with LLVM-MinGW."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from hashlib import sha256
import argparse
import os
import subprocess
import zipfile

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--toolchain', default='', help='LLVM-MinGW bin directory (default PATH)')
    args = parser.parse_args()
    bindir = Path(args.toolchain).resolve() if args.toolchain else Path()
    os.chdir(Path(__file__).resolve().parent)
    out = Path('build')
    out.mkdir(exist_ok=True)
    def run(tool, *flags, **kw):
        return subprocess.run([str(bindir/('x86_64-w64-mingw32-'+tool)), *flags], check=True, **kw)
    mh = Path('third_party/minhook/src')
    sources = [mh/n for n in ('buffer.c','hook.c','trampoline.c','hde/hde64.c')]
    sources += sorted(Path('src').glob('*.cpp'))
    def compile_one(source):
        obj = out/(source.stem+'.o')
        cxx = source.suffix=='.cpp'
        run('g++' if cxx else 'gcc', '-std=c++20' if cxx else '-std=c11',
            '-c', '-O2', '-Wall', '-Wextra', '-D_WIN32_WINNT=0x0A00',
            '-Ithird_party/minhook/include', '-Ithird_party/modloader', source, '-o', obj)
        return obj
    with ThreadPoolExecutor(max_workers=5) as pool:
        objects = list(pool.map(compile_one,sources))
    run('windres','src/version.rc','-O','coff','-o',out/'version.o')
    dll = out/'DirtTownTobii.dll'
    run('g++','-shared','-static','-s','-Wl,--no-insert-timestamp',*objects,out/'version.o',
        '-lws2_32','-luser32','-ldinput8','-ldxguid','-o',dll)
    headers = run('objdump','-p',dll,capture_output=True,text=True).stdout
    imports = [line.strip().split()[-1] for line in headers.splitlines() if 'DLL Name:' in line]
    if not imports or any(n.lower().startswith(('libgcc','libc++','libstdc++','libwinpthread')) for n in imports):
        raise RuntimeError(f'Check compiler dependencies: {imports}')
    print('Imports:', ', '.join(imports))
    package = out/'DirtTownTobii-2.0.1.zip'
    with zipfile.ZipFile(package,'w') as archive:
        for f in (dll,Path('mod.toml')):
            info=zipfile.ZipInfo('DirtTownTobii/'+f.name,(2026,12,13,0,0,0))
            info.create_system=3
            info.external_attr=0o100644<<16
            archive.writestr(info,f.read_bytes(),compress_type=zipfile.ZIP_DEFLATED,compresslevel=9)
    for path in (dll,package):
        digest=sha256(path.read_bytes()).hexdigest()
        print(path, digest)
        if path==package:
            (out/(path.name+'.sha256')).write_bytes(f'{digest}  {path.name}\n'.encode())

if __name__=='__main__':
    main()
