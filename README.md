# Dirt Town Tobii 1.1.1

Head tracking for **Dirt Town on Windows x64**, launched through the game's
existing **Steam Play button or Steam desktop icon**. Includes yaw, pitch,
roll, cockpit position offsets and saved keyboard, extra mouse-button and
joystick bindings. The in-game settings panel is available when the original
native UI profile is verified.

**[Download DirtTownTobii.zip](https://github.com/testfax/DirtTownTobii/releases/download/v1.1.1/DirtTownTobii.zip)** ·
[Release notes](https://github.com/testfax/DirtTownTobii/releases/tag/v1.1.1) ·
[Repository download](https://github.com/testfax/DirtTownTobii/raw/refs/heads/master/downloads/DirtTownTobii.zip)

The ZIP contains the ready-to-run EXE, DLL and default INI at its top level.
Extract it once; no build or second ZIP is required. This release targets the
full Windows x64 Steam game. **Game startup no longer requires the old game
executable hash.** Tracking is optional and is enabled only when its camera
compatibility checks pass.

## Install and launch through Steam

1. **Close Dirt Town and any open mod launcher windows.**
2. Extract the complete ZIP into a **new folder**, for example:

   ```text
   C:\Users\YOURNAME\Documents\DirtTownTobii-1.1.1
   ```

   Replace `YOURNAME` with your Windows account folder name. Keep
   `DirtTownTobii.exe`, `DirtTownTobii.dll` and `DirtTownTobii.ini` together in
   that folder. If you have a working older copy, leave its folder in place.
3. To carry over your custom mod settings and bindings, **copy** the older
   folder's `DirtTownTobii.ini` into the new folder, replacing only the new
   folder's supplied INI. This is optional; the supplied file uses the defaults
   listed below. Leave the original settings file in its original folder.
4. In Steam, open **Library → Dirt Town → Properties → General → Launch Options**.
   Replace the existing launch-option text with this one line:

   ```text
   "C:\Users\YOURNAME\Documents\DirtTownTobii-1.1.1\DirtTownTobii.exe" %command%
   ```

   Replace `YOURNAME` and the folder path with the actual location of your
   extracted EXE. Keep the quotation marks and the final `%command%` exactly
   as shown. If you move the mod folder later, update this path too.
5. Start your tracking software and **click Start in OpenTrack**. Keep your
   already working OpenTrack profile; either supported output below works.
6. Launch Dirt Town with **Steam's Play button or your usual Steam game icon**.
   The launcher starts the game first, then attempts to enable tracking. A
   missing DLL, mod-loading failure or incompatible camera code is logged and
   leaves the game running without tracking; no blocking mod-error popup is
   shown. The launcher minimizes and closes automatically when the game exits.
7. When tracking is available, enter a vehicle's first-person cab, hold your
   head upright facing forward, and press your recenter binding (**F9** by
   default). Check the logs below if tracking is unavailable.

These are the current startup instructions for 1.1.1. The Steam command above
replaces the earlier CMD/REM launch strings and manual launcher startup steps.
No separate shortcut or game-launch batch file is needed.

The release folder has its own mod INI and logs. It still starts your normal
Dirt Town installation and uses that game's normal saves and settings.

## Game updates and tracking availability

Version 1.1.1 separates starting the game from enabling the mod. Steam's game
command is launched before optional tracking checks, so a changed game hash or
unavailable tracking DLL does not hold up game startup. An invalid executable
path or a Windows failure to create the game process still needs correcting.

Camera loading retains its PE structure checks, masked function fingerprints
and call-relationship checks. If those checks reject an updated game, Dirt Town
continues with its normal camera and the reason is logged. Removing the whole-file
hash gate is not a guarantee that tracking works with every update.

The optional native **Tobii settings panel** still requires the known original
UI profile from build **27140130**. On another build, camera tracking and your
saved keyboard/joystick bindings can remain available if the camera checks pass,
but the menu entry and Ctrl+F8 panel stay disabled. **Close the game and edit this
folder's INI** to change settings in that case.

No copy of the user's newly updated game executable was supplied for this
release, so that specific update's tracking behavior has not been verified here.

## Tracking connection

Keep a working OpenTrack profile. Both of these outputs are accepted:

| Setup | Tracking software | OpenTrack Input | OpenTrack Output |
|---|---|---|---|
| Native Tobii input | Tobii Experience | Tobii Eye Tracker | UDP over network → `127.0.0.1:4243` |
| Game Hub connection | Tobii Game Hub | UDP over network | freetrack 2.0 Enhanced |

For Game Hub input, the supplied profile listens on UDP **4242**; that port
must match Game Hub's destination. FreeTrack output then carries the pose from
OpenTrack to the mod. The mod selects the active UDP or FreeTrack source
automatically, and both feed the same yaw, pitch, roll and position controls.

OpenTrack's **Raw tracker data** and **Game data** should change when you move.
The **NO VIDEO** display is normal for these inputs. For first-time setup,
Tracker 6/Game Hub details, profile locations and tuning, see
[Tracking setup](docs/TRACKING_SETUP.md). An existing working profile does not
need to be reinstalled.

## In-game controls

When the original native UI profile is verified, press **Esc → Tobii**, beside
**Settings**, or **Ctrl+F8**. The main menu has the same entry. These are mod
controls in a separate panel; they are not rows in **Controls → CAMERA**. If the
mouse remains captured, open **Esc** before using the panel.

On another game build, the panel is intentionally disabled. If camera validation
succeeds, the existing saved bindings below still work. Close the game before
editing `DirtTownTobii.ini` to change gains or bindings without the panel.

| Action | Default |
|---|---|
| Enable Head Tracking (Toggle) | F10 |
| Re-center Head Tracking Device | F9 |
| Head Tracking (Hold) | Unbound |
| Open Tobii Controls, when the native UI is available | Ctrl+F8 |

When the panel is available, click **Bind**, release controls already held, then
press the keyboard chord,
extra mouse button, joystick button or hat direction you want. **Esc** cancels;
**Clear** removes a binding. Duplicate bindings between mod actions are
rejected. Left-click remains reserved for operating the panel during capture.
**Hold** temporarily enables tracking when the persistent toggle is off.

Joystick bindings identify the device by its instance GUID, so the same button
number on two sticks is treated separately. The mod reads devices
nonexclusively and does not change game, VIRPIL, vJoy or Gremlin assignments.
Use the pause menu and a free control while capturing a binding, since an
existing game action can also respond to that button.

## Sensitivity and defaults

When the panel is available, changes apply immediately and save to this mod's
INI. Its numeric controls include fine and large steps; for yaw, pitch and roll
they are **−0.50, −0.05, +0.05 and +0.50**. Without the panel, close Dirt Town
and edit the INI; changes take effect at the next launch.

| Control | What it changes | Default |
|---|---|---|
| Head Tracking - Enabled | Persistent tracking toggle | On |
| Re-center when returning to the game | Recalibrates neutral after switching back | Off |
| Head Sensitivity Yaw | Horizontal rotation multiplier | 2.00× |
| Head Sensitivity Pitch | Vertical rotation multiplier | 2.00× |
| Head Sensitivity Roll | Head-tilt rotation multiplier | 1.00× |
| Center Stabilization | Rotation dead zone around neutral | 1.00° |
| Jitter reduction at all viewing angles | Suppresses small rotations around the current view | 0.35° |
| Auto Center Enabled | Slowly adapts small, steady posture changes near neutral | Off |
| Use Position Offsets in Cockpits | Enables leaning | On |
| Position - Input Scale | Multiplier for all position axes | 1.00× |
| Dead Zone Left / Right | Sideways movement ignored around neutral | 0.30 cm |
| Dead Zone Forward / Back | Forward/backward movement ignored around neutral | 0.30 cm |
| Dead Zone Up / Down | Vertical movement ignored around neutral | 0.30 cm |

**Show advanced controls** exposes axis inversion, rotation and position
limits, smoothing and return time. **Roll limit** defaults to **30°**, with a
range of **0–60°**. Set either roll sensitivity or its limit to zero to disable
head tilt. Roll shares stabilization, jitter reduction, smoothing and recentering
with yaw and pitch. Recenter while upright to establish neutral head tilt;
this does not reset the game's native look direction to vehicle forward.

Jitter reduction is an angular threshold, not a timed pose hold. Set it to
**0°** to disable it. Auto-center waits for a steady posture near neutral;
leave it off if you want neutral to change only when you recenter manually.

**Reset tracking settings** restores these defaults and keeps bindings.
**Steady view preset** is optional: 1.50× yaw/pitch, 0.50° center stabilization,
0.50° jitter reduction and 120 ms smoothing, with leaning, auto-center and
focus recentering off. It preserves bindings, inversions, roll sensitivity
and roll limit.

Game Hub may already apply sensitivity and smoothing to the pose it sends.
For an already tuned Game Hub profile, begin with mod yaw/pitch/roll
sensitivities of **1.00×**, then tune one application at a time. Both inputs
provide a six-axis pose; the mod has no separate eye-gaze channel. Configure
Game Hub's gaze/head combination in Game Hub. See
[the tuning notes](docs/TRACKING_SETUP.md#sensitivity-with-game-hub).

## Settings and logs

Panel changes save automatically to **DirtTownTobii.ini** beside the loaded mod
DLL. When using the panel, wait for **Saved. All changes are active.** before
exiting; failed saves offer **Retry save**. Use a writable mod folder. When the
panel is unavailable on an updated game, close Dirt Town and edit the INI
manually. For example, `yaw_gain`, `pitch_gain` and `roll_gain` set rotation
sensitivity, and the `[hotkeys]` section stores bindings.

A copied INI with `defaults_revision=1` retains its configured values. The
existing legacy migration and backup behavior is unchanged; 1.1.1 does not
introduce another defaults reset.

| File | Purpose |
|---|---|
| `DirtTownTobii.ini` | Mod settings and bindings for this folder |
| `DirtTownTobii-launcher.log` | Game launch, working directory and startup errors |
| `DirtTownTobii.log` | Camera hook, controls and tracking source status |

The logs record startup and state changes, not individual tracking samples.
If reporting a problem, include both logs and the error text.

## Troubleshooting

- **Steam cannot find the executable:** check that the Launch Options path
  points to the extracted EXE, not the ZIP, and that the path is quoted. Keep
  `%command%` at the end. Update the path if the folder was moved.
- **Unknown or incomplete option:** confirm the EXE is from 1.1.1 and replace
  the entire Steam launch-option text with the line in the installation section.
- **A different copy of the DLL is already loaded:** close Dirt Town fully
  before switching mod folders, then start it again through Steam.
- **Access denied:** Steam should start the launcher through its Launch Options.
  Check for an older game instance or mismatched per-EXE administrator settings.
  OpenTrack may also need matching permissions if FreeTrack mapping access fails.
- **Tracking does not move:** confirm that OpenTrack's raw and game values
  change. Check the output against the connection table, enter the first-person
  cab view, then recenter. The DLL log identifies the selected input source.
- **Roll does not move:** confirm OpenTrack's Roll value changes, mod roll
  sensitivity is above zero, and **Roll limit** is above zero. Recenter upright
  before tilting beyond the stabilization and jitter thresholds.
- **Panel unavailable after a game update:** the native UI is limited to the
  original verified profile. Camera tracking and saved keyboard/joystick
  bindings can still work if their camera checks pass. Close the game and edit
  the INI for settings; the DLL log explains why the UI was skipped.
- **Tracking unavailable after a game update:** check both logs for camera
  compatibility or DLL-loading errors. The game continues without tracking.
  Changed camera code needs a compatible profile; there is no force-address
  switch and the old whole-executable hash is no longer a launch requirement.
- **UDP port already in use:** close the other receiver or change the mod's
  INI port and OpenTrack's UDP output port together, then restart the game.

The mod offsets a temporary rendering camera. If an in-world interaction
needs the stock view, toggle tracking off.

## Switch back or remove

Close Dirt Town first. To return to an older working mod folder, **clear the
1.1.1 command from Steam's Launch Options**, then use that older version's
existing startup method. Clearing the command is necessary because older
launchers ask Steam to start the game and would otherwise launch 1.1.1 again.
Your original folder needs no restoration.

To remove this version, close the game, clear its Steam Launch Options and
delete only the 1.1.1 mod folder. OpenTrack can keep its existing profiles.

## Release scope and validation

Version **1.1.1** removes the old whole-file hash gates from game startup and
camera loading, retains the camera code checks, and allows the game to continue
when optional tracking is unavailable. Native UI remains restricted to its
known original profile.

The testing user confirmed the **1.1.0** Steam launch workflow on **December 6,
2026**. That confirmation predates the reported Steam game update and does not
verify 1.1.1 tracking on the updated executable. Current build and compatibility
checks, historical results, and live-test limits are recorded in
[Validation](docs/VALIDATION.md).

## Build from source

Prebuilt downloads need no compiler. Developers can build with x64 MinGW-w64
or LLVM-MinGW using **Build.bat -Tests**. After a full build, run
`python scripts/package_release.py --binaries bin` to refresh the top-level
EXE/DLL and flat app ZIP. Implementation details are in
[Technical notes](docs/TECHNICAL_NOTES.md).
