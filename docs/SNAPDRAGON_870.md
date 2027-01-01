# Snapdragon 870 (Adreno 650) build

What this fork changes, how to set it up, what was measured and what is still open. Unless it says
otherwise, everything here was tested on a POCO F3 (Snapdragon 870, Adreno 650, Android 13, MIUI) in
December 2026. Since 0.4.23.1 a second phone was tested as well, see [OnePlus 10T](#oneplus-10t). The
Snapdragon 865 and 865+ have the same GPU as the 870, but nobody has tested them yet. Other phones are
untested too.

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

The OnePlus 10T (Adreno 730) runs the game with the driver it ships with.

## Free up space after setup

The app copies the game into its own storage. Once the game starts, you can delete the game folder or `.iso`
that you put on the phone yourself; the folder takes about 6 GB. Keep a backup on your PC. Do not delete
`Android/data/io.github.mantst.g2native`: that is the copy the game runs from, and uninstalling the app removes it.
If you copied the game straight into that folder over USB, there is no second copy to delete.

## Default settings

1280x720 rendering, FXAA, Snapdragon GSR to enlarge the picture, a 30 fps limit, and the Low preset of the
game's own quality settings. All of it can be changed in **Device Options** (the gear, or press L3 + R3).

These are the defaults on every Android phone, although they were chosen on an Adreno 650. A faster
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
- The app could crash while closing, and after **Quit game** the next start said that the game had closed
  unexpectedly (0.4.23.1).
- The picture turned grey while a controller was in use, from Android's own highlight over the game
  (0.4.23.1).

**Stutter and speed**
- Three pieces of the port's own code that made the game thread stop now and then: a search through all
  game objects, reading the memory map on every request, and a wide-screen walk while levels load.
- Shaders and pipelines are built in small portions instead of stopping the game
  (`vulkan_async_translation_budget_ms`, `vulkan_async_end_wait_ms`).
- While a new effect is being built, at most one picture is held back; it was three, which could be felt as a
  freeze (`vulkan_async_max_held_frames`, 0.4.23.1). In return a new effect, such as an explosion, can look
  incomplete for a moment the first time. Set it to 3 in `gow2.toml` for the old behaviour.
- The graphics thread spends much less time checking and copying memory, and the audio thread sleeps instead
  of spinning (0.4.23.1).
- After a loading screen the screen stays black, for up to 8 seconds, until the new level is complete, instead of
  showing black objects (`vulkan_async_load_hold_ms`). The level and its sound wait as well, except in network
  games.
- Memory copies move in front of the open render pass instead of cutting it (`vulkan_hoist_uploads`).
- Vertices are read directly, simple shader maths is shorter, and waiting threads sleep
  (`vulkan_direct_vertex_fetch`, `vulkan_fast_shader_math`, `gow2_gpu_wait_sleep_us`).
  The shorter maths is for pixel shaders only (value 3): in vertex shaders (value 7, up to 0.4.23.3) it made helicopter
  blades disappear, because the game relies on infinity times zero being zero.
- Objects behind walls are left out (`gow2_hide_occluded`, 0.4.23.3). The game draws everything in view, hidden or not.
  The app shrinks the depth of a frame shortly before and leaves out what is surely behind it; moving objects get
  extra room. If something is missing in the picture, set it to `false` and report it.
- Shaders are built for the one byte order the game's vertices use (`vulkan_specialize_vertex_endian`, 0.4.23.3).
- The shaders of the story known so far are prepared once, before the first game (`src/data/shader_list.bin`). The
  list only says where each shader lies in your own game files; how it is made: `tools/shader_list/README.md`.
- What is prepared is kept for each graphics driver, for the last three used (`4D53082D.<driver>.vkpc`).
- The textures of a new scene are loaded over a few frames behind the loading picture
  (`vulkan_async_texture_budget_ms`).
- On the Adreno 650 and 730, memory that did not change is no longer sent to the GPU again every frame
  (`clear_memory_page_state`, 0.4.23.3). Other phones keep the safe setting: it was made for stretched characters
  seen on an Adreno 740.

**Menus and controls**
- Device Options made for touch and a gamepad, without the settings that do nothing on a phone. The game
  pauses while the menu is open or the app is in the background.
- Frame rate: 30, 45, 60 or Unlocked. The limit is only a limit; it no longer drops to 30 by itself.
- Resolution 540p, picture shape, enlarging filter and GSR sharpness settings.
- FXAA on the 3D scene only, so text stays sharp.
- Battery temperature next to the frame rate (both off by default), skip intro videos, a restart question for settings that need
  one, turning the screen with the phone, and a new icon.
- Touch: every button can be moved, resized or hidden (**Device Options** > **Touch** > **Edit button layout**),
  a target button aims and shoots with one finger, and the buttons have a new default layout (0.4.23.2).
- A notice, shown once, on phones that this fork was not tested on (0.4.23.2).
- The launch options page shows the GPU driver version of the last game start (0.4.23.2).
- Gamepad: the game gets the newest stick position; it used the average since the last frame, 12 to 13 ms old at 30 fps
  (`gow2_quick_sticks`, `gow2_quick_events`, 0.4.23.3).
- Gamepad: one dead zone setting per stick, 0.15, in place of the game's own fixed 0.3 (`pad_left_dead_zone`,
  `pad_right_dead_zone`, 0.4.23.3). Raise it if the camera or your character moves by itself.
