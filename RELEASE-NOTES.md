# Dirt Town Tobii 1.1.4 — Game build number in the log

Adds `Game build: <number>` to **DirtTownTobii.log** before initialization
checks, so the installed build is recorded before a tracking or camera failure.
The number comes from the Steam appmanifest matched to the running game's
installation. If it cannot be read, the line is `Game build: unknown`.

## Update your existing copy

1. Close Dirt Town and the launcher.
2. Copy your **DirtTownTobii.ini** somewhere safe.
3. Extract **DirtTownTobii.zip** into the same mod folder, replacing the files.
4. Copy your saved INI back before launching.

Keep the existing Steam Launch Option if the EXE path has not changed, then
use your usual OpenTrack profile and Steam game icon.

[Setup instructions](https://github.com/testfax/DirtTownTobii/tree/v1.1.4#install-and-launch-through-steam)
· [Validation record](https://github.com/testfax/DirtTownTobii/blob/v1.1.4/docs/VALIDATION.md)
