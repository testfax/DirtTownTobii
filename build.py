"""Build the Windows x64 Dirt Town Tobii 1.2.1 package on x86-64 Linux."""
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import zipfile

from settings import PE, patch

ROOT = Path(__file__).resolve().parent
EXPECTED = "30c5616ef93dfd59cf53a2eed26786a196dbed1582628b472f22a5ca353dea31"


def run(*args):
    subprocess.run(args, check=True)


def main():
    if not __debug__:
        raise RuntimeError("Enable Python assertions for the Settings patch checks")
    os.chdir(ROOT)
    out = Path("build")
    out.mkdir(exist_ok=True)
    run("as", "--64", "tobii_native_style.s", "-o", "build/style.o")
    run("ld", "-Ttext=0x180173800", "-e", "0x180173800", "--oformat=binary",
        "-o", "build/style.bin", "build/style.o")
    styled = out / "styled.dll"
    digest = patch(Path("DirtTownTobii.previous.dll"), styled, out / "style.bin")
    assert digest == "023cc14ea09e3fb03d72bc0dfa04c057e9b95443910cc554c81d20f652b44b9a"

    run("as", "--64", "sync.s", "-o", "build/sync.o")
    run("ld", "-T", "link.ld", "build/sync.o", "-o", "build/sync")
    run("objcopy", "-O", "binary", "build/sync", "build/sync.bin")
    symbols = {}
    for line in subprocess.check_output(["nm", "build/sync"], text=True).splitlines():
        address, _, name = line.split()
        symbols[name] = int(address, 16)

    data = bytearray(styled.read_bytes())
    assert data.count(b"1.1.4") == 2
    data = data.replace(b"1.1.4", b"1.2.1")
    image = PE(data)
    for address, length, label in [
        (0xfc23, 7, "install"), (0x114a5, 9, "remove_hook"),
        (0x10897, 6, "gate"), (0x1096d, 9, "sample"),
        (0x109fe, 8, "save"), (0x10bd9, 9, "adjust"), (0x10ded, 6, "dispatch")
    ]:
        offset = image.offset(address)
        jump = b"\xe9" + struct.pack("<i", symbols[label] - address - 5)
        data[offset:offset + length] = jump.ljust(length, b"\x90")

    def put(offset, value):
        struct.pack_into("<I", data, offset, value)

    # Preserve the entire original writable area including the Settings globals.
    assert data[504:509] == b".data" and data[944:950] == b".tobii"
    assert struct.unpack_from("<I", data, 504 + 8)[0] == 0x2490
    put(504 + 8, 0x2568)
    put(944 + 8, 0x4000)
    put(944 + 16, 0x4000)
    optional = image.pe + 24
    put(optional + 56, 0x175000)
    put(optional + 4, struct.unpack_from("<I", data, optional + 4)[0] + 4096)
    code = (out / "sync.bin").read_bytes()
    assert len(code) <= 4096 and len(data) == 0x1d5c00
    data.extend(code.ljust(4096, b"\0"))
    image.checksum()
    digest = hashlib.sha256(data).hexdigest()
    if digest != EXPECTED:
        raise RuntimeError(f"Unexpected DLL SHA-256 {digest}")
    (out / "DirtTownTobii.dll").write_bytes(data)
    with zipfile.ZipFile(out / "DirtTownTobii.zip", "w", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("DirtTownTobii/DirtTownTobii.dll", data)
        for name in ("mod.toml", "DirtTownTobii.ini", "INSTRUCTIONS.txt"):
            archive.write(Path(name), "DirtTownTobii/" + name)
    print("Verified DirtTownTobii.dll", digest)


if __name__ == "__main__":
    main()
