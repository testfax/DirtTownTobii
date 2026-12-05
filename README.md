# Dirt Town Tobii

**Windows x64 desktop camera mod — build 0.2.2**

**Download:** [DirtTownTobii.zip](downloads/DirtTownTobii.zip?raw=1) ·
[SHA-256 checksum](downloads/DirtTownTobii.zip.sha256)

The download contains the compiled Windows launcher and DLL, setup files, and
complete source. Use that ZIP to install the mod. A repository clone contains
the source and build scripts; building the launcher and DLL requires the
toolchain described under **Remove or rebuild** below.

Tobii Eye Tracker 5 head tracking for Dirt Town, with an in-game sensitivity panel
and rebindable keyboard, extra mouse-button and joystick-button/hat controls.

Supported game: **Dirt Town full Steam build 27140130**. The launcher and DLL
verify the game before enabling the camera hook. Other builds and the demo are
not supported.

Version 0.2.2 uses updated tracking defaults and adds **Tobii** beside
**Settings** in the in-session **Esc** menu and the main menu. It retains the
0.2.1 timing, controller-worker and jitter fixes. Live confirmation of the new
menu placement and the reported freeze behavior remains pending; see
`docs/VALIDATION.md`.

## Upgrade from the working version

1. **Close Dirt Town.** Its current camera DLL stays loaded until the game exits.
2. Extract the new ZIP separately. Copy its **DirtTownTobii.exe** and
   **DirtTownTobii.dll** into your existing mod folder, replacing those two files.
   **Keep your existing root DirtTownTobii.ini** so your key bindings survive.
3. Keep **Tobii Experience** running and start your existing **DirtTownTobii.ini**
   profile in OpenTrack. The OpenTrack profile is unchanged.
4. Right-click **DirtTownTobii.exe → Run as administrator** if Steam runs as
   administrator. Wait for **Camera hook initialized**.
5. During a game session, press **Esc** and click **Tobii** beside **Settings**.
   The main menu also has this entry; **Ctrl+F8** opens the same controls panel.
6. The updated defaults apply automatically on the first start with an older
   mod INI. Wait for **Saved**, then close the panel, look straight ahead and
   press your recenter binding (**F9** by default).

The update applies the updated sensitivity, stabilization, position dead zones,
position tracking, auto-center and focus-recenter choices listed below.
It preserves key bindings, yaw/pitch inversions, smoothing, camera limits,
position scale, tracking toggle and network settings. Before saving the update,
it preserves the current INI as **DirtTownTobii.ini.pre-0.2.2.bak**. Once saved,
your later adjustments survive subsequent starts.

**Reset tracking settings** uses these new defaults too. **Steady view preset**
remains an optional alternative with different values; it is not an upgrade step.

The panel uses the game's fonts and theme. It is a **separate in-game panel**;
this version does not add rows to the existing **Controls → CAMERA** block.
Opening the panel releases mouse look when the verified cursor hook is
available. If the mouse remains captured, press **Esc** first, then open it.
The **Tobii** button can also appear beside **Quit** as a main-menu fallback
when the Settings anchor is unavailable.

## First installation

Extract the whole ZIP to a writable folder such as `Documents\DirtTownTobii`.
Keep the EXE, DLL and root INI together; no DLL needs to be copied into the game
installation. The prebuilt files do not require a compiler.

