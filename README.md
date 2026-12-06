# Dirt Town Tobii 1.1.0

Head tracking for **Dirt Town on Windows x64**, launched through the game's
existing **Steam Play button or Steam desktop icon**. Includes yaw, pitch,
roll, cockpit position offsets, an in-game settings panel, and rebindable
keyboard, extra mouse-button and joystick controls.

**[Download DirtTownTobii.zip](https://github.com/testfax/DirtTownTobii/releases/download/v1.1.0/DirtTownTobii.zip)** ·
[Release notes](https://github.com/testfax/DirtTownTobii/releases/tag/v1.1.0) ·
[Repository download](https://github.com/testfax/DirtTownTobii/raw/refs/heads/master/downloads/DirtTownTobii.zip)

The ZIP contains the ready-to-run EXE, DLL and default INI at its top level.
Extract it once; no build or second ZIP is required. Supported game:
**Dirt Town full Steam build 27140130**. The launcher and DLL verify that build
before enabling the camera hook.

## Install and launch through Steam

1. **Close Dirt Town and any open mod launcher windows.**
2. Extract the complete ZIP into a **new folder**, for example:

   ```text
   C:\Users\YOURNAME\Documents\DirtTownTobii-1.1.0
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
   "C:\Users\YOURNAME\Documents\DirtTownTobii-1.1.0\DirtTownTobii.exe" %command%
   ```

   Replace `YOURNAME` and the folder path with the actual location of your
   extracted EXE. Keep the quotation marks and the final `%command%` exactly
   as shown. If you move the mod folder later, update this path too.
5. Start your tracking software and **click Start in OpenTrack**. Keep your
   already working OpenTrack profile; either supported output below works.
6. Launch Dirt Town with **Steam's Play button or your usual Steam game icon**.
   The launcher starts the game, loads the mod, then minimizes. It closes
   automatically when the game exits.
7. Enter a vehicle's first-person cab, hold your head upright facing forward,
   and press your recenter binding (**F9** by default).

These are the current startup instructions for 1.1.0. The Steam command above
replaces the earlier CMD/REM launch strings and manual launcher startup steps.
No separate shortcut or game-launch batch file is needed.

The release folder has its own mod INI and logs. It still starts your normal
Dirt Town installation and uses that game's normal saves and settings.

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

During a game session, press **Esc → Tobii**, beside **Settings**. The main
menu has the same entry, and **Ctrl+F8** opens the panel directly. These are
mod controls in a separate panel; they are not rows in **Controls → CAMERA**.
If the mouse remains captured, open **Esc** before using the panel.

| Action | Default |
|---|---|
| Enable Head Tracking (Toggle) | F10 |
| Re-center Head Tracking Device | F9 |
| Head Tracking (Hold) | Unbound |
| Open Tobii Controls | Ctrl+F8 |

Click **Bind**, release controls already held, then press the keyboard chord,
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

Changes apply immediately and save to the INI in this mod's folder. Numeric
controls include fine and large step buttons; for yaw, pitch and roll the
steps are **−0.50, −0.05, +0.05 and +0.50**.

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

Settings save automatically to **DirtTownTobii.ini** beside the loaded mod DLL.
Wait for **Saved. All changes are active.** before exiting. If saving fails,
the panel reports it and offers **Retry save**. Use a writable mod folder and
close Dirt Town before editing its INI manually.

A copied INI with `defaults_revision=1` retains its configured values. The
existing legacy migration and backup behavior is unchanged; 1.1.0 does not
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
- **Unknown or incomplete option:** confirm the EXE is from 1.1.0 and replace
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
- **Panel unavailable:** check the DLL log. Optional UI-hook verification is
  separate from camera-hook verification; camera tracking and keyboard bindings
  can remain available if an optional UI hook is rejected.
- **Unsupported game build:** this release requires full Steam build 27140130.
  An updated game build needs validated camera/UI signatures; there is no
  force-address switch.
- **UDP port already in use:** close the other receiver or change the mod's
  INI port and OpenTrack's UDP output port together, then restart the game.

The mod offsets a temporary rendering camera. If an in-world interaction
needs the stock view, toggle tracking off.

## Switch back or remove

Close Dirt Town first. To return to an older working mod folder, **clear the
1.1.0 command from Steam's Launch Options**, then use that older version's
existing startup method. Clearing the command is necessary because older
launchers ask Steam to start the game and would otherwise launch 1.1.0 again.
Your original folder needs no restoration.

To remove this version, close the game, clear its Steam Launch Options and
delete only the 1.1.0 mod folder. OpenTrack can keep its existing profiles.

## Release scope and validation

Version **1.1.0** brings the previously local dual-input work (0.2.4) and Steam
launcher work (0.2.5) into the public release. The Steam launch workflow was
confirmed working by the testing user on **December 6, 2026**.

That confirmation covers the reported Steam startup workflow on that user's
system. It does not establish every tracker model, vehicle, Steam Overlay or
Cloud combination. Build, protocol and launcher-test details are recorded in
[Validation](docs/VALIDATION.md).

## Build from source

Prebuilt downloads need no compiler. Developers can build with x64 MinGW-w64
or LLVM-MinGW using **Build.bat -Tests**. After a full build, run
`python scripts/package_release.py --binaries bin` to refresh the top-level
EXE/DLL and flat app ZIP. Implementation details are in
[Technical notes](docs/TECHNICAL_NOTES.md).
