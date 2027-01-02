<h1 align="center"><img src="docs/images/logo.png" alt="Breath of Fire III Recomp" width="720"></h1>

**Breath of Fire III** (PlayStation, **American, British, Japanese, French or German disc**) as a native game for Windows, Linux and Android: loading in moments, widescreen up to 48:9, 3D up to 16 times
sharper, smooth motion, save anywhere, rewind, a Field Guide with a map, a randomizer, Archipelago, music and picture packs, hacks and translations, and about a
hundred settings, all changed in the launcher or **while you play with Esc**. It is built on [psxrecomp](https://github.com/RetroPortingToolKit/psxrecomp) from your own disc.

**It plays like the original until you turn something on. Only the PlayStation's waiting is gone,** and even that you can have [back](#less-waiting). You never edit a file.

[**Download**](https://github.com/rages4calm/BreathOfFire3PSXRecomp/releases/latest) · [**Is it supported?**](#is-it-supported) · [**Android**](#android) · [Quick start](#quick-start) · [Japanese disc](#the-japanese-disc) · [French, German and British disc](#the-french-the-german-and-the-british-disc) · [Esc menu](#the-in-game-menu-press-esc) ·
[Features](#features) · [Controls](#controls) · [Launcher](#the-companion-launcher) · [**FAQ**](#faq) · [Every setting](docs/SETTINGS.md) · [Report a bug](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/new/choose)

**Discord:** `chrono.trigger` (project author) · [**R.A.I.D. — Retro AI Development**](https://discord.gg/Ad9BwSzctP)

<p align="center">
  <img src="docs/images/ultrawide-harbor.jpg" alt="The harbor of Parch in 32:9 ultrawide" width="98%">
</p>
<p align="center">
  <img src="docs/images/ultrawide-battle.jpg" alt="A lightning spell in battle, in 32:9" width="98%">
</p>

> **You need your own disc of the game.** No game data, BIOS, music, hack or translation is in this repository or in any release.

> **It is new, so please test it.** Every area of the game loads, and an automatic player reached the ending of the American game, with weakened
> enemies and other shortcuts. **No person has told us yet that they played it from start to finish.** Keep more than one save, and [tell us](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/new/choose) what breaks.

## Android

<p align="center"><img src="docs/images/android-box.svg" alt="Playing on Android? Read this first: speed, settings, mods, languages" width="100%"></p>

> ### <img src="docs/images/button-cross.svg" width="26" alt=""> Speed: will it run on my phone?
>
> It needs **Android 8 or newer on a 64-bit ARM phone**, tablet or handheld. We have no phone here, only an emulator, so this list is what players told us:
>
> | Device | What we know |
> |---|---|
> | **realme GT Master** | The music breaks up with **higher 3D sharpness** or a picture **wider than 4:3** |
> | **Samsung Galaxy S24+** | Touch buttons did nothing in 0.1.3. Changed in 0.1.4, no word since |
> | **Retroid Pocket Duo** | The music stuttered at **2x** with **Smooth motion** and **Glow**, and it got hot. 1.2.0 has changes for this, no word since |
> | **ASUS Zenfone 9** | The world map slowed down under clouds, less so in 4:3. 1.2.1 has a fix, no word since |
> | **Samsung Galaxy A54** | Thin lines on the ground with **Steady 3D** in 1.1.0, fixed in 1.2.0. The hand in menus moved by itself, fixed in 1.2.1 |
> | **Yours** | [Tell us](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/new/choose): its name, your 3D sharpness, and if it is smooth |
>
> **Choppy music usually means the phone cannot keep up.** The sound runs dry when the game falls behind. The settings below make it easier for the phone, so try those first.
>
> ### <img src="docs/images/button-circle.svg" width="26" alt=""> Settings: what should I choose?
>
> Tap **…** at the top, then **Settings**. Start like this:
>
> | Setting | Slow or choppy | Runs well? Try |
> |---|---|---|
> | **3D sharpness** | Original | 2x, then 3x or 4x |
> | **Picture shape** | Original (4:3) | Wide (16:9) or wider |
> | **Smooth edges** | Off | On |
> | **Smooth motion** | Original (30) | Smooth (60) |
> | **Glow**, **Close gaps** | Off | On |
> | **Rewind** | Off | On |
>
> **Change one at a time**, and play a minute after each. Switch the phone's **power saving off**, and let a hot phone cool.
>
> ### <img src="docs/images/button-triangle.svg" width="26" alt=""> Mods: do they work on a phone?
>
> **Yes, the same ones as on a computer.**
>
> - **Built in, nothing to download:** [cheats](docs/CHEATS.md), Warp to towns, the **Definitive** changes, the [randomizer](docs/RANDOMIZER.md)
> - **From your own file:** whole hacks and fan translations (page **Hacks & languages**), [music](docs/MUSIC.md) and [picture packs](docs/PICTURES.md) (page **Packs**)
> - **Archipelago:** you can join a room. Making one needs a computer
> - **Hacks, Definitive, randomizer and Archipelago need the American disc**
>
> We don't host or link any hack. Choose the file you downloaded, and the app makes a changed copy. Your disc file stays as it is.
>
> ### <img src="docs/images/button-square.svg" width="26" alt=""> Languages: is mine in it?
>
> **The language comes from your own disc.** You need the disc as a `.chd` or its big `.bin`.
>
> | Language | How |
> |---|---|
> | **English** | American disc, SLUS-00422, or British disc, SLES-01304 |
> | **Japanese** | Japanese disc, SLPS-00990 |
> | **French** | French disc, SLES-01319 |
> | **German** | German disc, SLES-01320 |
> | **Any other** | A fan translation you have, with the disc it was made for |
>
> The menus we added are in English. There is **no download with the game in it**, and please don't ask for one.

<p align="center"><b><a href="https://github.com/rages4calm/BreathOfFire3PSXRecomp/releases/latest">Get the app (.apk)</a></b> · <a href="docs/ANDROID.md">Install, touch buttons and saves</a> · Still choppy, or a button that does nothing? In the app: <b>Tools</b>, <b>Problem report</b>, and <a href="https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/new/choose">send it to us</a></p>

## Is it supported?

| | Supported? | How |
|---|---|---|
| **Windows 10 and 11** (64-bit) | **Yes** | [Quick start](#quick-start) |
| **Linux** (64-bit), Steam Deck | **Yes, new** | It starts on six distributions in our tests, and players have it running. Players run it on the Steam Deck too; we have none here to test on: [docs/LINUX.md](docs/LINUX.md) |
| **Android 8 or newer** (64-bit ARM) | **Yes, new: please test** | Players have it running on their phones; we ourselves can only try it in an emulator: [speed, settings, mods, languages](#android) |
| **Mac** (Apple silicon) | **Build it yourself** | No download, and no Companion: [docs/MAC.md](docs/MAC.md) |
| **Widescreen** 16:9, 21:9, 32:9, 48:9 | **Yes** | Page **Picture** |
| **Definitive Edition's changes**, one by one | **Yes, built in** | 14 switches on the page **Definitive** |
| **Whole hacks**, such as Definitive Edition 1.5 or Path of a Goddess 2.0 | **Yes** | Your own download, on **Hacks & languages** |
| **Fan translations** | **Should work** | Added the same way. We have not tried a real one yet: [tell us](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues) |
| **Randomizer, Archipelago** | **Yes, built in** | Their own pages |
| **RetroAchievements** | **Built in, Casual only** | No real unlock has been earned with it yet |
| **Controllers** | **Yes** | Xbox, PlayStation and others. Plug in and play, or change the buttons in the launcher. An old or unusual USB joystick: the page **Controller** sets it up with you, button by button |
| **Japanese disc** (SLPS-00990) | **Yes, new: please test** | The whole game in Japanese. [What is not in it yet](#the-japanese-disc) |
| **French disc** (SLES-01319) | **Yes, new: please test** | The whole game in French, at the speed of the American one. [What is not in it yet](#the-french-the-german-and-the-british-disc) |
| **German disc** (SLES-01320) | **Yes, new: please test** | The whole game in German, at the speed of the American one. [What is not in it yet](#the-french-the-german-and-the-british-disc) |
| **British disc** (SLES-01304) | **Yes, new: please test** | The whole game in English, at the speed of the American one. [What is not in it yet](#the-french-the-german-and-the-british-disc) |

### What works together

| | Original game | English hack | Translation |
|---|---|---|---|
| Widescreen, sharp 3D, smooth motion, save states, rewind | ✅ | ✅ | ✅ |
| Speed of text and battles, the page [Cheats](#cheats) | ✅ | ✅ | ✅ |
| Fixes, Field Guide, mouse, HD pictures, music and picture packs, stats and timer | ✅ | ✅ | ✅ |
| Read aloud and captions | ✅ | ✅ | ❌ |
| The switches of the **Definitive** page, Randomizer, Archipelago | ✅ | ❌ | ❌ |
| Clear descriptions, RetroAchievements | ✅ | ❌ | ❌ |

## The Japanese disc

<p align="center">
  <img src="docs/images/japanese.jpg" alt="The Japanese game in 16:9 with sharp 3D: a villager in McNeil talks to Ryu" width="98%">
</p>

Put a Japanese disc in on the page **Disc** and press **Play**: the launcher sees which game it is and starts the right program. Pictures, sound, loading, comfort, cheats, fixes, map,
guide, timer and the rest work as they do with the American disc. Its saves are kept apart, in `saves/japan`. Buttons are as on that disc: **circle** says yes and **cross** goes back,
and **Yes and back buttons** on the page **Game** changes that.

**Only with the American disc for now:** the page **Definitive**, randomizer, Archipelago, RetroAchievements, read aloud and clear descriptions. They need the
English texts or the numbers of that disc, so they are greyed out. The menus we added are in English.

## The French, the German and the British disc

They work the same way: choose your French (SLES-01319), German (SLES-01320) or British disc (SLES-01304) on the page **Disc** and press **Play**. The saves are in `saves/france`, `saves/germany` and `saves/britain`, and what is only for the American disc is the same list as above.
A copy with everything in one `.bin` works too.

**They run at full speed.** European televisions showed 50 pictures a second, so on a European PlayStation the whole game ran a sixth slower than in America. Here they have the American speed from the
start. **Speed of the European disc** on the page **Comfort** gives the original 50 back.

**Not together:** the randomizer and Archipelago, and achievements with either of them. **You don't have to remember this:** what does not fit
your choice is **greyed out and says why**. Each hack, translation, seed and room has saves of its own.

## Quick start

1. Download `breathoffire3-x.y.z-windows-x64.zip` from the [**latest release**](https://github.com/rages4calm/BreathOfFire3PSXRecomp/releases/latest) and unzip it into a folder of its own, one you can
   write to (not Program Files).
2. Run **Breath of Fire III Companion.exe**, choose your own **Breath of Fire III** disc (American, British, Japanese, French or German) and press **Play**. The disc is a `.cue` file with its `.bin`
   files beside it, or a `.chd`. It is checked once and never changed.
3. In the game press **Esc** (on a controller the **guide button**, or **both sticks pressed in**). Try **Picture shape: 16:9**, **3D sharpness: 4x** and
   **Smooth motion** first.

The Companion needs Microsoft's free [.NET 8 Desktop Runtime](https://dotnet.microsoft.com/download/dotnet/8.0) (x64); Windows offers the download if it is missing.
The game needs a graphics card with OpenGL 3.3. **No BIOS file is needed.**

Updates come from the Companion's **Updates** page and keep your saves and settings.

**Linux and Steam Deck:** open `BreathOfFire3-x.y.z-Linux-x64.AppImage`, or unzip `breathoffire3-x.y.z-linux-x64.zip`. Nothing else has to be installed.
The AppImage puts the game (about 510 MB) in a folder beside itself, so put it on the drive you want first, such as the SD card.
More in [docs/LINUX.md](docs/LINUX.md).

**Android:** open `breathoffire3-x.y.z-android-arm64.apk` on the phone or tablet, and choose your disc in the app. [What to know first](#android), and more in [docs/ANDROID.md](docs/ANDROID.md).

**RecompLauncher:** [RecompLauncher](https://recomplauncher.com) opens the Companion, with the disc you chose there and the saves you have. All settings are in the Companion and in the game. On Windows it needs the .NET 8 Desktop Runtime (above).

## The original and this, at the same spot

<p align="center">
  <img src="docs/images/new-graphics.jpg" alt="A village and the harbor of Rhapala: the original pictures on the left, the new graphics and HD pictures on the right" width="98%">
  <br><b>New in 1.0.0:</b> <a href="docs/GRAPHICS.md">new trees, grass, water and sunlight</a>, and <a href="docs/HD.md">HD pictures</a>. Each is a switch, and off until you turn it on. Windows and Linux.
</p>
<p align="center">
  <img src="docs/images/original-and-enhanced.jpg" alt="The world map near Wyndia: the original picture on the left, 16:9 with sharp 3D on the right" width="98%">
</p>
<p align="center">
  <img src="docs/images/original-and-enhanced-2.jpg" alt="A path on Mount Zublo: the original picture on the left, 16:9 with sharp 3D on the right" width="98%">
</p>

Without them it looks like the two pictures below the first: the characters keep their original pixels. The world behind them is drawn sharper, and at the sides you see more of the real map, never a stretched or mirrored one.

## The in-game menu: press Esc

Changes show at once. The menu has nearly everything the launcher has; choosing files and changing keys are in the launcher only.

<table>
  <tr>
    <td colspan="2" align="center"><img src="docs/images/esc-map.png" alt="In-game settings: the map of Wyndia, drawn from the game's own tiles"><br><b>Map</b>, here with all of Wyndia explored</td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="docs/images/esc-picture.png" alt="In-game settings: Picture"><br><b>Picture</b></td>
    <td width="50%" align="center"><img src="docs/images/esc-comfort.png" alt="In-game settings: Comfort"><br><b>Comfort</b></td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="docs/images/esc-guide.png" alt="In-game settings: Field Guide"><br><b>Field Guide</b></td>
    <td width="50%" align="center"><img src="docs/images/esc-definitive.png" alt="In-game settings: Definitive"><br><b>Definitive</b></td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="docs/images/esc-randomizer.png" alt="In-game settings: Randomizer"><br><b>Randomizer</b></td>
    <td width="50%" align="center"><img src="docs/images/esc-saves.png" alt="In-game settings: Save states"><br><b>Save states</b></td>
  </tr>
</table>

<details>
<summary><b>Show more pages (6)</b></summary>

<table>
  <tr>
    <td width="50%" align="center"><img src="docs/images/esc-fixes.png" alt="In-game settings: Fixes"><br><b>Fixes</b></td>
    <td width="50%" align="center"><img src="docs/images/esc-game.png" alt="In-game settings: Game"><br><b>Game</b></td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="docs/images/esc-reading.png" alt="In-game settings: Reading"><br><b>Reading</b></td>
    <td width="50%" align="center"><img src="docs/images/esc-archipelago.png" alt="In-game settings: Archipelago"><br><b>Archipelago</b></td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="docs/images/esc-jukebox.png" alt="In-game settings: Jukebox"><br><b>Jukebox</b></td>
    <td width="50%" align="center"><img src="docs/images/esc-stats.png" alt="In-game settings: Stats"><br><b>Stats</b></td>
  </tr>
</table>

</details>

**[Every setting, its choices and what it does](docs/SETTINGS.md)**

## Features

| | |
|---|---|
| **Picture** | [Widescreen up to 48:9](#picture) · 3D up to 16x · steady 3D · smooth motion · old-screen looks · colour-blind filters |
| **Less waiting** | [Fast loading and short fades](#less-waiting), on from the start · battles and text at any speed · straight to the title |
| **Play** | [Always run](#play) · fast or instant text · [text that goes on by itself](#play) · battle speed to 4x · random battles from none to 4x · experience and zenny to 16x · mouse |
| **Cheats** | [Nobody falls](#cheats) · endless AP · max stats · one-hit battles · items that stay · sure finds and thefts · any item or skill |
| **Saving and time** | [12 save states with pictures](#saving-and-time) · rewind · fast-forward · speedrun timer · lifetime numbers |
| **Help** | [Field Guide and map](#help) · warp to towns · compass for the Desert of Death · help with the small games · clear descriptions · enemy HP · things left to find |
| **Fixes** | [A freeze of the original game](#fixes-for-the-original) · wrong directions in the desert · bugs of battles, each with a switch |
| **New games** | [Definitive Edition's changes](#new-ways-to-play) · whole hacks and translations · randomizer · Archipelago multiworld |
| **Sound and reading** | [Music packs](#sound-and-reading) · jukebox with every song · text read aloud · large captions |
| **Services** | [RetroAchievements](docs/RETROACHIEVEMENTS.md) (Casual) · updates with one button · save backups · memory cards from emulators |

### Picture

- **Widescreen** in 16:9, 21:9, 32:9, 48:9 for three screens, or fitted to your window. Maps, battles and spells fill the sides with real picture. Menus and movies keep their shape.
- **3D sharpness** from the original to 16x, **steady 3D** (no wobbling walls), **straight textures** and **smooth edges**.
- **Smooth motion:** the game draws 30 pictures a second. This draws the ones in between, for 60. The game itself keeps its speed.
- **Looks:** television, Trinitron, curved television, arcade monitor, handheld, painted, scanlines, a soft glow, brightness and colour.
- **Comfort for the eyes:** less flashing, and filters for red-, green- and blue-blind players.

<p align="center">
  <img src="docs/images/ultrawide-cliff.jpg" alt="A cliff by the sea in 32:9" width="98%">
</p>
<p align="center">
  <img src="docs/images/ultrawide-world.jpg" alt="The world map near Wyndia in 32:9" width="98%">
</p>

<table>
  <tr>
    <td width="50%" align="center"><img src="docs/images/mine.jpg" alt="The start of the game in 16:9"><br><b>The mine, 16:9</b></td>
    <td width="50%" align="center"><img src="docs/images/plant.jpg" alt="The Plant in 16:9"><br><b>The Plant, 16:9</b></td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="docs/images/ragnarok.jpg" alt="The Ragnarok spell in 16:9"><br><b>Spells fill the whole width</b></td>
    <td width="50%" align="center"><img src="docs/images/station.jpg" alt="The station in space in 16:9"><br><b>The station, 16:9</b></td>
  </tr>
</table>

**Looks:** none, curved television and handheld.

<p align="center">
  <img src="docs/images/looks.jpg" alt="The same place with no look, as on a curved television and as on a handheld" width="98%">
</p>

### Less waiting

The PlayStation read everything from a disc, bit by bit, behind a black picture. Here nothing waits for a disc and the fades are short, from the first start:

| | PlayStation | Here |
|---|---|---|
| The menu opens | 1.5 s | 0.3 s |
| Through a door into a town | 3.8 s | 0.7 s |
| Through a door, with other music behind it | 5 to 6 s | 0.8 s |
| From START at the title to your saved game | 25 s | 5.5 s |

- **Loading** and **Transitions** on the page **Comfort** (**Esc**) bring the original waiting back, each on its own. Story scenes keep their own pace either way.
- Nights at an inn or a camp pass at the press of a button.
- **Opening: Skip** goes straight to the title.

### Play

- **Always run,** or twice as fast. The original makes you hold the button.
- **Text** fast or instant, **battles** 2x to 4x. The music keeps its speed.
- **Auto-advance text:** talks go on by themselves after 1, 2, 3 or 5 seconds, so you can lean back and watch. Questions wait for you.
- **Random battles:** none, a quarter, half, twice or four times as many. **Experience and zenny** from none to 16x.
- **Shared experience** for members who stay out, **changing the party** anywhere, a **bag that keeps itself in order**.
- **Study with masters** from the menu once you have met them.
- **Mouse:** point and click in the game's menus and battles, hold to walk. **Yes and back buttons** can be cross and circle, or circle and cross.

### Cheats

All off as shipped, on the page **Cheats** in the launcher and in the in-game settings (**Esc**), and they can be switched at any time.

| I want to... | Setting |
|---|---|
| walk in peace | **Random battles:** None |
| level up faster, or get rich | **Experience** and **Zenny:** 2x to 16x |
| never lose a battle | **Party health:** Nobody falls |
| cast without counting | **AP:** Never runs out |
| hit as hard as can be | **Max stats:** On, or **Enemies:** Fall at one hit |
| keep my items, and find more | **Used items:** Stay in the bag. **What enemies leave behind:** Always |
| never miss with Steal or Pilfer | **Steal and Pilfer:** Always |
| have any item, weapon, armor, accessory or skill | **Add items and skills:** lists in the in-game settings |

While Party health, AP, Max stats, Enemies or Add items and skills is changed, achievements do not unlock and a speedrun is practice.
**The whole list, with save states and the rest: [docs/CHEATS.md](docs/CHEATS.md)**

### Saving and time

- **Twelve save states** with pictures, anywhere, made to keep working when you update the game. The game's own saves on the memory card work as always and are the ones to keep for long.
- **Auto save** when you close the game, and straight back there at the next start, if you want it (off until you choose it).
- **Rewind** and **fast-forward** (1.5x to 5x).
- **Speedrun timer** with splits at every boss, and **lifetime numbers** for each save ([docs/STATS.md](docs/STATS.md)).
- **Your saves are backed up** by the launcher before each session.

### Help

- **Field Guide** in the settings menu. It reads your own game: what to do next, dragon genes, masters, fish, which enemies teach a skill with Examine, when they use it and how likely you learn it, what is left on this map and what can be lost for good. A button or key of your choice can open it, and another shows what to do next on the picture.
- **Map** in the settings menu, or at once with the M key. It is drawn from the game's own ground, walls and houses, and fills in as you walk. Opened and unopened chests, ways you have not taken, and every place you have been.
- **Warp**, off until you switch it on (page **Comfort**). On the world map, the first page of the settings takes you to a town you have been to. It stays shut where leaving would get in the way of the story.
- **Small games of the story** (the wood, the needle, the rope pull, the ship's engine, the well, the shisu): play them, be told how, or let them play themselves.
- **Desert of Death:** the right directions, a compass, or a short way.
- **Enemy HP** as a bar or a number from the first fight, and **descriptions** that say what a thing does in numbers.

<p align="center">
  <img src="docs/images/enemy-hp.jpg" alt="A battle where the enemy's HP shows as a number" width="80%">
</p>

### Fixes for the original

- **A freeze** when you speak to a guard at McNeil's manor is fixed from the start.
- With a switch each: the desert note that says west for east, Holy Mantle letting battles through, group heals that miss the leader on the world map, and extra
  turns that never stop.

### New ways to play

- **Definitive Edition's changes** by TheGreatBen and RoSoDude, each on its own: levels, spells, new skills, harder late game, better drops and more.
- **Whole hacks and fan translations** from your own download: `.xdelta`, `.ppf`, a `.zip` or `.7z` with one inside, or a disc you patched yourself. **Never patch your own disc file for
  this.** The launcher makes what it needs and your disc stays as it is.
- **Randomizer:** chests, bags, cupboards, shops, drops, dragon genes, spells, lessons, enemy groups and music, each with its own switch. Nothing the story
  needs is ever moved, so every seed can be finished ([docs/RANDOMIZER.md](docs/RANDOMIZER.md)).
- **Archipelago:** play with friends across many games. The client is in the game and the launcher takes you into a room ([docs/ARCHIPELAGO.md](docs/ARCHIPELAGO.md)).

### New and sharper graphics

- **New graphics** ([docs/GRAPHICS.md](docs/GRAPHICS.md)): trees and plants modelled anew, grass that bends in the wind, moving water, sunlight with real shadows. Four switches, all off by default, Windows and Linux (the wind on Android too).
- **HD pictures** ([docs/HD.md](docs/HD.md)): people, monsters, bosses, dragons, places, faces, menus and letters with four times the detail. The Companion makes them once on your own graphics card. Off by default, for Windows and Linux.

### Sound and reading

- **Music packs** ([docs/MUSIC.md](docs/MUSIC.md)) and **picture packs** ([docs/PICTURES.md](docs/PICTURES.md)) made by players. None is included.
- **Jukebox** with every song of the game, from your own disc.
- **Read aloud:** any voice installed in Windows reads conversations, battles and level-ups, with or without **large captions** ([docs/READ_ALOUD.md](docs/READ_ALOUD.md)).

## Controls

| Keyboard | PlayStation | | Shortcut | Key |
|---|---|---|---|---|
| Arrow keys | Directions | | **Settings** | **Esc** |
| X | Cross | | Fast-forward (hold) | Tab |
| S | Circle | | Rewind, when it is on | F8 |
| Z | Square | | Save states | F7 |
| A | Triangle | | Quick save / quick load | F5 / Shift+F5 |
| Q / W | L1 / R1 | | Window or full screen | Alt+Enter |
| E / R | L2 / R2 | | | |
| Enter | Start | | | |
| Right Shift | Select | | | |

**On a controller:** the **guide button**, **both sticks pressed in** or **Select+R1** opens the settings, where the save states are too. **Select+R3** rewinds when Rewind is on, **Select+L1** is fast-forward. **Quick save**, **quick load**, the **Field Guide**, **what to do next** and the **running** speed can have a button or key each. All of them can be other buttons, or one stick pressed alone: page **Game** of the settings, where you press the button you want, or two together.
Keys and buttons can be changed in the Companion, on the pages **Keyboard** and **Controller**.
**Music and sound effects** each have their own volume, on the page **Sound**.

## The Companion launcher

**Breath of Fire III Companion** checks your disc, changes every setting, sets keys and buttons, adds hacks, translations and packs, backs up saves and updates the game. It speaks **English** and **Brazilian Portuguese** (choose at the bottom left).

<table>
  <tr>
    <td width="50%" align="center"><img src="docs/images/launcher-play.png" alt="Companion: Play"><br><b>Play</b></td>
    <td width="50%" align="center"><img src="docs/images/launcher-picture.png" alt="Companion: Picture"><br><b>Picture</b></td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="docs/images/launcher-randomizer.png" alt="Companion: Randomizer"><br><b>Randomizer</b></td>
    <td width="50%" align="center"><img src="docs/images/launcher-comfort.png" alt="Companion: Comfort"><br><b>Comfort</b></td>
  </tr>
</table>

## FAQ

### Getting it running

**Which disc works?** The American version, SLUS-00422, the Japanese one, SLPS-00990, the French one, SLES-01319, the German one, SLES-01320, or the British one, SLES-01304 ([exact numbers](#disc-identity)). A `.cue` with its `.bin` files, or a `.chd`. The launcher checks it and
says what is wrong with any other. Please don't ask where to find one.

**I only have an `.iso`, `.pbp`, `.ecm` or `.img`.** These don't work. Make a `.cue` and `.bin`, or a `.chd`, from your own disc.

**It says my disc is wrong, but it is the right version.** It may be patched or a bad copy. The launcher compares it with the known good one. For a hack, choose the
plain disc on the **Disc** page and add the hack on **Hacks & languages**.

**Do I need a BIOS?** No. A free replacement (OpenBIOS) is included.

**Is this an emulator?** Not in the usual sense. The game's code was translated to C and compiled into a normal program. A small part still runs in a built-in
interpreter, and the console's picture and sound chips are recreated in software.

**Windows warns about an unknown publisher.** The programs are not signed. Compare the download with the `.sha256` file on the release page, then choose **More info**, **Run anyway**.

**RecompLauncher or VirusTotal shows a virus (Win95.Marburg).** We take this for a false alarm. One scanner of about 65 says so, VirIT, and it already did for 0.1.4, one of our first versions; the other 64 find nothing in the download. Marburg is a virus from 1998 that infects 32-bit programs, and the games here are 64-bit programs. We also looked at how the programs of 1.3.5 are built and found no sign of an infection. Looked at one by one, a single file can get a mark from one other scanner that goes by guesswork, without the name of a virus. You can [look at the report yourself](https://www.virustotal.com/gui/file/09456cdadf50742ad4d09c16dee0ad27f8a63a5d7f32fd59b8c0927acba107a6). Only take the game from our release page or RecompLauncher, and compare the `.sha256` file there. If **another** scanner names a virus, please [tell us](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/new/choose) which one and which file.

**The Companion does not start.** Install the .NET 8 **Desktop** Runtime, x64 ([link](https://dotnet.microsoft.com/download/dotnet/8.0)). And unzip the whole download first; it cannot run inside the zip.

**The game does not start, or the window stays black.** Update your graphics driver; the game needs OpenGL 3.3. Then make a [problem report](#the-project).

**It runs slowly.** Lower **3D sharpness** first, then turn off **Smooth motion** and the looks. If that does not help, send a [problem report](#the-project): it says how fast the game ran and where it was slow.

**The sound crackles.** Choose a longer **Sound delay** on the page **Sound**.

**Is there a version for Android, Mac or Steam Deck?** Android: yes, with touch controls: [what to know first](#android). The Linux version is for the Steam Deck too, and players run it there; we have none here to test on. For the Mac there is no download, but you can [build it yourself](docs/MAC.md).

**How do I update?** Companion, **Updates**. Or unzip the new version over the old one. Saves and settings stay. On Android, download the new APK from the [releases page](https://github.com/rages4calm/BreathOfFire3PSXRecomp/releases/latest) and install it over the old one; the app up to 1.0.0 does not find updates by itself.

**How do I remove it?** Delete the folder. The launcher keeps its own choices and your save backups in `%LOCALAPPDATA%\CompanionGames\breath-of-fire-3`.

### Saves

**Where are my saves?** In the `saves` folder beside the game: `card1.mcd` and `card2.mcd` are the two memory cards. With the Linux AppImage they are in the folder `Breath of Fire III Recomp` beside the AppImage ([versions up to 0.7.0](docs/LINUX.md#where-the-game-is): `~/.local/share/breath-of-fire-3-recomp`), and from RecompLauncher in its own data folder.

**Can I use my save from an emulator or a real memory card?** Yes. Companion, **Tools**, **Memory card 1: use a card file**. It takes `.mcr`, `.mcd`, `.mc`, `.srm`, `.gme` and `.vmp`. **Save
a copy** does the opposite. Save states from emulators don't work.

**Do my save states still work after an update?** Usually, yes. Now and then an update changes how the game works inside, and then the slot says **"From another version, does not load."** The saves you make at a diary always work, so make one before you update.

**I switched on the randomizer, a hack or a room, and my saves are gone.** They are safe. Each of these has saves of its own. Switch it off and yours are back.

### Playing

**Everything looks like the original. Where are the features?** All but the faster loading are off until you turn them on. Press **Esc**.

**How do I open the settings on a controller?** The guide button (Xbox or PS button), both sticks pressed in, or Select+R1.

**I walk without touching anything.** The stick of your controller is worn and no longer rests in the middle. Raise **Stick dead zone** on the page **Game** (**Esc**), or raise **Stick deadzone** on the page **Controller** of the Companion.

**My Steam Controller misses buttons, or a button opens a keyboard on the screen.** Steam is running and uses the controller at the same time. Either close Steam completely (right-click its icon beside the clock, **Exit Steam**), or add the Companion to Steam (in Steam: **Games**, **Add a Non-Steam Game to My Library**) and start it from there, so that Steam hands the buttons over properly.

**The buttons or sticks of my joystick are all mixed up.** In the Companion, page **Controller**, choose the joystick and start the guided setup. It asks for one button or direction at a time, and the game uses the result from its next start. On Windows and Linux.

**Can I turn off only the music, or only the sound effects?** Yes: **Music volume** and **Sound effects volume** on the page **Sound**, in the Companion or in the game (**Esc**).

**Can I use the back buttons of my controller or handheld?** If they send a signal of their own: in the game press **Esc**, page **Game**, choose **Controller: save states**, **quick save**, **quick load**, **fast-forward** or **rewind**, confirm, and press the back button. If it is taken for another button, your device makes it a copy of that one: change that in the device's own settings. Many others only copy another button, and Windows does not pass on those of an Xbox Elite. There, give a back button the job of another one in the maker's own app.

**Are there cheats?** Yes, as settings on the page **Cheats**: [docs/CHEATS.md](docs/CHEATS.md).

**A setting is greyed out.** It does not go with something you switched on. The row says with what.

**Can the randomizer lock me out of the ending?** No. Nothing the story needs is moved. It is checked over thousands of seeds.

**Is this the Definitive Edition hack?** Both ways work. Its changes are switches for the original game, and the whole hack runs too once you have downloaded it. It has no new script.

**Is there a better translation of the script?** Not in here. The original English is the default. You can add a fan translation you have.

**Can I play in Japanese?** Yes, with your own [Japanese disc](#the-japanese-disc).

**In French?** Yes, with your own [French disc](#the-french-the-german-and-the-british-disc).

**In German?** Yes, with your own [German disc](#the-french-the-german-and-the-british-disc).

**In Spanish?** The game never came out in Spanish. With a fan translation you have, and the disc it was made for (usually the British one, SLES-01304), yes: on Windows, Linux and Android. See the next two answers.

**With the British disc?** Yes, with your own [British disc](#the-french-the-german-and-the-british-disc), SLES-01304.

**Can I add a fan translation?** Yes, on the page **Hacks & languages**. Each one is made for one version of the disc: choose that disc first, then add the patch. One made for the British disc does not work with the American one.

**Do achievements work?** They are built in, in Casual mode, and were tested with a stand-in for the site only. Hardcore is not possible with save states and rewind. If one unlocks for you, please tell us.

### Picture and sound

**Why do menus and movies stay 4:3?** They were drawn for that shape, and nothing here is stretched.

**In 32:9 or 48:9 a map ends in one colour at the side.** That is where the original map ends. There is nothing behind it on the disc.

**The characters still have big pixels.** They are pictures, not 3D. On Windows and Linux, make the [HD pictures](docs/HD.md) once: people, monsters and places get four times the detail. **Texture filter** only softens them, and a [picture pack](docs/PICTURES.md) can replace them.

**Smooth motion goes only to 60?** Yes, for now, also on faster screens.

**Does the game run too fast on my 144 Hz screen?** No. It keeps the console's speed on any screen.

**How do I add music?** Companion, **Packs**, **Add a pack**. How to make one is in [docs/MUSIC.md](docs/MUSIC.md).

### The project

**Is it finished?** Not quite. Everything on this page is in it and it gets repairs often, but no person has told us yet that they played it from start to finish.

**I found a bug.** Thank you! Companion, **Tools**, **Problem report** writes a text file with the game's log and your settings and opens it. Then [open an issue](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/new/choose) and paste it there.
The form also asks for your version, your device and how to make it happen: without those we can rarely find a fault. Folder names, room and slot names are taken out, and nothing is ever sent by itself. **Please never attach disc files.**

**I have an idea.** [Open an issue](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/new/choose) or say it on Discord.

**Is it free?** Yes, always. The toolkit's licence allows no paid downloads. If someone asks you for money for it, it is not from us.

**Is it legal?** No file of the game is included. You bring your own disc.

**Was AI used?** Yes. The code, tools and documents were written with Claude. The game's pictures, music and text are Capcom's originals, read from your own disc. The icon was made by a player with Google's Gemini, from the III of our logo.

**Are there more of these?** Yes: [Breath of Fire](https://github.com/rages4calm/BreathOfFireSNESRecomp) and [Breath of Fire II](https://github.com/rages4calm/BreathOfFire2SNESRecomp).

## Disc identity

| | American | Japanese | French | German | British |
|---|---|---|---|---|---|
| Disc | Breath of Fire III (USA), SLUS-00422 | Breath of Fire III (Japan), SLPS-00990 | Breath of Fire III (France), SLES-01319 | Breath of Fire III (Germany), SLES-01320 | Breath of Fire III (Europe), SLES-01304 |
| Publisher | Capcom | Capcom | Capcom | Capcom | Capcom |
| Data track (Track 1) | 442938048 bytes | 442768704 bytes | 442716960 bytes | 442862784 bytes | 442806336 bytes |
| CRC32 | `4d5b0d4b` | `5a25c36d` | `1b1d4284` | `6d3536ac` | `53a45e38` or `08a881dc` |
| SHA-1 | `5745d9dde965ed0ec673ba071deb762355fa3e1a` | `28175659e1cfdc5855cf306888eae367a5898adc` | `a3bbddbf9f638481759a7459e89fe6a5c18e69de` | `3cbb6d99dc29c9ad039aca04c6c47f9fc713b0b3` | `9ce923228ddb90fbc16310a7f1a49c5e4f2dc6ec` or `43c44794e1efc180cae069b3348e9cbc92e5fc0a` |
| SHA-256 | `94835d58c8b19c39b551039010ee9669861f1421958002b2f6927bb2d50f2f55` | `b676d60dd5e8a8007f14227c1c5f168401032c04e1f27e96571d4c30cf7bd901` | `3f9ee19ac8adf3113520df1e304aa50559fe387394f9dce52441fb7908ffbb41` | `2835767c8acf6aa3571067b63289feebce6322b9589dc762443d972ede938304` | `fa7545e1ea69d939c6f9b0c665b5fcfd9c8d9de75481569f606774c3ccb825fd` (the second) |

## All documents

[Every setting](docs/SETTINGS.md) · [Cheats](docs/CHEATS.md) · [Linux](docs/LINUX.md) · [Mac](docs/MAC.md) · [Android](docs/ANDROID.md) · [Randomizer](docs/RANDOMIZER.md) · [Archipelago](docs/ARCHIPELAGO.md) ·
[RetroAchievements](docs/RETROACHIEVEMENTS.md) · [Stats and timer](docs/STATS.md) · [Read aloud](docs/READ_ALOUD.md) · [New graphics](docs/GRAPHICS.md) · [HD pictures](docs/HD.md) · [Music packs](docs/MUSIC.md) · [Picture packs](docs/PICTURES.md) ·
[Changes in each version](CHANGELOG.md)

## Building (developers, Windows)

You need Git, Python 3.11 or newer, and the toolkit's [Windows compiler package](https://github.com/RetroPortingToolKit/RetroPorting-Toolchains/releases) with its `bin` folder on PATH.

```
git clone --recurse-submodules https://github.com/rages4calm/BreathOfFire3PSXRecomp.git
cd BreathOfFire3PSXRecomp
python tools/build.py --disc "path/to/Breath of Fire III (USA).cue"
```

Your disc is only read, never copied or changed. No BIOS file is needed: the build uses the toolkit's free OpenBIOS. The game is written to `build/release`.

The Japanese, French, German and British games are programs of their own from the same source: the same command with `--region japan`, `france`, `germany` or `britain` and that disc, written to
`build/release-japan` and so on. `tools/package.py` needs all five.

**A little less work for the processor (PGO).** Our Windows and Linux games for the American disc are built with it: the same command with `--train` writes a game to `build/train` that counts what it does while you play. Close it normally, merge its `.profraw` file with `llvm-profdata merge -o usa.profdata FILE`, and build again with `--profile usa.profdata`. In our measurements the game then needs about a tenth less processor time. Without a profile the game is the same, only not as well sorted. Merge the whole profile: with `-sparse` the program grows by half.

`python tools/package.py` then makes the player zip in `dist`. It also builds the launcher, which needs the .NET 8 SDK and the Companion Launcher packages (see [launcher/README.md](launcher/README.md)).

## Credits

- [psxrecomp](https://github.com/RetroPortingToolKit/psxrecomp) by mstan and contributors: the toolkit
- [bof3-decomp](https://github.com/raulcorreia7/bof3-decomp) by raulcorreia7 and contributors: the decompilation used as a map
- [bof3-notes](https://github.com/glitch-in-the-herring/bof3-notes) by glitch-in-the-herring: game formulas and file notes
- [bof3-wiki](https://github.com/kerokline/bof3-wiki) by kerokline: file formats and sound
- Breath of Fire III: Definitive Edition by TheGreatBen, with Faster Learning by RoSoDude: the changes on the Definitive page, rebuilt from their numbers. No file of the hack is included
- [rcheevos](https://github.com/RetroAchievements/rcheevos) by the RetroAchievements team: checking achievements
- [dr_libs](https://github.com/mackron/dr_libs) by David Reid and [stb_vorbis](https://github.com/nothings/stb) by Sean Barrett: reading the sound files of music packs
- [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) by Xintao Wang and others, with [ncnn](https://github.com/Tencent/ncnn) by Tencent: enlarging the pictures for HD pictures
- [font8x8](https://github.com/d7samurai/font8x8): the public-domain letters of the in-game settings menu
- [Archipelago](https://archipelago.gg) and its contributors: the multiworld randomizer
- [g8x0](https://github.com/g8x0): fixes for Archipelago, the speedrun timer and the problem report
- [fiasse1](https://github.com/fiasse1): the icon, and many good reports from a phone

Naming them does not mean they endorse this project. Breath of Fire III is © Capcom. This project is not affiliated with or endorsed by Capcom.

## Community and contact

Discord: **chrono.trigger**

[**R.A.I.D. — Retro AI Development**](https://discord.gg/Ad9BwSzctP) · a Discord for AI-assisted retro reverse-engineering, decomp & recomp. I post my work there; join to discuss this project and the others.

[**Gaia Labs**](https://discord.gg/kmcDSSrYXD) · prefer games the old-fashioned way, with disassembly and ROM hacks? Check out my friends' Discord.

## License

This project's own source is under the license in `LICENSE`. The toolkit and other components have their own terms. None of them covers the game data, which is not distributed here.