Install [OpenTrack 2026.1.0](https://github.com/opentrack/opentrack/releases/tag/opentrack-2026.1.0),
run **InstallOpenTrackProfile.bat**, and choose **DirtTownTobii.ini** in OpenTrack.
Keep Tobii Experience running and exit Tobii Game Hub from its tray icon while
using this native Tobii input. OpenTrack should show **Tobii Eye Tracker** as
Input, **UDP over network** as Output, and an empty Filter. Click **Start**.

Run the launcher at the same Windows permission level as Steam/the game. It
finds a running game or starts it through Steam. After **Camera hook
initialized**, enter a vehicle's first-person cab view, look straight ahead and
press **F9**. The launcher can then be closed; leave OpenTrack running.

For portable OpenTrack, use **Profile → Open configuration directory** and copy
`profiles\DirtTownTobii.ini` there. The root INI configures this mod; the INI under
`profiles` configures OpenTrack. See `docs/TRACKING_SETUP.md`.

## Live sensitivity controls

Changes apply immediately. Each numeric setting displays its units and four
step buttons: two fine adjustments and two larger adjustments. For yaw/pitch,
these are **−0.50, −0.05, +0.05, +0.50**.

| Control | What it changes | Default |
|---|---|---|
| Head Tracking - Enabled | Persistent tracking toggle | On |
| Re-center when returning to the game | Recalibrates neutral after switching back to the game | Off |
| Head Sensitivity Yaw | Horizontal rotation multiplier | 2.00× |
| Head Sensitivity Pitch | Vertical rotation multiplier | 2.00× |
| Center Stabilization | Rotation dead zone around neutral | 1.00° |
| Jitter reduction at all viewing angles | Suppresses small rotations around the current view, including when looking sideways | 0.35° |
| Auto Center Enabled | Slowly adapts small, steady posture changes near neutral | Off |
| Use Position Offsets in Cockpits | Enables leaning | On |
| Position - Input Scale | Multiplier for all position axes | 1.00× |
| Dead Zone Left / Right | Sideways movement ignored around neutral | 0.30 cm |
| Dead Zone Forward / Back | Forward/backward movement ignored around neutral | 0.30 cm |
| Dead Zone Up / Down | Vertical movement ignored around neutral | 0.30 cm |

**Show advanced controls** exposes yaw/pitch inversion, yaw/pitch limits, position
limit, smoothing, return time when disabled, and recentering when returning to
the game. **Reset tracking settings** restores tracking defaults and keeps your
key bindings. **Steady view preset** is an optional alternative: 1.50× yaw/pitch,
0.50° center stabilization, 0.50° jitter reduction and 120 ms smoothing, with
leaning, auto-center and focus recentering off. It preserves bindings and axis
inversions. Use **Reset tracking settings** to return to the defaults above.

Jitter reduction uses a small angle threshold, not a timed pause. Continuous
intentional turns still accumulate beyond the threshold. Set it to **0°** to
disable this new filtering. It suppresses small motion, not large bad poses
from a tracker; no extra pose-holding or spike-confirmation gate was added.

Auto-center waits for 1.5 seconds of a steady posture within 3° and 3 cm per axis of
neutral, then adapts slowly. It can absorb an intentionally held small movement
inside that region. Leave it off for a fixed neutral until you press Re-center.

The head sensitivity, stabilization and position names follow
[Tobii's Star Citizen controls](https://help.tobii.com/hc/en-us/articles/360016498378-Star-Citizen).
All-angle jitter reduction and the steady-view preset are additions in this mod.
The values use this mod's displayed physical units; Star Citizen's unpublished
curves and numerical scales have not been reproduced. The current OpenTrack
input supplies head pose only, so independent gaze, Input Mix, Gaze
Responsiveness and gaze-based Camera Boost are unavailable. Head roll is not
applied by the verified native camera hook.

## Key bindings

| Action | Default |
|---|---|
| Enable Head Tracking (Toggle) | F10 |
| Re-center Head Tracking Device | F9 |
| Head Tracking (Hold) | Unbound |
| Open Tobii Controls | Ctrl+F8 |

Click **Bind**, release controls already held, then press the key, extra mouse button,
joystick button or hat direction you want. Keyboard modifier combinations are
supported. **Esc** cancels capture; **Clear** unbinds an action. The panel rejects
duplicate bindings between its own actions. **Hold** enables tracking temporarily
when the persistent toggle is off.

Left-click remains reserved for using the panel while capturing a binding.

Joystick assignments use the device's instance GUID, so the same button number
on your other stick is a separate input. The mod reads devices nonexclusively;
it does not change axes, game bindings, VIRPIL settings, vJoy or Gremlin profiles.
Existing game actions can still respond to the same button: use the pause menu
while capturing a binding and choose a free control.

Controller discovery and DirectInput reads now run on a background worker.
The game reads the latest available snapshot without waiting for a controller
driver. A snapshot older than 250 ms is treated as released; after recovery,
held controls must be released before they can trigger a binding. Keyboard
bindings are still observed directly in the UI frame.

## Saving

Settings save automatically beside the launcher in **DirtTownTobii.ini**. Wait
for **Saved. All changes are active.** before exiting the game. The writer keeps
disk access off the render thread and replaces the INI through a temporary file.
The one-time 0.2.2 defaults update preserves the current INI as
**DirtTownTobii.ini.pre-0.2.2.bak** before replacing it. The saved
`defaults_revision=1` marker prevents the update from overriding later edits.
The existing **DirtTownTobii.ini.pre-ui.bak** is also retained; neither backup
replaces an existing file of the same name.

If saving fails, the panel says so and offers **Retry save**. Live changes remain
active for the current session. Place the extracted mod folder somewhere you
can write to. For manual INI edits, close Dirt Town first.

## Troubleshooting

- **Windows error 5 / Access denied:** leave the game at its main menu and run
  the launcher as administrator to match elevated Steam.
- **Tracking does not move:** make sure Tobii Experience is running and
  OpenTrack's raw Yaw/Pitch values change as you move your head. Output must be
  UDP to **127.0.0.1:4243**. Enter the first-person vehicle view and press F9.
  “NO VIDEO” in OpenTrack is normal for its native Tobii input.
- **Panel unavailable:** check **DirtTownTobii.log** beside the launcher. UI
  verification is separate; a rejected optional UI hook leaves camera tracking
  and keyboard bindings available.
- **Unsupported game build:** the launcher refuses to load. A different build
  requires validated camera/UI signatures; there is no force-address switch.
- **Port already in use:** close the competing receiver, or change this mod's
  INI port and OpenTrack's output port together, then restart the game.

The mod changes a temporary render camera, not the game's stored aiming or
interaction rays. If an in-world interaction needs the stock view, toggle
tracking off. Behavior across every vehicle and interaction remains unverified.

For help, provide the launcher output and **DirtTownTobii.log**. The log records
startup, errors and connection changes, not individual pose samples.

## Changes for the reported freezes

The world-render callback now advances tracking on every eligible render;
camera updates no longer depend on the settings UI's frame callback. Render
and UI maintenance share a monotonic filter clock, avoiding duplicate filter
steps and a large catch-up step after a gap. Controller-driver reads and log
file writes run outside the rendering thread. These changes remove identified
sources of blocking and pose timing errors. A live retest is still needed to
establish whether they resolve the freezes reported during earlier testing.

## Remove or rebuild

Close Dirt Town and delete the extracted mod folder to remove it. Optionally
remove only the DirtTownTobii profile from OpenTrack. No game configuration needs
restoring. There is no VR runtime, mouse emulation or virtual-controller output.

Full source, tests and build scripts are included. Rebuilding on Windows needs
x64 MinGW-w64 or LLVM-MinGW in PATH; use **Build.bat -Tests**. See
`docs/TECHNICAL_NOTES.md` and `docs/VALIDATION.md` for implementation and test details.
