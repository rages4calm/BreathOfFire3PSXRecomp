# Marking bugs while playing

For whoever tests the game. No release has this switched on, and nothing in the game or the launcher can switch it on.

It is on while a file `diagnostics/on.txt` is in the game's folder. Then these keys never reach the game:

| Key | What it does |
|---|---|
| **B** | Marks this moment: a save state, one from up to a minute earlier, a picture of the window and the 3 seconds before it. "MARK 3" shows for a moment and play goes on. Also works over the settings menu |
| **N** | Asks for a one-line note about the last mark |
| **,** | Copies a text about the last mark, ready to send |

Everything goes into `diagnostics`. With Vulkan a mark has no pictures.

| Script | What it does |
|---|---|
| `update_copy.py ZIP FOLDER` | Unpacks a release into a tester's own copy, with the marking on. Settings, saves and marks stay, the program before it is kept as `.bak` with its `.execution.json`. It stops if the game or the Companion is open |
| `check_playtest.py` | Tests all of this: hidden, silent, in about 20 seconds |

Marks and save states hold game data. Keep them out of this repository.

`check_map.py things|places` checks the map of the Field Guide in all 200 areas against the game's own lists: everything there is to
find, taken and not taken, and where the party and the doors are. It needs a saved game in its work folder; see the top of the file.
