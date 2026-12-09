# Changelog

## 1.1.4

- Record `Game build: <number>` in `DirtTownTobii.log` before initialization
  checks. Read the installed Steam appmanifest's `buildid` for the running
  game's installation; record `Game build: unknown` when unavailable.

## 1.1.3

- Fix Tobii overlapping Leave Site in the 27184849 Escape menu. Append Tobii
  after the verified Open Dumps Folder row and preserve native button positions.
- Prevent early Settings-row insertion from consuming the menu-entry deduplication
  slot before the final Escape row.
- Keep camera profiles, tracking, Steam launch behavior, settings and bindings
  unchanged.

The screenshot documents the 1.1.2 issue. Targeted regression/build results and
live post-fix limits are recorded in [Validation](docs/VALIDATION.md).

## 1.1.2

- Add camera and native Tobii panel profiles for Steam build **27184849**;
  retain the profiles for **27140130**.
- Update the camera state offsets, verified function/call relationships and
  native UI/cursor addresses for the new build.
- Retain the existing Steam launch flow, OpenTrack profiles, settings, bindings
  and defaults. Updating in place keeps settings when the INI is backed up and
  restored as described in the README.

The new profiles are based on upstream source research. Live Windows game and
tracker validation was not available; see [Validation](docs/VALIDATION.md).

## 1.1.1

- Start Steam's supplied game executable before optional mod-startup checks.
  Missing DLLs, loading failures and incompatible camera code are logged as
  tracking unavailable while the game continues. Optional mod failures no
  longer display a blocking popup or prevent the wrapper from tracking game
  lifetime and returning the game's exit code.
- Remove the old full-executable SHA-256 requirement from the launcher and
  camera path. Retain runtime PE checks, masked camera-function fingerprints
  and required call relationships before enabling the camera hooks.
- Keep the optional fixed-RVA native UI restricted to its original known
  executable profile. On another profile, validated camera tracking and saved
  keyboard/joystick bindings can operate without the native panel; settings
  can be edited in the INI while the game is closed.
- Update current Steam installation instructions to use a separate 1.1.1
  folder, preserving the older copy and the existing tracking configuration.

No updated game executable was supplied for this change. The earlier user
confirmation applies to the 1.1.0 Steam workflow, not to camera compatibility
with the newly updated game. See docs/VALIDATION.md for release-specific tests.

## 1.1.0 — 2026-12-06

- Launch through the existing Steam Play button or desktop game icon using the
  quoted mod launcher path followed by `%command%`.
- Accept Steam's supplied game executable and arguments, launch that executable
  directly, and preserve Steam's inherited working directory and environment.
- Preserve game argument values using Windows-compatible quoting. Wait for
  loader readiness and serialize mod injection between updated launchers.
- Keep the Steam launcher active until the game exits, minimize its console
  after startup, and add a separate launcher diagnostic log.
- Publish the previously local dual-input update: accept OpenTrack UDP and
  FreeTrack output automatically, including the Game Hub -> OpenTrack route.
- Retain roll, cockpit position tracking, controls, bindings and the existing
  defaults migration revision.
- Replace current startup/upgrade instructions with the confirmed Steam flow
  and installation into a separate folder that preserves an older working copy.
- Add launcher argument/quoting tests to the Windows build/test scripts.

The user confirmed the separate Steam test package working on 2026-12-06.
Version 1.1.0 uses the same launcher and tracking behavior, with release version
labels and documentation updated. See docs/VALIDATION.md for the test scope.

# Changes

## 0.2.3 — 2026-12-05

- Simplify packaging: put the prebuilt EXE/DLL at the repository's top level,
  flatten the app ZIP, group first-time OpenTrack files under `setup`, and keep
  source/tests/build tools in the repository. Runtime binaries are unchanged.

- Connect head roll from OpenTrack through the filter, camera provider and desktop
  renderer. Previously the application forced roll gain to zero and the camera
  provider did not carry the axis, despite accepting roll in UDP packets.
- Add Head Sensitivity Roll (default 1.00×), advanced Invert roll and Roll limit
  (default 30°, range 0–60°), and roll in the live camera-offset readout. Roll uses
  the existing center stabilization, jitter reduction, smoothing and recentering.
