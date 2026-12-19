#!/usr/bin/env python3
"""Compile and run the portable suites. Optional raw Dirt Town executables are read only."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import subprocess
import zipfile
from hashlib import sha256
import struct

def check_package():
    dll=Path('build/DirtTownTobii.dll').read_bytes()
    manifest=Path('mod.toml').read_bytes()
    pe=struct.unpack_from('<I',dll,60)[0]
    assert dll[:2]==b'MZ' and dll[pe:pe+6]==b'PE\0\0\x64\x86'
    assert struct.unpack_from('<H',dll,pe+22)[0] & 0x2000
    # Compare both Windows version formats with the loader's mod version.
    # The manifest's independent loader minimum must never be used here.
    versions = re.findall(rb'(?m)^version\s*=\s*"(\d+\.\d+\.\d+)"', manifest)
    assert len(versions) == 1
    version = versions[0].decode('ascii')
    major, minor, patch = map(int, version.split('.'))
    fixed = dll.index(struct.pack('<II', 0xFEEF04BD, 0x10000))
    numeric = ((major << 16) | minor, patch << 16)
    assert struct.unpack_from('<4I', dll, fixed+8) == numeric * 2
    for key in ('FileVersion', 'ProductVersion'):
        name = (key+'\0').encode('utf-16le')
        start = (dll.index(name) + len(name) + 3) & ~3
        assert dll.startswith((version+'\0').encode('utf-16le'), start)
    assert f'DirtTownTobii {version} starting. Horizon lock build.'.encode() in dll
    ini_header = f'; DirtTownTobii {version}.'.encode()
    assert ini_header in dll and Path('DirtTownTobii.ini').read_bytes().startswith(ini_header)
    assert Path('README.md').read_text(encoding='utf-8').splitlines()[0] == f'# Dirt Town Tobii {version}'
    assert Path('INSTRUCTIONS.txt').read_text(encoding='utf-8').splitlines()[0] == f'DIRT TOWN TOBII {version}'
    assert b'Gyro test' not in dll and 'Gyro test'.encode('utf-16le') not in dll
    assert b'Cab gyro ready.' in dll and b'Lock camera to horizon\0' in dll
    assert b'Cab gyro stabilization\0' not in dll
    assert b'Automatic recenter on first-person entry enabled.' in dll
    assert b'First-person entry test' not in dll and b'Cab reset test' not in dll
    assert b'ModLoaderApi' in dll and b'Startup scan passed' in dll
    assert b'Forward cab reset ready' in dll and b'events = ["camera"]' in manifest
    assert b'game' not in manifest
    package=Path(f'build/dirttowntobii_{version}.zip')
    for doc in ('README.md', 'INSTRUCTIONS.txt'):
        assert package.name in Path(doc).read_text(encoding='utf-8')
    with zipfile.ZipFile(package) as z:
        assert z.testzip() is None
        assert z.namelist()==['DirtTownTobii/DirtTownTobii.dll','DirtTownTobii/mod.toml']
        assert z.read(z.namelist()[0])==dll and z.read(z.namelist()[1])==manifest
    assert Path(str(package)+'.sha256').read_text().strip()==sha256(package.read_bytes()).hexdigest()+'  '+package.name
    print('PASS x64 DLL, version, manifest, ZIP and checksum')

def main():
    if not __debug__: raise SystemExit('Run without -O')
    parser=argparse.ArgumentParser()
    parser.add_argument('games',nargs='*',type=Path)
    parser.add_argument('--package',action='store_true')
    args=parser.parse_args()
    games=[p.resolve() for p in args.games]
    os.chdir(Path(__file__).resolve().parent)
    out=Path('build/tests')
    out.mkdir(parents=True,exist_ok=True)
    flags=[os.environ.get('CXX','g++'),'-std=c++20','-O2','-pthread','-Isrc']
    shared=['tracking','freetrack_input','tracking_input','hotkeys','app_settings','async_input','camera_profile']
    tests=sorted(Path('tests').glob('*_tests.cpp'))
    def compile_one(src):
        obj=out/(src.stem+'.o')
        subprocess.run([*flags,'-c',src,'-o',obj],check=True)
        return obj
    with ThreadPoolExecutor(max_workers=5) as pool:
        objects=list(pool.map(compile_one,[Path('src')/(n+'.cpp') for n in shared]+tests))
    for src,obj in zip(tests,objects[len(shared):]):
        exe=out/src.stem
        subprocess.run([*flags,obj,*objects[:len(shared)],'-o',exe],check=True)
        subprocess.run([exe,*(games if src.stem=='resolver_tests' else [])],check=True)
    if args.package: check_package()
    print(f'PASS {len(tests)} portable test suites')

if __name__=='__main__':
    main()
