# Dirt Town Tobii 1.1.2 — Camera and Tobii panel update

Adds camera and native Tobii panel profiles for **Steam build 27184849**, while
retaining **27140130**. This updates the camera state offsets, function/call
checks and native UI/cursor addresses needed after the game update.

## Update your existing copy

1. Close Dirt Town and the launcher.
2. Copy your **DirtTownTobii.ini** somewhere safe.
3. Extract **DirtTownTobii.zip** from this release into the same mod folder,
   replacing the files.
4. Copy your saved INI back before launching.

Keep the existing Steam Launch Option if the EXE path has not changed. Start
your usual OpenTrack profile and launch with **Steam Play or your normal game
icon**. Open **Esc → Tobii** or **Ctrl+F8** for the panel. Tracking settings,
bindings and OpenTrack profiles are unchanged.

For a new installation or a separate copy, follow the
[README](https://github.com/testfax/DirtTownTobii/tree/v1.1.2#install-and-launch-through-steam).

## Compatibility and validation

The new profiles use upstream camera and native UI research. Runtime checks
still apply. Optional tracking failures leave the game running and write to
**DirtTownTobii-launcher.log** or **DirtTownTobii.log** in the mod folder.

Live Windows game/tracker testing was not available. Build and test results,
profile sources and remaining limits are recorded in
[Validation](https://github.com/testfax/DirtTownTobii/blob/v1.1.2/docs/VALIDATION.md).
