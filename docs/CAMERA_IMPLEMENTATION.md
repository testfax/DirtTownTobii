# Desktop camera integration

## Current camera and roll path (introduced in 0.2.3)

The camera integration installs four MinHook detours: the native world renderer,
its camera projection function, and the vertex/fragment uniform upload functions.
A supported gameplay render in an occupied vehicle's cab view receives a local
copy of the renderer's 56-byte camera argument. Head yaw/pitch and optional local
translation are composed with the stock camera; the original renderer runs once.

The original camera object is never written. Each frame starts from the current
stock camera, so head offsets cannot accumulate into drift. Mouse look and vehicle
camera movement remain part of that baseline. The native field at camera offset
`0x2C` remains untouched: the available renderer research treats it as padding,
so writing a roll angle there is not a verified rendering path.

Version 0.2.2 both forced roll gain to zero and omitted roll from the provider's
camera offset. Version 0.2.3 carries all six axes through a shared production
adapter in `tracking_camera.hpp`. Roll is applied by the scoped matrix path below.

### Native projection remains the optical baseline

For nonzero roll, the world-render hook creates a thread-local context tied to
its copied camera. It retains a separate, 32-byte-aligned camera with the original
FOV. The projection hook calls the original native function using this camera,
then transforms the resulting view-projection matrix. The native projection's
aspect, FOV, off-axis terms, clipping and depth convention remain the baseline.

Let `V` be the native yaw/pitch view matrix and `VP` the native result. The code
recovers `P = VP * inverse(V)`, builds `Vr = Rz(-roll) * V`, and returns `P * Vr`.
It also computes the corresponding inverse view-projection. The game subtracts
the double-precision camera origin before matrix multiplication, so this view
matrix contains rotation without world translation.

The temporary camera supplied to the world renderer receives a conservative FOV
expansion for CPU culling only. The renderer's verified current width/height at
`0x140`/`0x144` provide the aspect ratio every frame. The projection hook retains
the original visible FOV, so this expansion does not zoom the rendered image.
Invalid dimensions skip roll for that frame. Invalid matrix preparation restores
the temporary camera's original FOV and retains the native projection result.

### Matching primary view uniforms

Vertex and fragment uploads are adjusted only inside that active render context
and only when all three checks match:

- Uniform slot is `0`.
- Buffer length is the verified full-build View size, `0x850` bytes.
- Its first 64 bytes exactly match the active rolled view-projection matrix.

The hook copies that block, replaces inverse view-projection at byte `64` and
view at byte `192`, and passes the copy to the native upload. All other bytes
remain unchanged. Other slots, layouts, mirror views and auxiliary projections
pass through. Nested/unrelated render calls temporarily suspend the roll context.
Zero roll bypasses the matrix modifications entirely.

The context and temporary buffers live through their synchronous native calls.
No frame work allocates matrix storage on the heap. Tracking, camera and matrix
counters are atomic; the first successful projection and primary-view update are
reported once through the existing asynchronous logger.

## Runtime camera verification in 1.1.3

The full Windows x64 Steam game no longer has to match the old complete-file
SHA-256 before camera resolution is attempted. Game startup also occurs before
optional tracking checks, so a missing DLL or rejected camera profile leaves
the game running with its normal camera.

The camera resolver retains PE structure/section checks and normalized, masked
machine-code fingerprints for the renderer, projection, vertex/fragment uploads,
View builder and two gameplay caller functions. It verifies both
caller-to-renderer branches, the renderer-to-projection branch and the
renderer-to-View-builder branch. Missing, ambiguous or mismatched code stops
camera activation. There is no force-address path.

Version 1.1.3 includes coherent camera profiles for Steam builds **27184849**
and **27140130**. A profile supplies its function fingerprints, call operands
and Sim layout together; mixed or ambiguous matches reject camera activation.
For 27184849, the two caller operands are `Play1+0x258` and `Play2+0x293`
(return addresses `+0x25C` and `+0x297`); renderer-to-projection and
renderer-to-View-builder operands are `+0x7CE` and `+0x4008`.

