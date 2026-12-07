# Dirt Town Tobii 1.1.1 — Keep Steam game startup independent of tracking

**Steam starts Dirt Town before the launcher attempts optional tracking.** A
missing tracking DLL, loading failure or incompatible camera code is logged
without a blocking mod-error popup, and the game continues with its normal
camera. The launcher still waits for the game to exit and returns its exit code.

## Download and set up Steam

Download **DirtTownTobii.zip** from this release's Assets. Extract the complete
ZIP into a **new folder**, preserving your older working copy, for example:

```text
C:\Users\YOURNAME\Documents\DirtTownTobii-1.1.1
```

The EXE, DLL and default INI are directly inside the ZIP; no build or second
ZIP is required. To use your custom mod settings and bindings, optionally
**copy** the older folder's `DirtTownTobii.ini` into the new folder. Leave the
original file in its original folder.

In **Steam → Dirt Town → Properties → General → Launch Options**, replace
the previous launch-option text with:

```text
"C:\Users\YOURNAME\Documents\DirtTownTobii-1.1.1\DirtTownTobii.exe" %command%
```

Replace `YOURNAME` and the folder path with the extracted EXE's actual location.
Keep the quotation marks and `%command%`. Start your current OpenTrack profile,
then use Steam's Play button or your usual Steam Dirt Town desktop icon.

## Compatibility changes

- Remove the old complete-executable SHA-256 gate before game creation in the
  launcher and before camera resolution in the DLL. A Steam update changing
  that file hash no longer blocks launching or automatically rejects tracking.
- Keep the runtime PE checks, masked camera-function fingerprints and required
  call relationships. If camera validation fails, tracking stays unavailable
  and Dirt Town remains running.
- Keep the optional native settings UI limited to its original known executable
  profile from build **27140130**. It uses fixed RVAs and is not enabled on an
  unknown profile merely because camera validation passed.
- On another profile, camera tracking and saved keyboard/joystick bindings can
  still work when camera validation succeeds. The native Tobii menu and Ctrl+F8
  panel remain disabled; **close the game and edit the mod INI** to change
  settings in that case.
- Retain both OpenTrack UDP and FreeTrack inputs, roll, leaning, the existing
  binding format, tracking defaults and legacy defaults migration.

The launcher retains Steam's supplied game arguments, working directory and
environment. An invalid executable path or an actual Windows failure to create
the game process still needs correcting; optional tracking errors are handled
after the game has started.

## Logs and switching copies

Check these files in the new release folder when tracking is unavailable:

- **DirtTownTobii-launcher.log** — game launch and optional mod-startup status.
- **DirtTownTobii.log** — camera compatibility, native UI and tracking status.

Close Dirt Town fully before switching mod copies. To return to an older
standalone launcher, clear the 1.1.1 command from Steam's Launch Options first;
otherwise the older launcher may ask Steam to start this version again. Your
original mod folder needs no restoration. Both copies use the same normal
game installation and game saves/settings.

## Verification boundary

The testing user confirmed the **1.1.0 Steam workflow** on December 6, 2026,
before the reported game update. **No updated game executable was supplied**
for 1.1.1, so that updated build's tracking behavior has not been verified here.
Removing the full-file hash gate does not establish compatibility with every
future update; the camera resolver still has to accept the actual game code.

Release-specific build and test evidence is recorded in
[Validation](https://github.com/testfax/DirtTownTobii/blob/v1.1.1/docs/VALIDATION.md)
and its versioned build receipt. The
[README](https://github.com/testfax/DirtTownTobii/tree/v1.1.1#readme) contains the
current Steam setup, tracking configuration and INI/panel behavior.
