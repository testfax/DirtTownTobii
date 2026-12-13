"""Windows x64 game profile for Dirt Town 0.2.0, public 2026-12-13.

All game addresses in this file are image-relative (RVAs). The executable
is only needed for the optional validation run, never as a build input.
"""
import hashlib
import struct

VERSION = '1.2.2'
STEAM = '27345207'
ID = '3c3449b46d64'
EXE_SHA256 = '7591b6ba38a780c349a2e4f73e5a85c415ec5369a78e1aa24fbd988fd9fdc481'
IMAGE_SIZE = 0x21FB000
ID_RVA = 0x1D0A6B9
MODE, PLAYER, SEAT = 0x34A00, 0x154F0, 0x154EC
TICK, CAMERA = 0x16D44, 0x34EC0
WORLD, VIEW, ROLL_A, ROLL_B = 0xC5B460, 0xE6150, 0x13D6EA0, 0x13D6F60
WORLD_CALLS = (0x980162, 0x8E7870)
CAB_HELPERS = (0xCE6220, 0xCB9FA0)
GENERAL_CALL, GENERAL_HEADER = 0x12D917F, 0x12DDB40
NAME_CALL, NAME_DRAW = 0x918B6D, 0x12742B0
IMGUI_RENDER = 0x1802BB0

# Each entry is the previous RVA, the Dec 13 RVA and the new signature.
# Order is fixed by the native menu's 24-byte Target structure. The last
# two are menu button calls, the first 23 are functions.
UI = (
    (0x128D730, 0x1302BF0, "4157415641554154"),
    (0x175A600, 0x17CF5C0, "488b1521139e0048"),
    (0x1751620, 0x17C65E0, "488b0501a39e004883c030c3"),
    (0x1755090, 0x17CA050, "488b0591689e00488b09"),
    (0x17550D0, 0x17CA090, "488b0551689e00488b09"),
    (0x177C050, 0x17F1010, "4157415641554154"),
    (0x1788970, 0x17FD930, "5756534883ec3048"),
    (0x178BB90, 0x1800B50, "4154555756534883"),
    (0x1788E00, 0x17FDDC0, "5756534881eca000"),
    (0x128B780, 0x1300C40, "534883ec20830554"),
    (0x128C640, 0x1301B00, "4883ec28803900c6"),
    (0x1289BC0, 0x12FEDE0, "8b05bae6c80085c0"),
    (0x12680B0, 0x12DD8B0, "4156415541545557"),
    (0x128E190, 0x1303650, "4157415641554154"),
    (0x1267E10, 0x12DD610, "534883ec504889d3"),
    (0x1267F00, 0x12DD700, "4154555756534883"),
    (0x1755290, 0x17CA250, "488b0591669e0048"),
    (0x17552F0, 0x17CA2B0, "488b0531669e00f3"),
    (0x175A6D0, 0x17CF690, "488b0551129e0048"),
    (0x175A6F0, 0x17CF6B0, "488b0531129e0048"),
    (0x175B230, 0x17D01F0, "488b15f1069e0048"),
    (0x17EA9D0, 0x185F990, "4883ec38488b0555"),
    (0x17B4720, 0x18296E0, "534883ec304889cb"),
    (0x12257DB, 0x129580A, "e8e1d3060084c07408"),
    (0x11FA6FC, 0x1266B3C, "e8afc0090084c074a2"),
)


def u32(n):
    return struct.pack('<I', n)


def relative_call(site, target):
    return b'\xe8' + struct.pack('<i', target - site - 5)


def word(b):
    return int.from_bytes(b, 'little')


# Check live code and fields before enabling the camera. The UI and
# nameplate features validate their own sites separately.
CHECKS = (
    (0xd0, u32(IMAGE_SIZE)),
    (ID_RVA, ID[:8].encode()), (ID_RVA + 8, ID[8:].encode()),
    (WORLD, bytes.fromhex('4157b84820000041')),
    (WORLD_CALLS[0], relative_call(WORLD_CALLS[0], WORLD) + bytes.fromhex('90c5f8')),
    (WORLD_CALLS[1], relative_call(WORLD_CALLS[1], WORLD) + bytes.fromhex('904881')),
    (VIEW, bytes.fromhex('56534881ecc80000')),
    (ROLL_A, bytes.fromhex('4883ec284885c974')),
    (ROLL_B, bytes.fromhex('4883ec284885c974')),
    (ROLL_A + 44, bytes.fromhex('488b801801000048')),
    (ROLL_B + 44, bytes.fromhex('488b802001000048')),
    (CAB_HELPERS[0], bytes.fromhex('534883ec304989ca')),
    (CAB_HELPERS[1], bytes.fromhex('4883ec384989ca83')),
    (0x90FC3C, u32(MODE)), (0x90F93B, u32(PLAYER)), (0x912BE2, u32(SEAT)),
    (0x9098BB, u32(CAMERA)), (0x90BFB5, u32(TICK)),
)
CAMERA_PROFILE = (3, MODE, PLAYER, SEAT, WORLD, VIEW, ROLL_A, ROLL_B,
                  0, WORLD_CALLS[0] + 5, WORLD_CALLS[1] + 5)
