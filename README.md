# Dirt Town Tobii 1.1.4

## Currently there is no Official Dirt Town Mod support, so modders are making it happen anyway they can.


Head tracking for Dirt Town on Windows 64-bit: look around, tilt and lean in the cab.


# Updating the Mod
To keep everything:
1. Close Dirt Town and the launcher.
2. Copy your existing DirtTownTobii.ini somewhere safe.
3. Extract the new ZIP into the same mod folder and replace the files.
4. Copy your saved INI back, replacing the newly extracted one before launching.


## Downloads

| Download | What to install |
|---|---|
| [OpenTrack installer](https://github.com/opentrack/opentrack/releases/download/opentrack-2026.1.0/opentrack-2026.1.0-win32-setup.exe) · [Latest release](https://github.com/opentrack/opentrack/releases/latest) | OpenTrack for Windows; required for both trackers |

## Install and launch through Steam

1. Close Dirt Town. Extract the **whole mod ZIP** into a new folder, keeping your older working copy. Example:

   ```text
   C:\Users\YOURNAME\Documents\DirtTownTobii-1.1.4
   ```

2. To keep your mod settings and bindings, copy your old `DirtTownTobii.ini` into the new folder.
3. Open **Steam → Library → Dirt Town → Properties → General → Launch Options**. Enter:

   ```text
   "C:\Users\YOURNAME\Documents\DirtTownTobii-1.1.4\DirtTownTobii.exe" %command%
   ```

   Use your actual folder path. Keep the quotes and `%command%`.
4. Install OpenTrack, then follow the section for your tracker. Keep an existing working profile; the installers below are for setting up a new one.

## Tobii Eye Tracker 5 — direct OpenTrack connection

1. Connect the tracker and calibrate it in **Tobii Experience**. Keep Experience running; exit Game Hub from its tray icon for this connection.
2. Close OpenTrack. Run **`setup\InstallOpenTrackProfile.bat`** from the extracted mod folder.
3. Open OpenTrack and select **`DirtTownTobii.ini`** from its profile list.
4. Check these settings, supplied by the profile:

   | OpenTrack setting | Value |
   |---|---|
   | Input | **Tobii Eye Tracker** |
   | Output | **UDP over network** |
   | Output address / port | **127.0.0.1 / 4243** |
   | Filter | **Blank** |

5. Click **Start**. Move your head and check that **Raw tracker data** and **Game data** change.

Eye Tracker 5 can also use the Game Hub connection below.

## Tobii Tracker 6 — Game Hub → OpenTrack

**Requires a working Game Hub UDP feed.** The supplied profile configures OpenTrack; Game Hub feed activation for Dirt Town has not been verified.

1. Install **Game Hub 5.0 or newer**, connect Tracker 6 and calibrate it. Keep Game Hub running. [Tobii Experience is not required.](https://help.tobii.com/hc/en-us/articles/53643449175697-Do-I-need-Tobii-Experience-for-Tobii-Tracker-6)
2. Close OpenTrack. Run **`setup\InstallGameHubProfile.bat`** from the extracted mod folder.
3. Open OpenTrack and select **`DirtTownTobii-GameHub.ini`**.
4. Check these settings, supplied by the profile:

   | OpenTrack setting | Value |
   |---|---|
   | Input | **UDP over network**, port **4242** |
   | Output | **freetrack 2.0 Enhanced** |
   | FreeTrack interfaces | **Use freetrack, disable TrackIR** |
   | Filter | **Blank** |
   | Center at startup | **Off** |
   | Mapping | **1:1 pass-through** |

5. Click **Start**, then launch Dirt Town through Steam. Move your head and check **Raw tracker data** and **Game data**. If they stay at zero, check [Tobii's Game Hub/OpenTrack setup guide](https://help.tobii.com/hc/en-us/articles/28217654574865-How-to-do-Opentrack-setup-for-Tobii-Game-Hub).

**Profile missing?** The installers use `Documents\opentrack-2.3`. For portable OpenTrack, see [profile locations](docs/TRACKING_SETUP.md#profile-installation-and-location).

## In-game controls

Leave OpenTrack tracking, then launch Dirt Town with **Steam Play or your normal Steam game icon**. Enter the first-person cab and press **F9** to recenter.

| Action | Default |
|---|---|
| Recenter | **F9** |
| Toggle tracking | **F10** |
| Settings panel, when available | **Esc → Tobii** or **Ctrl+F8** |

On build **27184849**, **Tobii** appears after **Open Dumps Folder** in the Escape menu.

Change sensitivity in the Tobii panel. To rebind an action, click **Bind**, release held controls, then press your key or joystick button. If a game update disables the panel, close Dirt Town and edit `DirtTownTobii.ini`.

## Troubleshooting

- **NO VIDEO in OpenTrack:** normal. Check the tracking numbers.
- **Tracker 6 crashes with the Tobii Eye Tracker input:** use the Game Hub/UDP connection above.
- **Game runs but tracking does not:** check OpenTrack's values, then `DirtTownTobii-launcher.log` and `DirtTownTobii.log` in the mod folder.
- **After a game update:** optional tracking failures no longer block launching; changed camera code may need a mod update.
- **Game build:** `DirtTownTobii.log` records `Game build: <number>` before initialization checks, or `Game build: unknown` if unavailable.

[Detailed setup and tuning](docs/TRACKING_SETUP.md) · [Default settings](DirtTownTobii.ini) · [Release notes](RELEASE-NOTES.md) · [Build and validation](docs/VALIDATION.md)
