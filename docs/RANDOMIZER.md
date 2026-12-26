# Randomizer

Turn it on in the Companion on the **Randomizer** page, or in the Esc menu under GAME, **RANDOMIZER**. It takes effect at the
next start of the game, as a new game.

| Row | What it does | At first |
|---|---|---|
| Randomizer | everything below, as a game of its own | off |
| Seed | any text, up to 64 characters; empty: the game makes one up and writes it down | empty |
| Cupboards and drawers | what lies in the 104 cupboards, drawers, crates and other things to search | on |
| Chests and bags | what lies in the 163 treasure chests, bags and other finds | on |
| Shops | what is on sale; a weapon shop still sells weapons, and each thing keeps its price | off |
| What enemies leave behind | every kind of enemy leaves other things | off |
| Dragon genes | the 13 genes that lie somewhere change places | off |
| Spells learned by level | the characters learn each other's spells, healing in place of healing | off |
| What masters teach | the 43 lessons change places | off |
| Who fights together | the enemies of a map stand together in other groups | off |
| Music of places | towns, dungeons and the world map play each other's songs | off |
| Spoiler file | writes `spoiler.txt` into the save folder of the seed | off |

## The story can always be finished

Nothing the story needs is ever moved:

- **Story items** are handed over in scenes, and none of them lies in a chest or a hiding place. Every one of the 200 maps on
  the disc was read to make sure.
- **The five dragon genes that come with the story** stay where they are.
- **What a character can do from the start** stays, and so does Teepo's magic, which one early fight counts on.
- **Fights that belong to a scene** and all bosses stay as they are. No enemy leaves its map.
- **The fairies' shops** stay, because the fairy village counts what you made there.

Nothing is lost either: what is shuffled is dealt out again, so every single thing is still somewhere in the game.
`tools/rando/check.py` deals thousands of seeds with the tables of your own disc and checks each of these rules.

## Same seed, same game

The same seed with the same choices is the same game on every PC, so friends can play one side by side. The Esc menu shows the seed.

Each seed has its own folder, `saves/rando/<number>/`, with its memory cards and `seed.txt`, which holds the whole
placement. The next start reads that file instead of shuffling again, so an update never touches a game that has begun. Your
normal saves are not used and not changed: turn the randomizer off and they are back.

## With other options

- **Achievements** are off while it is on.
- **Hacks and translations:** it only runs with the original game, and says so.
- **The options of the Definitive Edition** go together with it. They are applied first and the seed goes last: item strengths and
  prices keep the option's values, and what lies where comes from the seed.
