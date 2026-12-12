#!/usr/bin/env python3
"""Apply the Settings row patch using the assembly built by build.py."""
from pathlib import Path
import hashlib, struct, sys

INPUT_SHA256 = "c45e3d4d780c544342295dbe5feff826b149b2239d45da552ee22cd17d5df1be" # replaced with the verified value at packaging
STUB_SHA256 = '12cc5f146e00be584c30a8d469af0836dcbe5eaa95347d8be203709f530fd1cc'      # replaced with the verified value at packaging
STUB_RVA = 0x173800

class PE:
    def __init__(self, data):
        self.data = data
        pe = struct.unpack_from('<I',data,0x3c)[0]
        assert data[pe:pe+4] == b'PE\0\0'
        self.pe = pe
        table = pe + 24 + struct.unpack_from('<H',data,pe+20)[0]
        self.sections=[]
        for i in range(struct.unpack_from('<H',data,pe+6)[0]):
            o=table+40*i
            name=data[o:o+8].rstrip(b'\0').decode('ascii','replace')
            vsize,vrva,rawsize,foff=struct.unpack_from('<IIII',data,o+8)
            self.sections.append((name,vrva,max(vsize,rawsize),rawsize,foff))

    def offset(self,rva):
        for name,vrva,vsz,rsz,fo in self.sections:
            if vrva<=rva<vrva+vsz and rva-vrva<rsz:
                return fo+rva-vrva
        raise ValueError('Unmapped RVA 0x%x'%rva)

    def read(self,rva,n):
        o=self.offset(rva)
        return bytes(self.data[o:o+n])

    def replace(self,rva,old,new):
        assert len(old)==len(new)
        assert self.read(rva,len(old))==old, f'Signature mismatch at 0x{rva:X}'
        o=self.offset(rva)
        self.data[o:o+len(old)]=new

    def checksum(self):
        data=self.data
        off=self.pe+24+64
        struct.pack_into('<I',data,off,0)
        acc=0
        for i in range(0,len(data),2):
            if i in (off,off+2): continue
            acc+=int.from_bytes(data[i:i+2],'little')
            acc=(acc & 0xffff)+(acc >> 16)
        acc=(acc&0xffff)+(acc>>16)
        acc+=acc>>16
        struct.pack_into('<I',data,off,(acc&0xffff)+len(data))


def jmp(src,dst):
    return b'\xe9'+struct.pack('<i',dst-src-5)


def patch_stub(binbytes):
    out=bytearray(binbytes)
    assert len(out)==472, ('Stub length unexpectedly changed',len(out))
    # The assembly contains RIP+0 placeholders. Patch to ASLR-safe relative
    # addresses; no absolute pointer is stored, so PE rebasing remains correct.
    addresses={
        0x0e:(b'\x48\x8b\x05',0x1057e8),   # api.font_size
        0x30:(b'\x48\x8b\x05',0x1057f8),   # api.set_cursor
        0x5b:(b'\x48\x8d\x15',0x171600),   # label
        0x6b:(b'\x48\x8b\x05',0x1057d0),   # api.measure
        0x121:(b'\x48\x8b\x05',0x1057e0),  # api.draw_list
        0x190:(b'\x48\x8b\x05',0x105810),  # api.rect
    }
    for o,(op,target) in addresses.items():
        assert out[o:o+7]==op+b'\0'*4, 'Wrong assembly at +0x%x'%o
        struct.pack_into('<i',out,o+3,target-(STUB_RVA+o+7))
    return bytes(out)


def patch(previous,output,stub_file):
    original=previous.read_bytes()
    assert hashlib.sha256(original).hexdigest()==INPUT_SHA256,'Input DLL not the verified working Settings version'
    dll=PE(bytearray(original))
    orig_label=b'Tobii Eye Tracker 5 and 6 ...............................\0'
    assert dll.read(0x171600,len(orig_label))==orig_label
    dll.replace(0x171600,orig_label,b'Tobii Eye Tracker 5 and 6\0'+b'\0'*(len(orig_label)-len(b'Tobii Eye Tracker 5 and 6\0')))
    assert dll.read(0x171690,4)==struct.pack('<f',5.4)
    assert dll.read(0x171694,4)==struct.pack('<f',2.6)
    dll.replace(0x171690,struct.pack('<f',5.4),struct.pack('<f',2.7))  # native EDIT column
    dll.replace(0x171694,struct.pack('<f',2.6),struct.pack('<f',1.88)) # offset compensator, keeps Controls row in place
    # First insert: move label/buttons down within the original row's reserve,
    # leaving the next native Controls row at its existing Y position.
    dll.replace(0x171880, bytes.fromhex('48 89 44 24 48'), jmp(0x171880,STUB_RVA))
    # Second insert: draw native-looking dot rectangles after label text,
    # before original button position and click handling.
    dll.replace(0x1718ca, bytes.fromhex('f3 0f 10 44 24 48'), jmp(0x1718ca,STUB_RVA+0x4f)+b'\x90')
    payload=stub_file.read_bytes()
    assert hashlib.sha256(payload).hexdigest()==STUB_SHA256, 'Unexpected stub binary'
    patched=patch_stub(payload)
    dll.replace(STUB_RVA,bytes(len(patched)),patched)
    dll.checksum()
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_bytes(dll.data)
    return hashlib.sha256(dll.data).hexdigest()

if __name__=='__main__':
    if len(sys.argv) not in (3,4):
        raise SystemExit('usage: python DirtTownTobii-NativeRow-Patch.py <previous.dll> <output.dll> [tobii_native_style.bin]')
    prev,out=map(Path,sys.argv[1:3]);stub=Path(sys.argv[3]) if len(sys.argv)==4 else Path(__file__).with_name('tobii_native_style.bin')
    print('DLL SHA256:',patch(prev,out,stub))