- Touch: **Look sensitivity** works. A drag turns the camera by an angle, 100 degrees per screen height at 1x; before, an
  ordinary drag was already at full speed. The game's own invert setting does not act on touch drags
  (`gow2_touch_direct_look`, 0.4.23.3).
- Device Options has a black background. On the POCO F3 at 120 Hz the dark grey one changed its shade with every button
  press, because the phone jumps between 60 and 120 Hz (0.4.23.3).

## Reporting a problem

**Report a problem** is in **Device Options** > **System** and, for when the game does not start, on the
**Launch options** page (long-press the app icon; it also opens by itself after a crash). Since 0.4.23.2.

- **Open the report page** opens a new GitHub issue with the phone's details, the main settings, why the app
  last closed (Android 11 and later), and the errors and last lines of the log filled in. Write what happened
  and submit it. It needs a GitHub account, and the issue is public. Log lines about the network, the player's
  name and changed settings are left out.
- **Share last log** hands the whole log file to an app you choose. If you played online it can contain network
  addresses.

Nothing is sent until you send it yourself.

## Measurements

Same view, 30 fps, 720p with FXAA, about 35 seconds per run, power taken from the battery on top of a USB
cable. Differences under 0.2 W are noise.

| Enlarging filter | Difference from bilinear |
|---|---|
| Snapdragon GSR | none measurable |
| AMD FSR 1 | about 0.8 W more |

540p instead of 720p used about 0.3 W less. FXAA cost nothing measurable. In play, frames longer than 50 ms
went from 19.6 to 1.6 per 1000 after the stutter fixes (540p, two different play sessions).

Speed changes of 0.4.23.3, measured with its test builds in the busiest view we know (the hospital), player standing,
no frame limit, one or a few runs each:

| Change | POCO F3 | OnePlus 10T |
|---|---|---|
| Hidden objects left out, 720p | about 29 to 42 fps | about 40 to 54 fps |
| Memory not sent again | about 28 to 31 fps (720p) | about 31 to 42 fps (540p) |

The gains differ from place to place: in an open view little is hidden.

## OnePlus 10T

Snapdragon 8+ Gen 1, Adreno 730, 8 GB, Android 15, the phone's own driver, 720p. Tested with 0.4.23.1 test
builds.

- Three play sessions, 41 minutes together, without a crash. The 30 fps limit was held 99 % of the time. With
  the 45 fps limit the average was 43 and it was held about 77 % of the time, down to 30 in the heaviest moments.
- A steady 60 fps is out of reach in heavy scenes. The busiest view we found went from about 28 to 33 fps with
  0.4.23.1. There the processor is the limit, not the GPU, so a lower resolution helps little.
- The phone gets warm without a limit. 30 or 45 fps is a better choice than 60.

## Not enough memory

A Samsung Galaxy Tab A8 (Unisoc T618, Mali-G52, 2.5 GB of usable memory) reached the main menu and then stopped
each time: Android ran out of memory at least once. A device this small cannot run the game.

## Still open

- The phone's own driver crashes.
- Leaving out hidden objects was played on both phones, but not in every level.
- Device Options leaves a line a few pixels wide at the left and right screen edge where the game shows through (0.4.23.3).
- The grenade fix held in play, but there has been no systematic long test.
- The road paint and green edge fixes were not confirmed on the exact spots where the faults were seen.
- The first time an effect appears it can look incomplete or cause a short stutter, and the first load of a level can take a few
  seconds longer.
- Only campaign play was tested. The changes to the shared runtime are off on Windows and Linux by
  default, but this fork was not built or tested there: use the original project on a PC.

The settings named above are in `gow2.toml` in the app's files folder.
