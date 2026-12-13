"""Offline checks. No game or Windows DLL code is executed."""
import ctypes as ct
from hashlib import sha256
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import zipfile

import profile_27345207 as p
from build import EXPECTED, ROOT
from settings import PE

def load_image(path):
    data = path.read_bytes()
    image = PE(data)
    assert struct.unpack_from('<H', data, image.pe+4)[0] == 0x8664
    size = struct.unpack_from('<I', data, image.pe+24+56)[0]
    assert 0 < size <= 128 * 1024**2
    result = bytearray(size)
    result[:1024] = data[:1024]
    for _, rva, _, raw, off in image.sections:
        assert rva + raw <= size and off + raw <= len(data)
        result[rva:rva+raw] = data[off:off+raw]
    return result, sha256(data).hexdigest()

def dest(data, at, opcode):
    assert data[at] == opcode, hex(at)
    return at + 5 + struct.unpack_from('<i', data, at+1)[0]

def validate_package():
    path = Path('build/DirtTownTobii.dll')
    raw = path.read_bytes()
    module, digest = load_image(path)
    assert digest == EXPECTED
    pe = PE(raw)
    def dword(i):
        return struct.unpack_from('<I', raw, i)[0]
    opt = pe.pe+24
    assert dword(opt+56) == 0x176000
    assert dword(opt+128) == 0x175000
    assert raw.count(b'1.2.2') == 2 and b'1.2.1' not in raw
    assert b'DirtTownTobii.dll' in raw and b'ModLoaderApi' in raw
    assert p.EXE_SHA256.encode() in raw
    fixed = module.index(b'\xbd\x04\xef\xfe', 0x175000)
    assert struct.unpack_from('<4I',module,fixed+8)==(65538,131072)*2
    assert module.count('1.2.2'.encode('utf-16-le')) == 2
    check = bytearray(raw)
    struct.pack_into('<I',check,opt+64,0)
    total = sum(x[0] for x in struct.iter_unpack('<H',check))
    while total >> 16:
        total = (total & 65535) + (total >> 16)
    assert total + len(raw) == dword(opt+64)
    assert module[0x174000:0x175000] == Path('build/sync.bin').read_bytes().ljust(4096,b'\0')
    symbols = {}
    for ln in subprocess.check_output(['nm','build/sync'],text=True).splitlines():
        addr,_,name=ln.split()
        symbols[name]=int(addr,16)
    for addr,label in [(0x171200,'resolve_dec13'), (0xf6c9,'identify_ui'), (0xfc23,'install'),
                       (0x114a5,'remove_hook'), (0x10897,'gate'), (0x1096d,'sample'),
                       (0x109fe,'save'), (0x10bd9,'adjust'), (0x10ded,'dispatch')]:
        assert dest(module,addr,0xe9)==symbols[label]
    assert dest(module,0x13980,0xe9)==0x171200
    assert dest(module,symbols['reject_profile'],0xe9)==0x1712da
    assert dest(module,0x1712e0,0xe9)==0x13986
    for addr, target in [(0x171527,p.CAB_HELPERS[0]),(0x171543,p.CAB_HELPERS[1]),
                         (0x171d3a,p.GENERAL_CALL),(0x171d68,p.GENERAL_CALL+5),
                         (0x171d7b,p.GENERAL_CALL),(0x171d81,p.GENERAL_HEADER),
                         (0x17203e,p.GENERAL_HEADER),(0x172058,p.GENERAL_CALL+5)]:
        assert module[addr:addr+4]==p.u32(target)
    with zipfile.ZipFile('build/DirtTownTobii.zip') as z:
        assert z.testzip() is None
        assert set(z.namelist()) == {'DirtTownTobii/DirtTownTobii.dll','DirtTownTobii/mod.toml'}
        assert z.read('DirtTownTobii/DirtTownTobii.dll') == raw
        manifest = z.read('DirtTownTobii/mod.toml')
        assert manifest == Path('mod.toml').read_bytes()
        assert f'game = ["{p.ID}"]' in manifest.decode().splitlines()
        assert f'version = "{p.VERSION}"' in manifest.decode().splitlines()
    print('PASS  Windows x64 headers, version resource, checksum, native branches, ZIP and manifest')
    return module