NAME_SIGNATURE = relative_call(NAME_CALL, NAME_DRAW) + bytes.fromhex("488b9c")


def assembler_inputs(out):
    constants = {
        'PLATE_RETURN': NAME_CALL + 5, 'PLATE_CALL': NAME_CALL,
        'PLATE_DRAW': NAME_DRAW, 'PLATE_CODE': word(NAME_SIGNATURE),
        'CAMERA_FIELD': CAMERA, 'TICK_FIELD': TICK,
    }
    lines = [f'.equ {k}, {v:#x}' for k, v in constants.items()]
    (out / 'offsets.inc').write_text('\n'.join(lines) + '\n')
    lines = []
    for rva, value in CHECKS:
        if len(value) == 8:
            lines += [f'movabs r10, {word(value):#x}',
                      f'cmp qword ptr [r8+{rva:#x}], r10']
        else:
            assert len(value) == 4
            lines.append(f'cmp dword ptr [r8+{rva:#x}], {word(value):#x}')
        lines.append('jne reject_profile')
    for i, n in enumerate(CAMERA_PROFILE):
        lines.append(f'mov dword ptr [rcx+{i * 4}], {n:#x}')
    (out / 'camera.inc').write_text('\n'.join(lines) + '\n')
    (out / 'identity.inc').write_text(
        f'exe_digest: .asciz "{EXE_SHA256}"\nsteam_label: .asciz "{STEAM}"\n')


def patch_native(image, symbols):
    # The original fast path precedes the stock resolver for older versions.
    # Keep its fallback entry intact. Use only RIP-relative code references.
    def replace_block(start, stop, expected_sha, value):
        old = image.read(start, stop-start)
        assert hashlib.sha256(old).hexdigest() == expected_sha
        image.replace(start, old, value.ljust(len(old), b'\x90'))

    def jump(src, name):
        return b'\xe9' + struct.pack('<i', symbols[name] - src - 5)

    replace_block(0x171200, 0x1712da,
        '1a3675996be45ba6f85a48a9473d62aaa3b0ec23c60ef9908b113b2f2d0c3369',
        jump(0x171200, 'resolve_dec13'))
    image.replace(0xf6c9, bytes.fromhex('48 8d 15 66 1e 0b 00'),
                  jump(0xf6c9, 'identify_ui') + b'\x90\x90')
    for place, old in [(0xfc3a, '488d1589190b00'), (0x16b09, '488d0da1c60a00')]:
        instr = bytes.fromhex(old)
        image.replace(place, instr, instr[:3] + struct.pack('<i', symbols['steam_label'] - place - 7))

    # Seat helpers used by the cockpit eligibility checks.
    for site, old, new in [(0x171527, 0xc7e810, CAB_HELPERS[0]),
                            (0x171543, 0xc51e00, CAB_HELPERS[1])]:
        image.replace(site, u32(old), u32(new))

    records = bytearray()
    for i, (old, new, signature) in enumerate(UI):
        sig = bytes.fromhex(signature)
        previous, _, size = struct.unpack('<I12sQ', image.read(0x171a08+24*i, 24))
        assert previous == old and len(sig) == size
        records.extend(struct.pack('<I12sQ', new, sig, size))
    replace_block(0x171a08, 0x171c60,
        'e8bc3676a821bbd83b3486cf93539d130d74da330c081cfce5f4a3bce36023e1',
        bytes(records))

    # Keep both the ModLoader API path and native header fallback on
    # the same verified GENERAL call and return address.
    for site, old, new in [
        (0x171d3a, 0x12638cf, GENERAL_CALL),
        (0x171d68, 0x12638d4, GENERAL_CALL + 5),
        (0x171d7b, 0x12638cf, GENERAL_CALL),
        (0x171d81, 0x1268340, GENERAL_HEADER),
        (0x17203e, 0x1268340, GENERAL_HEADER),
        (0x172058, 0x12638d4, GENERAL_CALL + 5),
    ]:
        image.replace(site, u32(old), u32(new))
    image.replace(0x171d41, bytes.fromhex('e86c4a00'),
                  relative_call(GENERAL_CALL, GENERAL_HEADER)[:4])