The optional native settings UI has separate known-executable profiles for
both builds. Whole-file identity selects that fixed-RVA UI adapter; it is not
a camera-loading gate. An unrecognized identity skips native UI hooks while
camera tracking and saved bindings may still operate if camera validation
succeeds. Edit the mod INI with the game closed when the panel is unavailable.

The new profile was ported from upstream research. Live Windows/game/tracker
testing was not available. Runtime checks and source agreement do not establish
on-screen behavior or compatibility with every future update.

Matrix hooks activate before the renderer hook can publish a roll context.
Failure and shutdown disable only this integration's hook targets. The code never
uses `MH_ALL_HOOKS` or globally uninitializes MinHook. Any trampoline that might
have been entered remains resident until game exit.

## Native state and units

| Field | Steam 27140130 | Steam 27184849 | Required value |
|---|---|---|---|
| Camera mode | `Sim+0x33EE0` | `Sim+0x345C0` | `1`, cab |
| Active machine index | `Sim+0x1506C` | `Sim+0x152EC` | Nonnegative sane index |
| Player mode | `Sim+0x15070` | `Sim+0x152F0` | `2`, seated |
| Render dimensions | `renderer+0x140`, `+0x144` | Same | Positive sane width/height for roll culling |

`ReadProcessMemory` checks these state reads and the camera copy. The camera
argument contains four doubles (XYZ plus a preserved lane), then floats yaw,
pitch, FOV, a preserved field, near and far. Native angles are radians; tracking
angles are degrees and translation is centimetres. Local translation is positive
X right, Y up and Z backward. Pose inputs must be finite and bounded.

## Provenance and limits

Steam 27184849 profile sources:

- [DirtTown-ModLoader native UI/layout source](https://github.com/masterknack/DirtTown-ModLoader/tree/2b103dc8e26f9a209c84fc4f4c4b103bef62deaf)
- [Camera fingerprints](https://github.com/ecke101/dirttown-vr-mod/blob/50b07c797ac50411b4b8cdc9c1d46d8120bea439/vr/game_signatures.inc)
- [Camera profile, call operands and layout](https://github.com/ecke101/dirttown-vr-mod/blob/50b07c797ac50411b4b8cdc9c1d46d8120bea439/vr/game_builds.cpp)

Original 27140130 profile layout and executable identity:

- [DirtTown-ModLoader state.hpp](https://github.com/masterknack/DirtTown-ModLoader/blob/49344c4e64e2dc19a3f05d0e90328f35616d67ed/src/hook/state.hpp)
- [DirtTown-ModLoader world_hud_hook.cpp](https://github.com/masterknack/DirtTown-ModLoader/blob/49344c4e64e2dc19a3f05d0e90328f35616d67ed/src/hook/world_hud_hook.cpp)

Native renderer signatures, matrix layout and primary/mirror routing research:

- [Function fingerprints](https://github.com/ecke101/dirttown-vr-mod/blob/20c27983a4f9108086aea737054da3559f1773e7/vr/game_signatures.inc)
- [Function resolution and call verification](https://github.com/ecke101/dirttown-vr-mod/blob/20c27983a4f9108086aea737054da3559f1773e7/vr/game_builds.cpp)
- [Camera math and View layout](https://github.com/ecke101/dirttown-vr-mod/blob/20c27983a4f9108086aea737054da3559f1773e7/vr/game_math.hpp)
- [Native call signatures and render dimensions](https://github.com/ecke101/dirttown-vr-mod/blob/20c27983a4f9108086aea737054da3559f1773e7/vr/inject.cpp)

The applicable MIT notices are included in `licenses/`. This implementation renders
one desktop view, does not resize render targets and has no VR runtime dependency.

Portable tests cover the six-axis hand-off, roll matrices/inverse, preserved optics,
primary uniform routing, rejected inputs, culling bounds, no accumulation and
synthetic PE/call-graph validation. They do not execute the proprietary game or
validate live Windows hook behavior. See `VALIDATION.md` for the release results.

Live roll, mirror/lighting behavior and vehicle coverage still need confirmation
on the actual Windows game build in use. Native aiming and interaction rays are
not changed.
On-foot/external views and separate eye-gaze processing remain outside this mod.
