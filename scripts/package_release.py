#!/usr/bin/env python3
"""Refresh root binaries and create the flat, app-only Windows download."""
import argparse
import hashlib
from pathlib import Path
import shutil
import zipfile


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binaries', default='.', help='Built EXE/DLL directory, relative to the repository')
    args = parser.parse_args()
    binaries = Path(args.binaries)
    if not binaries.is_absolute():
        binaries = root / binaries

    payload = {}
    for name in ('DirtTownTobii.exe', 'DirtTownTobii.dll'):
        source = binaries / name
        data = source.read_bytes()
        if len(data) < 64 or data[:2] != b'MZ':
            raise ValueError(f'{source} is not a Windows binary')
        pe = int.from_bytes(data[60:64], 'little')
        if (data[pe:pe + 4] != b'PE\0\0' or
                data[pe + 4:pe + 6] != b'\x64\x86' or
                data[pe + 24:pe + 26] != b'\x0b\x02'):
            raise ValueError(f'{source} is not a Windows x64 PE32+ binary')
        payload[name] = data

    for name in ('DirtTownTobii.ini', 'START-HERE.txt', 'README.md', 'RELEASE-NOTES.md',
                 'setup/InstallOpenTrackProfile.bat', 'setup/InstallOpenTrackProfile.ps1',
                 'setup/InstallGameHubProfile.bat',
                 'setup/profiles/DirtTownTobii.ini', 'setup/profiles/DirtTownTobii-GameHub.ini',
                 'docs/TRACKING_SETUP.md', 'docs/VALIDATION.md', 'docs/TECHNICAL_NOTES.md',
                 'docs/CAMERA_IMPLEMENTATION.md', 'docs/BUILD_RECEIPT.json'):
        payload[name] = (root / name).read_bytes()
    for file in sorted((root / 'licenses').glob('*.txt')):
        payload['licenses/' + file.name] = file.read_bytes()
    payload['licenses/DirtTownTobii-LICENSE.txt'] = (root / 'LICENSE.txt').read_bytes()

    digest = lambda data: hashlib.sha256(data).hexdigest()
    payload['SHA256SUMS.txt'] = ''.join(
        f'{digest(data)}  {name}\n' for name, data in sorted(payload.items())
    ).encode('utf-8')
    output = root / 'downloads' / 'DirtTownTobii.zip'
    output.parent.mkdir(exist_ok=True)
    temporary = output.with_suffix('.zip.tmp')
    with zipfile.ZipFile(temporary, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for name, data in sorted(payload.items()):
            archive.writestr(name, data)
    with zipfile.ZipFile(temporary) as archive:
        if archive.testzip() is not None:
            raise RuntimeError('Archive integrity check failed')
        for name, data in payload.items():
            if archive.read(name) != data:
                raise RuntimeError(f'Packaged bytes do not match: {name}')
    for name in ('DirtTownTobii.exe', 'DirtTownTobii.dll'):
        if (binaries / name).resolve() != (root / name).resolve():
            shutil.copyfile(binaries / name, root / name)
    temporary.replace(output)
    output.with_suffix('.zip.sha256').write_text(
        digest(output.read_bytes()) + '  DirtTownTobii.zip\n', encoding='utf-8')
    print(f'Packaged {len(payload)} files: {output}')
    print('Extract into a separate folder, configure the Steam Launch Option in START-HERE.txt, then use Steam Play.')


if __name__ == '__main__':
    main()