def validate_sites(module, game):
    # Validate native menu targets with their actual stored lengths and call destinations.
    for i,(_,address,pattern) in enumerate(p.UI):
        off, sig, length = struct.unpack_from('<I12sQ',module,0x171a08+i*24)
        assert address == off and 0 < length <= 12
        assert game[off:off+length] == sig[:length] == bytes.fromhex(pattern), i
        if i>=23:
            assert dest(game,off,0xe8) == p.UI[0][1]
    render = struct.unpack_from('<47i',module,0xc36e0)
    pattern = b''.join(b'.' if c<0 else re.escape(bytes([c])) for c in render)
    assert [m.start() for m in re.finditer(pattern,game,re.S)] == [p.IMGUI_RENDER]
    assert game[p.GENERAL_CALL:p.GENERAL_CALL+4] == module[0x171d41:0x171d45]
    assert game[p.GENERAL_HEADER:p.GENERAL_HEADER+8] == module[0x172044:0x17204c]
    for site, fn in [(p.GENERAL_CALL,p.GENERAL_HEADER),(p.NAME_CALL,p.NAME_DRAW),
                     (0xc5bba9,p.VIEW)]+[(c,p.WORLD) for c in p.WORLD_CALLS]:
        assert dest(game,site,0xe8)==fn
    assert game[p.NAME_CALL:p.NAME_CALL+8] == p.NAME_SIGNATURE
    for site, expected in p.CHECKS:
        assert game[site:site+len(expected)] == expected, hex(site)
    print('PASS  25 UI signatures, unique UI renderer, header, world, view and nameplate calls')

def native(game, old):
    subprocess.run(['cc','-shared','-fPIC','-Wl,-z,noexecstack','-Wa,-Ibuild',
                    'test_native.s','-o','build/test_native.so'],check=True)
    lib=ct.CDLL(str(ROOT/'build/test_native.so'))
    pointer=ct.c_void_p
    u32=ct.c_uint32
    def bind(name, ret, args):
        f=getattr(lib,name)
        f.restype=ret
        f.argtypes=args
        return f
    resolve=bind('resolve_test',pointer,[pointer,pointer])
    identity=bind('identity_test',u32,[ct.c_char_p,u32])
    plate=bind('plate_test',pointer,[pointer,u32])
    pose=bind('pose_test',u32,[u32,pointer,pointer,pointer])
    buf=(ct.c_ubyte*len(game)).from_buffer(game)
    result=(u32*11)()
    assert resolve(result,buf)==ct.addressof(result)
    assert tuple(result)==p.CAMERA_PROFILE
    if old:
        prev,_=load_image(old)
        assert not resolve(result,(ct.c_ubyte*len(prev)).from_buffer(prev))
        print('PASS  December 10 rejected by December 13 resolver')
    for site,value in p.CHECKS:
        game[site]^=1
        assert not resolve(result,buf), hex(site)
        game[site]^=1
    assert identity(p.EXE_SHA256.encode(),3)==3
    assert not identity(b'0'*64,3) and not identity(p.EXE_SHA256.encode(),2)
    print('PASS  Native resolver, all',len(p.CHECKS),'negative cases and UI identity checks')
    assert plate(buf,3)==p.NAME_DRAW and not plate(buf,2)
    for site in (p.NAME_CALL,p.NAME_DRAW):
        game[site]^=1
        assert not plate(buf,3)
        game[site]^=1
    assert plate(buf,3)==p.NAME_DRAW
    sim=ct.create_string_buffer(p.CAMERA+128)
    other=ct.create_string_buffer(p.CAMERA+128)
    camera=ct.addressof(sim)+p.CAMERA
    inp=ct.create_string_buffer(bytes(range(1,57)),56)
    out=ct.create_string_buffer(56)
    assert pose(0,sim,camera,inp)
    assert not pose(2,sim,camera,out)
    assert pose(1,sim,camera,out) and inp.raw==out.raw
    assert not pose(1,sim,camera,out)
    assert pose(0,sim,camera,inp)
    assert not pose(1,sim,camera+8,out)
    assert pose(0,sim,camera,inp)
    assert not pose(1,other,camera,out)
    assert pose(0,sim,camera,inp)
    struct.pack_into('<I',sim,p.TICK,1)
    assert not pose(1,sim,camera,out)
    print('PASS  Nameplate target checks and same-frame pose reuse with simulated camera data')

if __name__=='__main__':
    if not __debug__:
        raise SystemExit('Run with assertions enabled')
    args=[Path(x).resolve() for x in sys.argv[1:]]
    os.chdir(ROOT)
    dll=validate_package()
    if args:
        game,digest=load_image(args[0])
        if digest != p.EXE_SHA256:
            raise SystemExit('Expected December 13 Windows executable, Steam 27345207')
        validate_sites(dll,game)
        native(game,args[1] if len(args)>1 else None)
