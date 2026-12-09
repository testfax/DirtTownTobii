#!/usr/bin/env python3
"""Build Windows x64 binaries on Linux with a local MinGW-compatible toolchain."""
import argparse
import concurrent.futures
from pathlib import Path
import shutil
import subprocess

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--toolchain', required=True, help='Directory containing x86_64-w64-mingw32-gcc/g++/objdump')
    parser.add_argument('--output', default='bin')
    parser.add_argument('--tests', action='store_true', help='Cross-compile Windows test executables (does not run them)')
    args = parser.parse_args()
    root = Path(__file__).resolve().parent
    output = Path(args.output)
    if not output.is_absolute(): output = root / output
    output.mkdir(parents=True, exist_ok=True)
    object_dir = output / 'objects'
    object_dir.mkdir(exist_ok=True)
    bin_dir = Path(args.toolchain).resolve()
    cc = str(bin_dir / 'x86_64-w64-mingw32-gcc')
    cxx = str(bin_dir / 'x86_64-w64-mingw32-g++')
    mh = root / 'third_party/minhook'
    src = root / 'src'
    includes = [f'-I{src}', f'-I{mh / "include"}', f'-I{mh / "src"}', f'-I{mh / "src/hde"}']
    c_sources = [mh / ('src/' + name) for name in ['buffer.c', 'hook.c', 'trampoline.c', 'hde/hde64.c']]
    def compile_c(source):
        obj = object_dir / (source.stem + '.o')
        subprocess.run([cc, '-c', '-O2', '-std=c11', '-D_WIN32_WINNT=0x0A00', *includes, str(source), '-o', str(obj)], check=True)
        return str(obj)
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        objects = list(pool.map(compile_c, c_sources))
    common = ['-O2', '-std=c++20', '-static', '-Wall', '-Wextra', '-D_WIN32_WINNT=0x0A00']
    sources = [str(src / name) for name in ['main.cpp', 'tracking.cpp', 'tracking_input.cpp', 'freetrack_input.cpp', 'camera_hook.cpp', 'camera_profile.cpp', 'native_menu.cpp', 'native_ui_profile.cpp', 'hotkeys.cpp', 'app_settings.cpp', 'async_input.cpp', 'async_log.cpp']]
    dll = output / 'DirtTownTobii.dll'
    exe = output / 'DirtTownTobii.exe'
    subprocess.run([cxx, *common, '-shared', *includes, *sources, *objects, '-lws2_32', '-lbcrypt', '-luser32', '-ldinput8', '-ldxguid', '-o', str(dll)], check=True)
    subprocess.run([cxx, *common, '-municode', str(src / 'launcher.cpp'), '-lshell32', '-ladvapi32', '-luser32', '-lcomdlg32', '-o', str(exe)], check=True)
    if (root / 'DirtTownTobii.ini').exists(): shutil.copy2(root / 'DirtTownTobii.ini', output / 'DirtTownTobii.ini')
    for file in [dll, exe]:
        imports = subprocess.check_output([str(bin_dir / 'x86_64-w64-mingw32-objdump'), '-p', str(file)], text=True)
        names = [line.strip() for line in imports.splitlines() if 'DLL Name:' in line]
        if any(any(runtime in name.lower() for runtime in ['libc++', 'libwinpthread', 'libstdc++', 'libgcc_s']) for name in names):
            raise RuntimeError(f'{file.name} has an unbundled compiler runtime dependency')
        print(f'BUILT {file} ({file.stat().st_size} bytes)')
        print('\n'.join(names))
        (output / (file.name + '.imports.txt')).write_text(imports)
    if args.tests:
        subprocess.run([cxx, *common, *includes, str(root / 'tests/steam_build_tests.cpp'), '-o', str(output / 'steam-build-tests.exe')], check=True)
        subprocess.run([cxx, *common, *includes, str(root / 'tests/launcher_session_tests.cpp'), '-o', str(output / 'launcher-session-tests.exe')], check=True)
        subprocess.run([cxx, *common, *includes, str(root / 'tests/launcher_options_tests.cpp'), '-lshell32', '-o', str(output / 'launcher-options-tests.exe')], check=True)
        subprocess.run([cxx, *common, *includes, str(root / 'tests/freetrack_tests.cpp'), str(src / 'freetrack_input.cpp'), str(src / 'tracking_input.cpp'), str(src / 'tracking.cpp'), '-lws2_32', '-o', str(output / 'freetrack-tests.exe')], check=True)
        subprocess.run([cxx, *common, *includes, str(root / 'tests/tracking_input_tests.cpp'), str(src / 'tracking_input.cpp'), str(src / 'freetrack_input.cpp'), str(src / 'tracking.cpp'), '-lws2_32', '-o', str(output / 'tracking-input-tests.exe')], check=True)
        subprocess.run([cxx, *common, *includes, str(root / 'tests/tracking_tests.cpp'), str(src / 'tracking.cpp'), '-lws2_32', '-o', str(output / 'tracking-tests.exe')], check=True)
        subprocess.run([cxx, *common, *includes, str(root / 'tests/integration_tests.cpp'), str(src / 'tracking.cpp'), '-lws2_32', '-o', str(output / 'integration-tests.exe')], check=True)
        if (root / 'tests/camera_tests.cpp').exists():
            subprocess.run([cxx, *common, *includes, str(root / 'tests/camera_tests.cpp'), str(src / 'camera_profile.cpp'), '-o', str(output / 'camera-tests.exe')], check=True)
        subprocess.run([cxx, *common, *includes, str(root / 'tests/native_ui_tests.cpp'), str(src / 'native_ui_profile.cpp'), '-o', str(output / 'native-ui-tests.exe')], check=True)
        subprocess.run([cxx, *common, *includes, str(root / 'tests/hotkeys_tests.cpp'), str(src / 'hotkeys.cpp'), '-ldinput8', '-ldxguid', '-luser32', '-o', str(output / 'hotkeys-tests.exe')], check=True)
        subprocess.run([cxx, *common, *includes, str(root / 'tests/settings_tests.cpp'), str(src / 'hotkeys.cpp'), str(src / 'app_settings.cpp'), '-ldinput8', '-ldxguid', '-luser32', '-o', str(output / 'settings-tests.exe')], check=True)
        subprocess.run([cxx, *common, *includes, str(root / 'tests/tracking_clock_tests.cpp'), '-o', str(output / 'tracking-clock-tests.exe')], check=True)
        subprocess.run([cxx, *common, *includes, str(root / 'tests/async_input_tests.cpp'), str(src / 'async_input.cpp'), str(src / 'hotkeys.cpp'), '-ldinput8', '-ldxguid', '-luser32', '-o', str(output / 'async-input-tests.exe')], check=True)
        print('Cross-compiled test executables; execution requires Windows or Wine.')

if __name__ == '__main__':
    main()
