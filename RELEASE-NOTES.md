# Dirt Town Tobii 1.1.3 — Escape-menu button fix

Fixes **Tobii overlapping Leave Site** in the Escape menu on Steam build
**27184849**. Tobii is appended after **Open Dumps Folder**, preserving the
positions of the game's buttons. Camera profiles and tracking logic are unchanged.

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
[README](https://github.com/testfax/DirtTownTobii/tree/v1.1.3#install-and-launch-through-steam).

## Validation

The reported screenshot shows the overlap in **1.1.2**. Targeted UI regression
and build results are recorded in
[Validation](https://github.com/testfax/DirtTownTobii/blob/v1.1.3/docs/VALIDATION.md).
Live post-fix game testing was not available; the earlier full-suite results
remain identified as 1.1.2 evidence.
