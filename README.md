# Dirt Town Tobii 1.2.1

Head tracking for Windows x64, Dirt Town 0.2.0, Steam build 27290801 and Mod Loader 2.4.0.

Use **Settings → Tobii Eye Tracker 5 and 6 → Edit** to configure tracking. F6 recenters the view and Shift+F6 toggles tracking by default. Back up your INI before updating.

## Build

Run `python3 build.py` on x86-64 Linux or WSL with Python 3 and GNU binutils installed. The script produces `build/DirtTownTobii.dll` and `build/DirtTownTobii.zip`. Extract the ZIP into the game's mods folder. Keep the build input DLL out of your mods folder.

This is the Python and x64 assembly source for a binary patch. It requires the included `DirtTownTobii.previous.dll`. The [earlier C++ project](https://github.com/testfax/DirtTownTobii/tree/6d79f0b239e2060a77692ada1c7db9881d4fab16) is available in Git history.

- `settings.py` and `tobii_native_style.s` reproduce the native Settings row.
- `sync.s` and `link.ld` share a tracking sample between the multiplayer nameplates and the world camera. The log identifies this revision as “test 2”.
- `build.py` checks the input, applies both patches, updates the version and verifies the output DLL.

Expected DLL SHA-256 is `30c5616ef93dfd59cf53a2eed26786a196dbed1582628b472f22a5ca353dea31`.

The DLL has passed a reproducible build check. Live multiplayer alignment still needs verification. If the log reports a missing renderer fingerprint, the camera hook did not start. Save the log before restarting.
