# The shader list

`src/data/shader_list.bin` lets the Android app prepare the known shaders before the first game instead of while
playing. It holds no shader code: only where each shader lies in the player's own game files, the vertex layout words
the game fills in when it loads a vertex shader, and the pipelines (render states) the shaders are used in. At the first
start `src/gow2_shader_list.cpp` reads the shaders from there and checks each one by its hash.

To make a longer list after more has been played on a phone:

1. Copy `4D53082D.xsh` and `4D53082D.fbo.signs.vk.xpso` from `files/gow2/cache/shaders/shareable` of the phone. The
   `.xsh` file holds the game's code: never commit it.
2. Join the files of several phones with `merge_stores.cpp`.
3. Build and run `find_shaders.cpp` with the `.xsh` file and a list of the package files (`GearGame/CookedXenon/*.xxx`
   and `GlobalShaderCache-Xbox360.bin`).
4. `make_list.py <places> <.xsh> <.xpso> src/data/shader_list.bin <new player .xpso>`
   The last one is the file of a phone that started without the list and played the first level. Its pipelines go to
   the front, the others follow in the order of the campaign.

Phones prepare the new entries at the next starts, each for a limited time (`vulkan_shader_prepare_seconds`).
