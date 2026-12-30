# Mac

The game builds and runs natively on Macs with Apple silicon. There is no download for it: you build it yourself from this repository and your own disc. The Companion does not run on the Mac. The settings of the game itself are all in the game (**Esc**); what only the Companion does is missing: hacks and translations, HD pictures, backups of your saves, and updates.

## Build it

You need Xcode's command line tools and [Homebrew](https://brew.sh):

```sh
xcode-select --install
brew install cmake ninja python
git clone --recurse-submodules https://github.com/rages4calm/BreathOfFire3PSXRecomp.git
cd BreathOfFire3PSXRecomp
python3 tools/build.py --disc "path/to/Breath of Fire III (USA).cue"
bash tools/make_mac_app.sh build/release
```

The last line puts **Breath of Fire III** into Applications; name another folder after `build/release` to have it there instead. SDL3 is built into the program, and nothing of Homebrew is needed to play.

The first start asks for your disc (the `.cue` with its `.bin` files, or a `.chd`) and copies it. With a disc that does not work it says so and asks again. To use another copy later, empty the folder `disc` named below.

## Where things are

Disc, saves and settings are in `~/Library/Application Support/Breath of Fire III`. A new version of the app replaces only the app.

The app is signed for the Mac it was built on only. It contains code made from your disc, so please do not pass it on.

## What works

Tried on one Mac (M5 Ultra, macOS 27) with the American disc: the start of the game and its first battle, save states, widescreen, 3D at 4x and 12x, smooth motion, and the new trees, grass, sunlight and wind.

- **Read aloud** uses the Mac's own voice (`say`).
- **HD pictures** are made by the Companion, so they cannot be made on the Mac.
- **Not tried:** Macs with an Intel processor, the Japanese, French, German and British disc, controllers, RetroAchievements and Archipelago.
