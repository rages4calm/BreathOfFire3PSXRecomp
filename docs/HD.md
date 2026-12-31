# HD pictures

People, monsters, bosses, dragons, places (with their moving water and lava, and the things that stand about in them), faces, spells, menus, letters and the title screen with four times the detail in each direction. They are made on your own PC from your own disc: no pictures come with the game, and none are downloaded.

**For Windows and Linux.** The app for Android does not have it.

## How to get them

1. In the Companion, open the page **Picture** and press **Make the HD pictures**.
2. Wait. The bar shows how far it is. You can stop, and go on later where it stopped.
3. Turn on **HD pictures**, on the same page or in the game (Esc). They show from the next place you enter. After that you can switch them off and on in the game at any time and compare.

You do this once. An update of the game keeps them.

**Made them before version 1.3.3?** Press **Make the HD pictures** once more, for clear letters, numbers and icons. Only those are made again, in less than a minute on a fast card.

**Made them with version 0.9.0?** Do the same. It takes a few minutes, because more is new since then: the menus, the letters, the title screen, the spells and the sparks of every hit, things that stand about on the maps, and the bosses that glow.

## What you need

- **A graphics card with Vulkan** and a recent driver. Almost every card of the last ten years has it. On Linux, the packages `libvulkan1` and `libgomp1` too (Fedora and Arch: `vulkan-loader`, and `libgomp` or `gcc-libs`); most systems have them.
- **Room on the drive:** about 3.5 GB, and 4 GB while they are made.
- **Time:** about 16 minutes on a fast card (an RTX 5070), and longer on others. The card is busy meanwhile, so don't play at the same time.
- **Your disc as `.cue` with its `.bin` files.** The Companion cannot look inside a `.chd`.
- **The OpenGL renderer**, which is the standard one.

In the game they cost little: about 400 MB more memory, and on our PC no lower frame rate.

## What stays as it was

- Movies.
- With a hack or a translation: whatever it drew itself. Everything it left alone is HD.

## If you don't like them

Turn **HD pictures** off, and the original is back at once. **Delete the HD pictures** frees the room. A [picture pack](PICTURES.md) you chose is always used instead.

## Your pictures are yours only

They are made from the game's art, which belongs to Capcom. Please don't share them.

## How it works

The Companion reads the pictures from your disc, puts each figure together as you see it in the game, enlarges it with [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) (the model for drawings), and then pulls the result back to the original's colours and shapes, so that nobody gets a new face. Then it cuts the figures apart again, the way the game wants them. Nothing on your disc is changed.

Letters, numbers, icons and the frames of windows are lines one dot wide, and the upscaler smears those. They are enlarged by a method of our own, which keeps every line and only makes it smooth.
