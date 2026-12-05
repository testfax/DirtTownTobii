# Desktop camera integration

## What the DLL changes

The DLL installs a single MinHook detour on the game's native world renderer. On a verified gameplay render in a seated vehicle's cab view, it copies the renderer's 56-byte camera argument, composes the latest head yaw and pitch with the stock camera orientation, optionally adds local translation, and calls the original renderer once with that copy.

The original camera object is never written. Each frame uses the new stock camera as its baseline, so head offset cannot accumulate into drift. Mouse look and changes in the vehicle's native camera direction remain part of the baseline. FOV, position padding, the native field following FOV, and near/far projection values are preserved byte for byte. Roll is not applied.

The DLL does not create a stereo image, resize render targets, replace projection matrices, emulate a mouse or joystick, or hook controller input. It has no VR runtime dependency.

## Supported executable and validation

This build accepts the full Steam game build **27140130**, with executable SHA256:

```
2c00bcf74f0c00ba3afa26fb5290cf8ffe9e77e64d12885ad0e3b2d5cff731ee
```

It then independently verifies complete masked machine-code fingerprints of the native world renderer, camera projection function, and two gameplay caller functions. It verifies the two caller-to-renderer branches and the renderer-to-projection branch. Ambiguous, missing or mismatched fingerprints stop installation before a hook is enabled.

The fingerprint masks exclude relocation-sensitive relative addresses, while call-graph checks verify the relevant excluded branches explicitly. The function starts and sizes are read from the PE exception/unwind table; no renderer address is guessed or scanned by a loose prologue alone.

## Camera and player layout

The renderer's `world` argument uses the same full-build Sim layout documented by DirtTown-ModLoader:

| Field | Offset | Required value |
| --- | --- | --- |
| Camera mode | `0x33EE0` | `1`, cab |
| Active machine index | `0x1506C` | nonnegative sane index |
| Player mode | `0x15070` | `2`, seated |

ReadProcessMemory reads these fields and the camera argument without dereferencing an unchecked pointer. A copied pose is accepted only with finite position and orientation, valid degree FOV, and bounded finite tracking input. Clipping planes are not interpreted because native projection sentinels need to remain valid.

The camera argument has four doubles (XYZ plus a preserved lane), followed by floats yaw, pitch, FOV, a preserved field, near and far. Native orientation angles are radians. The tracking interface uses degrees and centimetres; local translation uses positive X right, positive Y up, and positive Z backward.

## Provenance

Layout and exact supported executable hash:

- [DirtTown-ModLoader state.hpp, commit 49344c4e](https://github.com/masterknack/DirtTown-ModLoader/blob/49344c4e64e2dc19a3f05d0e90328f35616d67ed/src/hook/state.hpp)
- [DirtTown-ModLoader world_hud_hook.cpp](https://github.com/masterknack/DirtTown-ModLoader/blob/49344c4e64e2dc19a3f05d0e90328f35616d67ed/src/hook/world_hud_hook.cpp)
- [DirtTown-ModLoader script_host.cpp, camera mode names](https://github.com/masterknack/DirtTown-ModLoader/blob/49344c4e64e2dc19a3f05d0e90328f35616d67ed/src/hook/script_host.cpp)

Native renderer call signature, PE parser and function fingerprints were researched from the MIT-licensed ecke101 project at commit `20c27983a4f9108086aea737054da3559f1773e7`:

- [Native function fingerprints](https://github.com/ecke101/dirttown-vr-mod/blob/20c27983a4f9108086aea737054da3559f1773e7/vr/game_signatures.inc)
- [Function resolution and callsite verification](https://github.com/ecke101/dirttown-vr-mod/blob/20c27983a4f9108086aea737054da3559f1773e7/vr/game_builds.cpp)
- [Renderer signature and camera argument handling](https://github.com/ecke101/dirttown-vr-mod/blob/20c27983a4f9108086aea737054da3559f1773e7/vr/inject.cpp)

That project's VR rendering implementation is not included or required. The applicable MIT notice is included in `licenses/CameraResearch-MIT.txt`.

## Tested and untested behavior

Portable tests exercise local camera orientation and translation, zero-offset byte identity, preservation of optics/padding, invalid pose rejection, 10,000 repeated pose compositions without source modification or offset accumulation, PE parsing, function uniqueness, and call-graph rejection. A synthetic module is used to test the resolver; these tests do not contain or execute the proprietary game binary. Native tests also passed AddressSanitizer and UndefinedBehaviorSanitizer with leak checking disabled because the hosted runtime uses ptrace.

The compiled Windows DLL still needs a live test on the supported game with Tobii hardware. This is a renderer-only look offset. Separate native world-space mouse picking/aim rays are not hooked, so their alignment with the displayed tracked view has not been verified. Camera movement on foot, external views, head roll, and separate raw eye-gaze processing are outside this implementation.

The hook must remain resident until game exit. Shutdown disables the detour without freeing its trampoline while a renderer might still be using it.
