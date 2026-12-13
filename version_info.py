"""Minimal, read-only PE VERSIONINFO resource for Windows file properties."""
from struct import pack, pack_into, unpack_from


def pad(data, align):
    return data + bytes(-len(data) % align)


def wide(s):
    return (s + '\x00').encode('utf-16-le')


def item(key, value=b'', children=(), text=True):
    head = pad(pack('<HHH', 0, len(value) // (2 if text else 1), int(text)) + wide(key), 4)
    data = head + value
    for child in children:
        data = pad(data, 4) + child
    return pack('<H', len(data)) + data[2:]


def add_version(image, version):
    data = image.data
    pe = image.pe
    optional = pe + 24
    def get(off):
        return unpack_from('<I', data, optional + off)[0]
    assert get(32) == 4096 and get(36) == 512 and get(60) == 1024
    assert get(128) == 0 and get(132) == 0 and get(56) == 0x175000
    assert len(data) % 512 == 0
    assert len(image.sections) == 15 and data[984:1024] == bytes(40)
    a, b, c = map(int, version.split('.'))
    high, low = (a << 16) | b, c << 16
    fixed = pack('<13I', 0xfeef04bd, 0x10000, high, low, high, low,
                 63, 0, 0x40004, 2, 0, 0, 0)
    fields = dict(FileDescription='Dirt Town Tobii head tracking',
                  FileVersion=version, InternalName='DirtTownTobii',
                  OriginalFilename='DirtTownTobii.dll', ProductName='Dirt Town Tobii',
                  ProductVersion=version)
    values = [item(k, wide(v)) for k, v in fields.items()]
    strings = item('StringFileInfo', children=[item('040904B0', children=values)])
    translation = item('Translation', pack('<HH', 0x409, 1200), text=False)
    var = item('VarFileInfo', children=[translation])
    payload = item('VS_VERSION_INFO', fixed, [strings, var], text=False)
    def directory(key, sub):
        return pack('<IIHHHHII', 0, 0, 0, 0, 0, 1, key, sub)
    root = directory(16, 0x80000018) + directory(1, 0x80000030) + directory(0x409, 72)
    rva = get(56)
    resource = root + pack('<IIII', rva+88, len(payload), 0, 0) + payload
    raw = pad(resource, 512)
    assert len(raw) <= 4096
    pack_into('<8sIIIIIIHHI', data, 984, b'.rsrc', len(resource), rva, len(raw),
              len(data), 0, 0, 0, 0, 0x40000040)
    pack_into('<H', data, pe+6, 16)
    pack_into('<I', data, optional+8, get(8) + len(raw))
    pack_into('<I', data, optional+56, rva+4096)
    pack_into('<II', data, optional+128, rva, len(resource))
    data.extend(raw)
