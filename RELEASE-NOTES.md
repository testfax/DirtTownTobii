# Dirt Town Tobii 1.1.0 — Steam launch support

Launch the mod through **Dirt Town's Steam Play button or your existing Steam
desktop icon**. This release publishes the working Steam launcher and both
tracking input paths in one complete download.

## Download and install

Download **DirtTownTobii.zip** from this release's Assets. It contains the
prebuilt Windows x64 EXE, DLL and default INI at the top level. Extract it into
a **new folder**, leaving any older working mod folder in place, for example:

```text
C:\Users\YOURNAME\Documents\DirtTownTobii-1.1.0
```

To retain custom mod settings and bindings, optionally **copy** the older
folder's `DirtTownTobii.ini` into this new folder. Leave the original file where
it is. Otherwise the new copy starts with the supplied defaults.

In **Steam → Dirt Town → Properties → General → Launch Options**, replace
the previous launch-option text with:

```text
"C:\Users\YOURNAME\Documents\DirtTownTobii-1.1.0\DirtTownTobii.exe" %command%
```

Replace `YOURNAME` and the folder path with the actual location of the extracted
EXE. Keep the quotation marks and `%command%`. Start your existing OpenTrack
profile, then launch Dirt Town normally through Steam.

These are the current launch instructions. They replace the earlier CMD/REM
strings and manual launcher startup instructions. No separate shortcut or
game-launch batch file is required.

## Changes

- Accept Steam's game executable and arguments, then launch the game directly
  while preserving its inherited working directory and environment.
- Forward game argument values with Windows-compatible quoting, including
  spaces, empty arguments, quotes and trailing backslashes.
- Wait for the Windows loader before loading the camera DLL and serialize
  startup so concurrent updated launchers cannot inject the mod simultaneously.
- Keep the Steam launcher active for the game's lifetime, minimize its console
  after startup and close automatically when the game exits.
- Add `DirtTownTobii-launcher.log` beside the mod for startup diagnostics.
- Publish the previously local UDP + FreeTrack input support. Keep either your
  existing native Tobii → OpenTrack UDP setup or Game Hub → OpenTrack FreeTrack
  setup. Both use the same camera controls, including roll and leaning.
- Replace conflicting current setup instructions with the Steam workflow and
  a separate-folder installation procedure.

This release incorporates the earlier local dual-input build **0.2.4** and
Steam launcher build **0.2.5**. Tracking defaults and the existing defaults
migration revision are unchanged.

## Switching copies

Close Dirt Town fully before switching mod folders. To return to an older
working copy, **clear the 1.1.0 Steam Launch Option first**, then use that older
copy's existing startup method. Otherwise an older launcher that requests a
Steam launch would start 1.1.0 again. The original mod folder needs no restore.

The separate folder isolates mod settings and logs. It still uses the normal
Dirt Town game installation and its saves/settings.

## Compatibility and validation

- **Windows x64; Dirt Town full Steam build 27140130.** The original executable
  verification remains enabled.
- The testing user confirmed the Steam launch workflow working on
  **December 6, 2026**.
- The launcher has native argument/quoting checks and a Windows x64 build.
  Existing receiver and integration tests cover UDP/FreeTrack processing.
- The live confirmation is for that user's startup workflow, not a claim that
  every tracker, vehicle, Steam Overlay or Cloud combination has been tested.

See the repository's [README](https://github.com/testfax/DirtTownTobii/tree/v1.1.0#readme)
for current instructions and its [validation record](https://github.com/testfax/DirtTownTobii/blob/v1.1.0/docs/VALIDATION.md)
for detailed test scope. Report launch problems with both
`DirtTownTobii-launcher.log` and `DirtTownTobii.log` from the release folder.
