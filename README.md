# Dirt Town Tobii 1.2.2

Windows x64 • December 13, 2026 • Steam 27345207 • Dirt Town 0.2.0 • `3c3449b46d64`

## Install

Use a compatible Dirt Town Mod Loader. Version 4.0.0 recognizes this build.
The manifest retains the plugin's existing minimum API requirement. An older
loader may lack support for the game update.

1. Close Dirt Town and back up your installed Tobii folder outside the game directory.
2. Extract the player ZIP into the game's `mods` directory. Merge the
   `DirtTownTobii` folder and replace **both** `DirtTownTobii.dll` and `mod.toml`.
3. Leave your existing `DirtTownTobii.ini` in place. A sample is provided here
   for a fresh installation. Keep a single active copy of the mod.
4. Start the game through Steam. Open **Settings → Tobii Eye Tracker 5 and 6 → Edit**.
   F6 recenters and Shift+F6 toggles tracking with the default bindings.

The release ZIP leaves custom settings untouched. Installing the DLL alone
with the old manifest can cause Mod Loader 4.0.0 to skip the plugin.

## Build from the supplied source

This is the project's Python and GNU x86-64 assembly build. It uses the same
precompiled Windows base as the 1.2.1 repository. The included
`DirtTownTobii.previous.dll` supplies the existing tracking receiver, filtering,
input, drawing and other native code. Keep that build input outside the mods
directory. Rebuilding the base's original C++ code is outside this source tree.

On x86-64 Linux or WSL with Python 3.9+ and GNU binutils, open this folder and run

```sh
python3 build.py
python3 test.py
```

Outputs are `build/DirtTownTobii.dll` and `build/DirtTownTobii.zip`.
The build verifies the base, intermediate and final file hashes. When intentionally
changing the output, update the reference digest in build.py after reviewing the
changes and rerunning validation. The game executable is unnecessary for a build.

The optional native tests require a C compiler driver such as GCC and a local
copy of the Windows executable. Supply the previous executable as an optional
second argument for a rejection test.

```sh
python3 test.py "/path/to/Dec13/dirttown.exe" "/path/to/Dec10/dirttown.exe"
```

The test runner uses the EXEs as read-only input data. It compiles the assembly
with local test callbacks to check profile selection and pose sharing. The UI
tests read the signature table and destinations from the finished DLL.
Live Windows gameplay, Tobii hardware input and multiplayer rendering still
require testing.

## Changes in this release

- Retargeted the camera, projection, view and seat checks to the December 13
  executable. The new profile checks 18 values before use.
- Updated 23 UI function signatures, two menu calls and the Settings header.
  The UI checks the executable's SHA-256 and the native drawing targets.
- Updated the multiplayer nameplate function, camera field and simulation tick.
  The world draw can reuse a pose once for the same camera, simulation and tick.
- Updated the mod manifest, startup log, INI template and Windows version resource.
  OpenTrack UDP on port 4243, FreeTrack and saved binding formats remain unchanged.

## Source layout

| File | Purpose |
| --- | --- |
| build.py | Assemble, link, build the Windows DLL and package the release |
| profile_27345207.py | December 13 game targets, data fields, signatures and UI updates |
| profile.s | Camera profile selection and native UI identity check |
| sync.s and link.ld | World and nameplate pose sharing, native callback addresses |
| settings.py and tobii_native_style.s | PE helpers and the existing native Settings row |
| version_info.py | File and product version metadata |
| test.py and test_native.s | Offline package, executable and native assembly tests |

## Troubleshooting

Look in `mods/modloader.log` for the detected game ID and loaded DLL. Copy
`mods/DirtTownTobii/DirtTownTobii.log` before restarting. The startup line should
identify 1.2.2. Look for `Camera hook ready` and
`Multiplayer nameplate camera sync enabled (27345207)`.
If the Settings row is missing, check the logged executable identity and UI
signature status. Do not force this profile onto an unverified game build.

## File identities

- Base DLL SHA-256 `c45e3d4d780c544342295dbe5feff826b149b2239d45da552ee22cd17d5df1be`
- December 13 EXE SHA-256 `7591b6ba38a780c349a2e4f73e5a85c415ec5369a78e1aa24fbd988fd9fdc481`
- Release DLL SHA-256 `7bc96871f50c56f183883cb675c9ae202afa0b9a2b8a7d2ae882abecd556c978`
