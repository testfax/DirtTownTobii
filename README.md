# Dirt Town Tobii 2.0.2

Windows x64 head tracking for Dirt Town vehicle cabs. The plugin accepts OpenTrack UDP on 127.0.0.1 port 4243 and FreeTrack shared memory. It selects the first live input. Existing bindings and the INI format are supported.

[Download DirtTownTobii-2.0.2.zip](https://github.com/testfax/DirtTownTobii/releases/download/v2.0.2/DirtTownTobii-2.0.2.zip) · [Release notes](https://github.com/testfax/DirtTownTobii/releases/tag/v2.0.2) · [Dirt Town Mod Loader](https://github.com/veilednet/DirtTownModLoader/releases)

## Cab gyro stabilization

With live tracking in first person, the camera uses your look direction before the machine adds pitch and roll. The horizon stays steady as the cab rocks. The view follows cab turns, mouse input, Look Behind and your head movement. The camera smooths vertical bumps within 6 cm of the seat height before applying your own lean. The cab itself can still move in the frame.

Small changes in head pitch and vertical lean are smoother between tracker updates. The pitch filter lets you reverse direction without having to clear another dead zone. Existing sensitivity, bindings and forward recentering still work.

**Cab gyro stabilization** defaults to on, including with older INI files. Compare the same stretch of rough ground with the switch on and off under **Settings → Tobii Eye Tracker 5 and 6 → Edit**. Leave the other settings unchanged. The switch is saved as `cab_gyro` in the INI's `[tracking]` section.

The log entry `Cab gyro ready` confirms that the game exposes a recognized camera layout. If the layout check fails, the mod keeps the game's usual cab motion and reports the failure. With tracking off or the signal lost, cab stabilization is inactive. The camera changes apply to the rendered view only.

## Install or upgrade

1. Close Dirt Town. Back up your existing Tobii folder outside the game's mods folder.
2. Use a Mod Loader release that recognizes your game build. For game ID `25c710534b58`, use Mod Loader 4.0.1 or a newer release that supports it.
3. Extract the player ZIP into the game's mods folder. Replace **both** files in `mods/DirtTownTobii/`. The updated `mod.toml` requests the camera event used for cab resets. Keep only one copy of the mod.
4. Keep your `DirtTownTobii.ini`. The ZIP contains only the DLL and manifest. Fresh installs can use the built-in defaults.
5. Start tracking in OpenTrack and launch the game through Steam. Open **Settings → Tobii Eye Tracker 5 and 6 → Edit** to adjust controls. Face the monitor when you enter first person.

| Default shortcut | Action |
| --- | --- |
| F6 | Center the tracker and restore the vehicle's forward cab view |
| Shift+F6 | Toggle tracking |

## Forward cab reset

With tracking enabled, entering first person resets your view once. This includes switching back from third person and moving into another vehicle's cab. Your current head position becomes neutral. The game restores the vehicle's default forward view, even if you previously looked sideways or up with the mouse. You can look around again immediately.

Press **F6** (or your saved recenter binding) or click **Re-center now** to repeat the reset. It waits for an occupied cab with the game in focus, the Tobii panel closed and Look Behind released. If the tracking feed drops out, the camera can still reset while the tracker waits for a fresh pose.

The **Auto Center** setting controls gradual posture correction. Turning it off leaves cab entry and manual resets active. Initial live tracking, switching input sources while enabled and optional recenter on focus can also reset the view.

Look for `Forward cab reset ready` in the log. The first successful reset logs `Restored the vehicle's default forward cab view.` If the camera event is unavailable or the game's reset logic fails verification, the mod reports it in Settings and keeps tracker-only recentering.

## What changes after a game update

The plugin checks the loaded game's code once at startup. It finds the renderer and cab functions by matching instruction patterns, verifies which functions call each other, and reads the game data offsets from those instructions. This lets compatible changes in addresses and layouts work without a new Tobii release. No signature scans run per frame.

- The loader decides whether native plugins can start. [Loader 4.0.0 skips them on unrecognized builds](https://github.com/veilednet/DirtTownModLoader/blob/v4.0.0/docs/GAME_VERSIONS.md). Check for a loader update first.
- If the core camera checks fail or give conflicting results, the game keeps its normal camera.
- Roll, multiplayer nameplate alignment and Settings have separate checks. If one fails, the remaining verified features can still run. With Settings unavailable, close the game and edit the INI. If nameplate sync is unavailable, labels may move out of alignment.
- A change to how the game passes camera data, draws the world or manages its UI may still require an update. Passing the scan cannot guarantee compatibility with an untested game build.

## Troubleshooting

If you already have 2.0.2, replace the two plugin files to get the gyro update. The startup line for this build includes `Cab gyro stabilization build`.

Check `mods/modloader.log` to see if the loader started the plugin. Copy `mods/DirtTownTobii/DirtTownTobii.log` before restarting. Look for `DirtTownTobii 2.0.2`, `Startup scan passed` and `Camera hook ready`. If a feature is unavailable, the log identifies its failed check. Include the Steam build number and relevant log lines in [a bug report](https://github.com/testfax/DirtTownTobii/issues).

## Build and test

The full DLL builds from C++20 source. No precompiled Tobii base DLL, game installation, Python packages or network access are needed for the build. Use Python 3.9+ and the x64 LLVM-MinGW toolchain with UCRT. The release was cross-compiled on Linux with LLVM-MinGW 20261202. For the portable tests install a native C++20 compiler such as GCC 14.

```sh
python3 build.py --toolchain /path/to/llvm-mingw/bin
python3 test.py --package
```

The build produces `build/DirtTownTobii.dll`, `build/DirtTownTobii-2.0.2.zip` and its SHA-256 checksum. The test runner also accepts local game executables as read-only data.

```sh
python3 test.py --package /path/to/Dec10/dirttown.exe /path/to/Dec13/dirttown.exe /path/to/25c710534b58/dirttown.exe
```

The resolver tests compare actual addresses on the three builds below, then move all mapped sections, change build IDs and field offsets, and introduce conflicting or damaged targets in memory. A different executable can be supplied for a diagnostic scan. It has no expected-address fixture. The tests never run or distribute the game.

| Steam build | Game ID | Offline check |
| --- | --- | --- |
| 27290801 | `5c25db8fe242` | Camera, cab gyro, forward reset, roll, Settings and nameplate targets verified |
| 27345207 | `3c3449b46d64` | Camera, cab gyro, forward reset, roll, Settings and nameplate targets verified |
| 27366926 | `25c710534b58` | Camera, cab gyro, forward reset, roll, Settings and nameplate targets verified |

These checks run offline. They cannot verify live Windows gameplay, Tobii hardware, Settings interaction or multiplayer visuals.

## Source

- [Startup resolver](src/camera_profile.cpp) and [UI signatures](src/ui_signatures.inc)
- [Cab stabilization](src/cab_gyro.hpp) and [motion tests](tests/gyro_tests.cpp)
- [Camera integration](src/camera_hook.cpp) and [single-use pose sharing](src/pose_cache.hpp)
- [Settings panel](src/native_menu.cpp) and [input configuration](src/app_settings.cpp)
- [Offline tests](tests) and [third-party notices](licenses)

The tracking and controls code comes from this project's [1.1.4 source](https://github.com/testfax/DirtTownTobii/tree/v1.1.4), with the later Settings row and nameplate behavior implemented in C++. The loader API header comes from [Mod Loader 4.0.0](https://github.com/veilednet/DirtTownModLoader/tree/v4.0.0/sdk). See [LICENSE.txt](LICENSE.txt).
