# Snapdragon 870 (Adreno 650) build

What this fork changes, how to set it up, what was measured and what is still open. Everything here was
tested on one phone: a POCO F3 (Snapdragon 870, Adreno 650, Android 13, MIUI) in December 2026. The
Snapdragon 865 and 865+ have the same GPU, but nobody has tested them yet. Other phones are untested too.

## GPU driver

The game needs a newer driver than the one the POCO F3 ships with:

| Driver | Result on the POCO F3 |
|---|---|
| The phone's own (512 series) | Crashes. Not solved |
| [Qualcomm v615.65, packaged for AdrenoTools](https://github.com/K11MCH1/AdrenoToolsDrivers/releases/tag/v615.65) | Works. All results below were measured with it |
| Turnip 24.1 to 27, several builds | Garbage on screen or crashes |

The driver is Qualcomm's and is not part of this repository or its releases. Download
[`adreno615.65.adpkg.zip`](https://github.com/K11MCH1/AdrenoToolsDrivers/releases/tag/v615.65)
(K11MCH1's collection, a third-party page), then open **Launch options** (long-press the app icon) > **GPU driver**
and choose the file; do not unpack it. SHA-256 of the file tested here:
`4b61a41d68bd937b7597e946d2a5d7ce23f6d43e584674520e2cc69dd503c625`.

The Turnip package included in the APK was chosen by the original project for the Galaxy S25 Ultra; do not
use it on an Adreno 650.

## Default settings

1280x720 rendering, FXAA, Snapdragon GSR to enlarge the picture, a 30 fps limit, and the Low preset of the
game's own quality settings. All of it can be changed in **Device Options** (the gear, or press L3 + R3).

These are the defaults on every Android phone, although they were only measured on an Adreno 650. A faster
phone can take more: try 45, 60 or Unlocked, and a higher game quality.

## What changed

**Crashes and wrong pictures**
- Large parts of the picture flickered: some draws without visible pixels made the driver lose others
  (`vulkan_direct_draw`).
- The GPU hung when grenades exploded. The lights' stencil test is skipped while it cannot fail, and runs
  after the shader otherwise (`vulkan_stencil_light_mode`).
- Very long command lists are cut into smaller pieces (`vulkan_submission_pass_limit`,
  `vulkan_submission_draw_limit`).
- Black picture with sound after returning from the Android home screen.
- Old frames flashed while the touch buttons were visible (`present_direct_draw`).
- Green dashes at the right edge (`vulkan_edge_inset_shaders`) and road paint that blinked
  (`vulkan_exact_depth_offset`).
- Ground patches were cut along straight lines below 100 % render scale (`gow2_decal_clip_fix`).
- Snapdragon GSR drew dots on this GPU; its shader now runs in full precision.

**Stutter and speed**
- Three pieces of the port's own code that made the game thread stop now and then: a search through all
  game objects, reading the memory map on every request, and a wide-screen walk while levels load.
- Shaders and pipelines are built in small portions instead of stopping the game
  (`vulkan_async_translation_budget_ms`, `vulkan_async_end_wait_ms`).
- After a loading screen the screen stays black, for up to 8 seconds, until the new level is complete, instead of
  showing black objects (`vulkan_async_load_hold_ms`). The level and its sound wait as well, except in network
  games.
- Memory copies move in front of the open render pass instead of cutting it (`vulkan_hoist_uploads`).
- Vertices are read directly, simple shader maths is shorter, and waiting threads sleep
  (`vulkan_direct_vertex_fetch`, `vulkan_fast_shader_math`, `gow2_gpu_wait_sleep_us`).

**Menus and controls**
- Device Options made for touch and a gamepad, without the settings that do nothing on a phone. The game
  pauses while the menu is open or the app is in the background.
- Frame rate: 30, 45, 60 or Unlocked. The limit is only a limit; it no longer drops to 30 by itself.
- Resolution 540p, picture shape, enlarging filter and GSR sharpness settings.
- FXAA on the 3D scene only, so text stays sharp.
- Battery temperature next to the frame rate (both off by default), skip intro videos, a restart question for settings that need
  one, turning the screen with the phone, and a new icon.

## Measurements

Same view, 30 fps, 720p with FXAA, about 35 seconds per run, power taken from the battery on top of a USB
cable. Differences under 0.2 W are noise.

| Enlarging filter | Difference from bilinear |
|---|---|
| Snapdragon GSR | none measurable |
| AMD FSR 1 | about 0.8 W more |

540p instead of 720p used about 0.3 W less. FXAA cost nothing measurable. In play, frames longer than 50 ms
went from 19.6 to 1.6 per 1000 after the stutter fixes (540p, two different play sessions).

## Still open

- The phone's own driver crashes.
- The grenade fix held in play, but there has been no systematic long test.
- The road paint and green edge fixes were not confirmed on the exact spots where the faults were seen.
- The first time an effect appears it can still cause a short stutter, and the first load of a level can take a few
  seconds longer.
- Only campaign play was tested. The changes to the shared runtime are off on Windows and Linux by
  default, but this fork was not built or tested there: use the original project on a PC.

The settings named above are in `gow2.toml` in the app's files folder.