- Apply roll through the native desktop projection and matched primary vertex/
  fragment camera uniforms. The camera integration now has four hooks; the
  original native field at `0x2C` stays preserved. No VR runtime is introduced.
- Preserve existing 0.2.2 settings and bindings. Missing `roll_gain` and
  `roll_limit_degrees` use their new defaults, with `defaults_revision=1`
  unchanged, so the prior defaults migration is not repeated. Reset tracking
  restores roll defaults; Steady view preserves configured roll sensitivity and
  limit. Existing backup names and the older migration remain unchanged.
- Keep the requested yaw/pitch, stabilization and position defaults, the Tobii
  Escape-menu entry, and previous timing/controller-thread changes.

Live Windows game/Tobii validation of roll remains pending. This change continues
to calibrate head neutral; it does not add a native vehicle-forward reset.

## 0.2.2 — 2026-12-05

- Update the defaults: 2.00× yaw and pitch sensitivity, 1.00° center
  stabilization, 0.35° all-angle jitter reduction, cockpit position offsets on,
  and 0.30 cm for each position dead zone. Auto Center and recentering when
  returning to the game are off.
- Apply those values once to older mod INI files while preserving key bindings,
  axis inversion and unrelated settings. Save a dedicated pre-update INI backup
  and persist a defaults revision so later user adjustments survive restart.
- Make Reset tracking settings restore the new defaults. Retain Steady view as
  an optional separate preset instead of recommending it during upgrade.
- Add Tobii beside the native Settings button in the in-session Escape menu
  and main menu, retaining the existing Quit fallback and Ctrl+F8 access.
  Reuse the verified native button function and deduplicate the entry per frame.
- Retain the 0.2.1 camera timing, background controller reads and logging fixes.

Live confirmation of the new menu placement remains pending. This update does
not change head-neutral recentering into a native vehicle-forward reset.

## 0.2.1 — 2026-12-05

- Advance tracking from every eligible world render, sharing one monotonic
  filter clock with UI maintenance. Avoid duplicate steps and large catch-up
  steps after a gap.
- Move controller discovery and DirectInput reads off the rendering thread.
  Expire controller snapshots after 250 ms and require release on recovery.
  Keyboard input remains immediate in the UI frame.
- Move log file writes off the rendering thread.
- Add all-angle jitter reduction, defaulting to 0.35 physical head degrees.
  Zero disables it. No timed pose hold or spike-confirmation gate was added.
- Add a Steady view preset: 1.50x yaw/pitch with inversion retained, 0.50-degree
  center stabilization and jitter reduction, 120ms smoothing, with auto-center,
  leaning and focus recentering off. Preserve bindings and other settings.
- Keep existing INI files and OpenTrack profiles compatible.

These changes address identified blocking and timing problems following the
tester reports of wandering and intermittent freezes. Automated checks and a
successful build do not confirm a fix on the affected hardware; live validation
of this revision is pending.

## 0.2.0 — 2026-12-05

- Added a native in-game Tobii controls panel, a main-menu entry, and Ctrl+F8 access.
- Added live head sensitivity, center stabilization, optional auto-centering,
  position scale, independent position dead zones, and advanced camera limits.
- Added click-to-bind keyboard chords, extra mouse buttons, and individual
  joystick buttons/hats for toggle, recenter, hold and opening the panel.
- Added release-before-trigger handling across focus changes and reconnects.
- Added background autosave with status, atomic INI replacement, and a one-time
  backup. Earlier settings files and numeric F9/F10 bindings remain compatible.
- Added exact-build UI/cursor verification and preserved the camera fallback
  when the optional UI is unavailable.
- Improved launcher access-denied guidance and controls-initialization reporting.

The panel is separate from the game's built-in CAMERA section. Head-control
names follow Star Citizen, while numeric units and response algorithms are this
mod's implementation. The input remains head-only; no independent gaze controls
or VR runtime were added.

## 0.1.0

- Initial desktop first-person vehicle camera hook and OpenTrack UDP input.
- Supported full Steam build 27140130; a tester confirmed camera tracking works.
