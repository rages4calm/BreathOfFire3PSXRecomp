# Robot player

Plays the game by itself, with no window and no sound, to test changes. It talks to the debug build over the toolkit's
remote control and reads the game's own memory, so it knows where it is and what is happening.

    python tools/build.py --disc "YOUR DISC.cue" --mode debug

| File | What it does |
|---|---|
| `bof3.py` | The `Game` class: buttons, walking, talking, exits, fights, saving, loading, screenshots, and tools to jump to any area or change the party |
| `explore.py` | Plays on without instructions: talks to everyone, tries every way out and notes when the story moves |
| `steady.py` | Walks in every area with plants and measures whether one changes its size or shape by itself, corner by corner |
| `card.py` | Turns a single save file into a memory card for testing |
| `names.json` | Names of areas, battles and characters, from [bof3-decomp](https://github.com/raulcorreia7/bof3-decomp) (CC0) |

Everything it writes (saves, states, screenshots) goes into the work folder you give it. Keep that outside this
repository.
