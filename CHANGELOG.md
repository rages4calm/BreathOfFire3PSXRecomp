# Changes in each version

## 1.3.7

Two reports by fiasse1.

- **No more holes in walls with Smooth motion** ([#48](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/48)). In some scenes where the camera turns or rises, such as the one on the stairs of Angel Tower, the sky flickered through the walls in triangles. A wall tile that stands exactly upright in one picture and a little slanted in the next lost half of itself in the picture that Smooth motion draws in between. It could happen with every upright tile, on Windows, Linux and Android.
- **A new icon** ([#47](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/47)): the III of the logo, so this game is easy to tell from the other Breath of Fire games. The app, the Companion and the game all have it. The idea and the picture are by fiasse1.

## 1.3.6

The Field Guide knows the skills of enemies, an idea by Black-Wren ([#45](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/45)).

- **Skills to learn on this map:** every skill that **Examine** can teach you here, which enemy uses it, when (from which round, at how much HP, after which hit, every turn or one turn in four) and how likely you learn it, for Peco too. It all comes from the game's own rules, so it is right for your disc, for the page **Definitive** and for a randomizer seed.
- **Skills of enemies:** the same for the whole game. Choose a skill and see all enemies that use it, with their level and where they are. It says too which ones you only meet in a fight of the story.
- **Two traps it tells you about:** someone without a free place among their skills never learns one, and many weak enemies do nothing but attack while another one leads them with Influence.
- **Things left to find** (page **Comfort**) counts these skills too, and so does the map.

## 1.3.5

The buttons on a phone's screen, after a report by fiasse1 ([#44](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/44)). We went through every screen of the game that takes buttons.

- **Masters and the faeries' village:** the app took their screens for walking around and showed Talk, Run, Menu and Action. Now it shows **Select** and **Back**.
- **□ is only there where it does something,** and says what: **Remove** where equipment or a skill can be taken off, **Save** where a dragon gene splice can be kept. In all other menus and in battle it is gone.
- **Screens that need every button show every button,** each with its PlayStation sign: writing a name or a word for the faeries, the game's own page where you choose your buttons (○ and START were missing there), and three of the story's small games.
- **With a mouse,** a right click now goes back in the screens of the masters and the faeries too.

## 1.3.4

- **The Flower Jewel cannot be sold by mistake, and the message about it is gone** (reported in [#6](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/6), thanks SuperNabas). With **Things left to find** (page **Comfort**) switched on, a message about the Jewel came up in every shop and at every camp. Now the game itself refuses to sell it, as it does with the fishing rods, until Meryleep has it. The fairies' copy shop no longer takes it either, because copying can go wrong there. With the option off nothing changes: the Jewel can be sold as in the original.

## 1.3.3

- **New option: Auto-advance text** (page **Comfort**, asked for in [#41](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/41), thanks hyperspeedgx). Talks go on by themselves 1, 2, 3 or 5 seconds after a page is written out, so you can lean back and watch. A button still goes on at once, and questions wait for your answer. With **Read text aloud** it also waits for the voice. It is off until you choose it.
- **HD pictures: clear letters, numbers and icons** ([#42](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/42), thanks ppatt2013). The upscaler smeared lines that are only one dot wide. Letters, numbers, icons and window frames are now enlarged in another way, which keeps every line and makes it smooth. **If you have the HD pictures already:** page **Picture**, press **Make the HD pictures** once more. Only these are made again, in less than a minute on a fast card.
- **How to add a fan translation on Android** is now in the [Android guide](docs/ANDROID.md#a-fan-translation-spanish-for-example) ([#43](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/43)).

## 1.3.2

- **New option: A night at camp** (page **Comfort**, asked for in [#40](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/40), thanks SuperNabas). Whoever falls in battle has a lower maximum HP afterwards, and a night at an inn brings it back. **Like an inn** lets a night at camp do that too, for everyone. It is off until you choose it. The camps on the way through the Desert of Death stay as they are: the story counts on how tired everyone is there.

## 1.3.1

Three reports from SuperNabas ([#6](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/6)). This time we went through the whole game by program for each of them, not only the places in the reports.

- **The map of the Field Guide shows everything there is to find.** We checked all 200 maps of the game against its own lists.
  - **Dragon genes** have a mark of their own, a count and a line in the legend, before and after you take them. That is all 13 that lie somewhere.
  - **Other things the story puts somewhere** are marked too: the parts of the ship, the Flower Jewel, the gear for Beyd and a few more. So are the bags and the cupboard that fill up again with every visit.
  - Chests and bags are counted at once for all rooms of a place, and also after loading a save state made somewhere else. Before, a room counted only once you had been in it.
  - Ways that lead somewhere else as the story goes on count as known once you have taken them.
  - Eighteen places had a wrong, misleading or missing name: the road below the mountains in Eastern Wyndia was called "Rhapala: a hut", for example.
  - A place you visited with an older version shows its genes the next time you go there.
- **Things left to find** counts dragon genes too.
- **Spells can no longer spoil the ground.** Silence, Barrier, Sleep, Iceblast and others draw coloured lines, and the game leaves one byte of those lines unset. With bad luck the picture chip read the rest of such a line as other commands, which could change the ground until you left the area. This comes from the original game. We cast every ability of the game that can be cast, visited 199 areas and ran through all 55 set fights: no faulty drawing command is left.
- **Trees keep their shape** while you walk with **Steady 3D**: the middle of a tree did not move along exactly with its edges. And with **Wind in the trees** but without Steady 3D, trees no longer pulse while you stand still.

## 1.3.0

- **The British disc works** (SLES-01304, asked for in [#37](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/37)). It is the whole game in English, with a program of its own beside the others, at the speed of the American game. **Speed of the European disc** on the page **Comfort** gives the original 50 pictures a second back. What still needs the American disc: the page **Definitive**, the randomizer, Archipelago, RetroAchievements, read aloud and clear descriptions.
- **Hacks and translations for other discs than the American one.** Until now a patch only worked with the American disc. Now it works with the disc it was made for: choose that disc, then add the patch on the page **Hacks & languages**. It has saves of its own.
- **Fixed:** after changing to a disc of another country, a hack or translation you had chosen stayed switched on for a game it was not made for.

## 1.2.3

- **Battles in a wide picture: no more flicker while you choose a target** ([#38](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/38), thanks fiasse1). With Heal, Purify, Remedy, a Healing Herb and others, the closed list could stay or flicker at the right edge. The part that moves windows out of a wide picture lost its place among the game's drawing commands. Now and then it even bent the link from one command to the next, so the drawing went on in the wrong place: that explains the striped ground, and very likely the crash in the same report. It happened on Windows, Linux and Android, in every picture wider than 4:3.
- **Android: Super Combo shows all four buttons.** While it asks for them, the touch buttons carry the PlayStation's signs, circle included, which was missing in battles. For those signs all the time: gear button, **Touch controls**, **Labels**, **PlayStation**.

## 1.2.2

- **RecompLauncher opens the Companion now**, not the game by itself, so every page and every setting is there too. It takes the disc you chose in RecompLauncher and the saves and settings you have there. On Windows it needs the free .NET 8 Desktop Runtime, as the Companion always does; Windows offers the download if it is missing. Updates still come from RecompLauncher.
- **The Companion tells you about new versions more reliably** (asked for in [#6](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/6), thanks SuperNabas). It asked GitHub once at the start and said nothing when that did not work. Now it asks again later, a new version gets a button beside **Play**, and the page **Updates** says when it last asked and what came of it.
- **Tools that take long have a Stop button**, such as making the HD pictures. What is done already is kept.
- **Fixed on Android and Linux:** a page of the Companion opened as far down as you had scrolled on the page before.

## 1.2.1

- **The hand in the game's menus no longer moves by itself** ([#33](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/33), thanks amnher). After a tap in the settings menu, the game took that tap for one in its own menu and moved the hand there, for example in the camp. The same could happen with a mouse, and when the picture changed its shape. Tapping and pointing in the game's own menus work as before.
- **Clouds on the world map cost much less** ([#32](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/32), thanks fiasse1). Their shadows were sent to the graphics chip piece by piece, more than a hundred times a picture; now the pieces go together, in Smooth motion's extra pictures too. The picture stays the same. This was the likely reason for the slowdowns and the stuttering music on phones, most of all in a wide picture with Smooth motion. Measured on a PC, not on a phone.
- **Loading set to Original:** music streamed from the disc could stay silent. Found and fixed in psxrecomp.

## 1.2.0

- **Trees and people no longer tremble, and the new graphics no longer flicker** ([#25](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/25), thanks S-czak171, who found the causes and sent the fixes this is built on).
  - With **Steady 3D**, trees, plants, jars and people now stand on the ground as exactly as the ground itself moves. Until now they jumped from one whole dot of the PlayStation's picture to the next while everything around them glided.
  - **Sunlight and shadows:** single tiles no longer turn dark while you walk, roofs and slopes included. Several people close together no longer cut pieces out of each other's shadows, jars and pots get light and shadow of their own, and people keep the colours they are drawn in. In areas and fights under the open sky a soft shade takes the place of the black circle under their feet; indoors and on the world map the circle stays.
  - **Living grass and water:** bare ground keeps more of its own pattern, and straw and ripe corn stay clear.
  - **Wind in the trees** blew several times too fast. Now it is a breeze, and the treetops sway without jerks.
  - **Smooth motion:** the shadows of clouds on the world map glide, and in the wide picture they no longer stop at the old edge.
- **A disc that does not work is named.** Started from RecompLauncher or without the Companion, the game closed without a word when it got another disc, such as the British one (SLES-01304). Now it says which disc that is and which ones work.
- **Auto save after loading a save state in the middle of a conversation.** Closing the game before the party could walk wrote no auto save.
- **Mac, built from source** ([docs/MAC.md](docs/MAC.md), [#18](https://github.com/rages4calm/BreathOfFire3PSXRecomp/pull/18), thanks flikQ): the game builds and runs on Apple silicon.
- **Steam Deck and Linux: HD pictures are made again.** The Companion said there was not enough room on the drive, because it looked at SteamOS's own small partition ([#22](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/22), thanks drazkazama). It now looks at the drive the game lies on.
- **Android: opening the Map no longer breaks the picture** ([#24](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/24), thanks Zanshou). The settings menu was drawn over the pictures the game keeps in its video memory, so walls, ground and letters were gone after closing it.
- **Android: save states and the Map keep the right pictures.** In our emulator, reading the video memory back brought old pictures into it. The Map stayed black, and a save state made after that loaded with a broken picture. We don't know if real phones do this too. A save state that is already broken this way stays broken: load an older one, or the game's own save.
- **A safeguard for the lighthouse** ([#28](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/28)). One player lost all graphics there, letters and windows too. We could not make it happen here, but the one way the game itself can overwrite them is closed now, and the log names it when it happens.
- **The map no longer stands still after you turn the view.** Turning the view to the left stopped the map in every place: it showed where you had been, and nothing new appeared, until you turned the view to the right ([#6](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/6), thanks SuperNabas). The messages about things left to find stopped with it. Both go on now.
- **What to do next, and the Field Guide, at the press of a button** ([#30](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/30), thanks user185412). **Shortcut: what to do next** shows it on the picture, as after loading. **Shortcut: Field Guide** opens the guide and closes it again. Choose a button, two together or a key on the page **Game**, in the Companion or in the game (Esc). Both are off until you do.
- **A button for the running speed** ([#31](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/31), thanks user185412). **Shortcut: running** on the page **Game** switches between Always and Always, twice as fast, and says which one it is. Off until you choose a button or a key.
- **Battle: the hand no longer moves by itself after a tap or a mouse click** ([#20](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/20)). The game kept pulling it back to the place you had touched last, so choosing an enemy with the stick or the buttons jumped about. A quick tap on a command of the cross now chooses that command; before, it chose the one that was marked.
- **No more thin lines on the ground with Steady 3D at the original sharpness (1x)** ([#26](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/26)). The background showed through between the tiles.
- **Smooth motion no longer costs the music** ([#27](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/27)). When a phone cannot keep up, it leaves out some of the pictures in between, so the game keeps its speed. **Colour**, **Glow** and **Reduce flashing** together also ask less of the graphics chip.
- **About a tenth less work for the processor** in the Windows and Linux games for the American disc. They are now built with what the game really does while it is played (PGO). On a PC that was fast enough before you will hardly notice it.
- **Android: leaving the game no longer counts as a crash** ([#27](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/27)). Not tested on a phone yet.

## 1.1.0

- **The night at the plant no longer freezes with Peco along.** With **Change the party: Anywhere** you could take Peco into the party before that night. The next morning needs Ryu, Momo and Nina; with anybody else everyone stopped in front of the cart ([#19](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/19), thanks xerotigercat-jpg). Now whoever the scene needs steps in by themselves, and so in other scenes that ask for certain people. A save made before that night just goes on.
- **Auto save, and straight back to it.** **Auto save** on the page **Game** makes a save state when you close the game ([#13](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/13), thanks user185412); on Android also when you leave the app. **Save and resume** goes back there as well when you start the game again. It has a place of its own, so your slots, the quick save and the game's own saves stay as they are, and each hack, seed and Archipelago room has its own. Off until you choose it.
  - If you saved at a diary after the auto save, or the auto save does not load, the game starts normally and says so. **Auto save** in the settings menu (Esc) goes back to it by hand.
  - **Restart the game** in the same menu brings you to the title screen. Going back to an auto save makes a speedrun practice, as every save state does.

## 1.0.1

- **The map shows cupboards and drawers before you search them.** They have a green mark of their own, which turns grey once they are empty; until now the mark only came afterwards ([#6](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/6), thanks SuperNabas). The list beside the map counts them on a line of their own.
- **Android: the page Updates finds new versions.** It never looked before and said there was none ([#17](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues/17), thanks amnher). It now shows what is new, and one button downloads the APK in your browser; install it over the old app and your saves stay. The apps up to 1.0.0 cannot find this version: install it by hand once.

## 1.0.0

**New graphics: the maps as if they had been made today.** Each of these is a switch of its own on the page **Picture**, in the Companion and in the game (Esc). All are off until you turn them on, so the original look stays the standard. How they work: [docs/GRAPHICS.md](docs/GRAPHICS.md).

- **New trees and plants.** Every tree, bush, palm, pine and cactus of the maps, modelled anew for this port in Blender, in the colours of the originals. They come with the game: nothing to make first.
- **Living grass and water.** Blades of grass stand up and bend in the wind, waves run over the sea and the ponds, sand and earth have grain.
- **Sunlight and shadows.** Houses, trees and people throw real shadows under the open sky, and corners are darker.
- **Wind in the trees.** Trees and bushes sway a little. Works with the original pictures too, and on Android.
- The first three are for Windows and Linux. The grass, the water and the sunlight need **Steady 3D** and a good graphics card.

**HD pictures: now the menus, the letters, the title screen and the spells too,** the sparks of every hit, and what was missing on the maps: carts, wheels, machines and other things that stand about, and the bosses that glow (Myria, Garr, Amalgam).

- Did you make the HD pictures with 0.9.0? Press **Make the HD pictures** once more. Only the new ones are made, in a few minutes.

**Smooth motion and HD pictures work together.** With HD pictures on, Smooth motion showed no pictures in between. Now it does.

**Quick save and quick load on the controller.** Asked for by a player on GitHub.

- **Controller: quick save** and **Controller: quick load** on the page **Game** give each a button of its own, or two together. Both are off until you choose one. It is the same quick save as F5 and Shift+F5.
- **On Android, fast-forward can stay on:** **Fast-forward button: Press once** starts it with one press and stops it with the next. Windows and Linux had this already.
- **The settings in the game open where you left them.** Change something, look at it, press Esc again, and you are on the same line.

## 0.9.0

**HD pictures, made from your own disc.** People, monsters, bosses, dragons, places and faces with four times the detail in each direction. Windows and Linux.

- In the Companion, press **Make the HD pictures** on the page **Picture**. Your own graphics card enlarges the pictures of your disc, once: about 12 minutes on a fast card, longer on others, and a little over 2 GB. You can stop, and go on another time.
- Then turn on **HD pictures** there or in the game (Esc). It is off by default. Once it is on, you can switch it off and on in the game at any time and compare.
- No pictures come with the download. How it works and what stays as it was: [docs/HD.md](docs/HD.md).

**The Companion no longer flickers when you change pages.** Found by a player on GitHub.

- The new page now appears finished, and the list at the side marks it at once.

## 0.8.0

**Music and sound effects have a volume each.** Asked for by a player on GitHub.

- **Music volume** and **Sound effects volume** are on the page **Sound**, in the Companion and in the game (Esc). Each goes from off to 100%, so you can play with the effects only. A music pack follows the music volume.

**Old and unusual joysticks can be set up.** Found by a player with a generic USB joystick.

- The page **Controller** of the Companion now has a **guided setup** for a joystick it does not know, or knows wrongly. It asks for one button or direction at a time, sticks and D-pads included. The game uses it from its next start. Windows and Linux.
- **Press…** no longer waits for ever: when it cannot use what you press, it says so.

**The Companion speaks Brazilian Portuguese.** Asked for by a player on GitHub.

- It starts in Portuguese on a Brazilian system, and you can choose the language at the bottom left. This is the launcher; the game's own text comes from your disc or from a translation you add. No native speaker has checked it yet: please tell us what sounds wrong.

## 0.7.2

**Any button for save states, fast-forward and rewind.** Found by a player with an AYN Odin 3.

- In the settings of the game (Esc, or the menu button), choose **Controller: save states**, **fast-forward** or **rewind** on the page **Game** and **press the button you want**. Two buttons held together work too. This also takes the extra buttons of handhelds and controllers, such as M1 and M2 on the Odin 3, which the list could not name.

**The map shows the right room, and what is really there.** Found by a player on GitHub.

- After a door, the map sometimes still showed the room before it. It now shows the room or the floor the party stands in.
- **Bags** have their own mark, **chests** are the real treasure chests, and **cupboards**, drawers and crates are marked until you empty them. The names in the randomizer and in the lifetime statistics were the wrong way round and are corrected. What each switch does has not changed.

## 0.7.1

**Linux and Steam Deck: the game goes where you want it.** The AppImage used to put the game, about 510 MB, in the home folder, wherever you kept the AppImage.

- **New players:** it now goes in the folder **Breath of Fire III Recomp** beside the AppImage. Put the AppImage on the drive you want, such as the SD card, and open it there.
- **If you play already:** your game stays where it is. **Move the game** on the page **Disc** puts it in the folder you choose, with saves and settings, and removes the old one.
- Without enough free space, or with the drive missing, the AppImage now says so in a window.

## 0.7.0

**The German disc works.** Choose your own German disc (SLES-01320) on the page **Disc** and play the whole game in German, on Windows, Linux and Android.

- **At full speed.** On a German PlayStation the game ran a sixth slower than in America. Here it runs at the American speed. **Speed of the European disc** on the page **Comfort** gives the original back.
- **What comes with it:** everything the French and Japanese games have. Saves are kept apart, in `saves/germany`.
- Hacks, translations, the page **Definitive**, randomizer, Archipelago, RetroAchievements, read aloud and clear descriptions still need the American disc.

## 0.6.0

- **The launcher is readable at every Windows scaling.** At 125% and more, as on many laptops and 4K screens, headings, lists and boxes cut their text off. They now grow with it, up to 250%, and the column on the left is as wide as its longest name.
- **Steam Controller:** the page **Controller** says so when Steam uses the same controller, which makes buttons act twice or not at all.
- **Add items and skills** (page **Cheats**): lists in the in-game settings to add any item, weapon, armor or accessory to your bag, and any skill that can be learned to the Skill Notes. Works with all three discs. While it is on, achievements rest and a speedrun is practice.
- **Steal and Pilfer** (page **Cheats**): **Always** makes both work every time there is something to take.
- **Back buttons as shortcuts:** save states, fast-forward and rewind can be put on the back buttons of a controller that reports them, such as a DualSense Edge.
- **Android and Linux:** a disc chosen with **Browse** on the page **Disc** is saved at once. In 0.5.0 it was only saved when you went to another page, and lost if you closed the app before that.

## 0.5.0

**The French disc works.** Choose your own French disc (SLES-01319) on the page **Disc** and play the whole game in French, on Windows, Linux and Android, with everything the Japanese game got: loading in moments, widescreen, sharp 3D, smooth motion, save states, rewind, comfort, cheats, fixes, map, guide, jukebox and timer.

- **At full speed.** On a French PlayStation the game ran a sixth slower than in America, because European televisions showed 50 pictures a second. Here it has the American speed, with the music and the play clock right. **Speed of the French disc** on the page **Comfort** gives the original back. A save state keeps the speed it was made at.
- Its saves are kept apart, in `saves/france`. Buttons are as in the American game.
- Only with the American disc for now: hacks and translations, the page **Definitive**, randomizer, Archipelago, RetroAchievements, read aloud and clear descriptions.
- **A disc with everything in one `.bin`** works without its `.cue` too, for all three games, on phones as well.
- It is new, so please keep more than one save and tell us what breaks.

**Warp to towns.** Switch on **Warp** on the page **Comfort**. On the world map, the first page of the settings (Esc) then takes you to a town you have been to, without Nina and without AP. It works from the fight at the gorge to Angel Tower, and again from the return of the grown-up Rei to the end. In between, and wherever the story has closed a road, it stays shut. Older saves work too: the story tells it where you have been. Works with all three discs. A speedrun with it is practice.

- Nina's own Warp (**New skills**, page **Definitive**) no longer gets into Wyndia while the story has it closed, or over the sea before there is a way back.
- The launcher says more clearly what is wrong with a disc: nearly always the copy, not the disc.

## 0.4.0

**The Japanese disc works.** The one you asked for most. Choose your own Japanese disc (SLPS-00990) on the page **Disc** and play the whole game in Japanese, on Windows, Linux and Android: loading in moments, widescreen, sharp 3D, smooth motion, save states, rewind, comfort, cheats, fixes, map, guide, jukebox and timer included.

- Its saves are kept apart from those of the American game, in `saves/japan`.
- Buttons are as on that disc: circle says yes, cross goes back. **Yes and back buttons** on the page **Game** now works for both games.
- Only with the American disc for now: hacks and translations, the page **Definitive**, randomizer, Archipelago, RetroAchievements, read aloud and clear descriptions. They are greyed out and say why.
- It is new, so please keep more than one save and tell us what breaks.
- **Text speed Fast and Instant** could freeze a scene for good: the lift at Mount Boumore, where the talking was over before the camera had arrived. Fixed, and in every other scene that works that way.
- A disc whose `.cue` file names tracks that are not there is put right by the launcher, for both games.

## 0.3.0

- **A map of every place.** It is drawn from the game's own ground, walls and houses, and fills in with what you have seen. It shows chests, opened or not, hiding places you found and ways you have not taken yet. Open it with **M**, on the page **Map** of the settings, or with a stick of the controller (**Map button** on the page **Game**). **Places you have been** in the Field Guide lists them all, with what is left in each.
- **48:9** on the page **Picture**, for three screens side by side.
- **Stretched (16:9)** there too: the original picture pulled wide, menus and movies included.
- **Shortcuts of the controller are yours to choose** on the page **Game**: save states, fast-forward, rewind. A stick or the touchpad pressed alone works as well, no more two buttons at once.
- **Saving** writes the card file twice instead of once for every small piece, which made saving stutter on slower storage.
- **Android:** with a controller, one swipe back opens the settings. With the touch buttons it still takes two, so a thumb at the edge does not open them by accident.

## 0.2.0

**The waiting is gone.** You told us the game felt slow, and it did: it waited as long as a PlayStation reads its disc. Now it doesn't, from the first start:

| | Before | Now |
|---|---|---|
| The menu opens | 1.5 s | 0.3 s |
| Through a door into a town | 3.8 s | 0.7 s |
| Through a door, with other music behind it | 5 to 6 s | 0.8 s |
| From START at the title to your saved game | 25 s | 5.5 s |

- New on the page **Comfort**, both switched on: **Loading: Fast** (doors, menus, battles, spells, saving) and **Transitions: Quick** (shorter fades, faster pages; a button ends a message in battle and the night at an inn). Choose **Original** in either to have the PlayStation's pace back. Scenes of the story keep their time.
- New: **Opening: Skip** goes straight to the title. The opening movie also ends with a touch or a click now.
- **Sounds follow the picture sooner.** They came almost a fifth of a second late. If yours crackle, choose a longer **Sound delay** on the page **Sound**. Fast-forward is silent now.
- **Speedrun timer:** runs with fast loading have a best of their own, so your old times stay.

**Less work for the machine,** older ones above all:
- The processor rests while the game only waits for the next picture.
- High **3D sharpness** and **Smooth motion** need less memory.
- **Problem report** says how fast the game ran and where it was slow, on phones also how hot they were.
- **Companion** (launcher 0.21.2): Play starts sooner, because saves are backed up only when they changed, and it rests while the game runs.

**Android:**
- The app asks for a 60 Hz screen, tells Android that it is a game, and uses the whole screen beside a camera.
- The program itself is built leaner for phones. We could not measure on a real phone yet what that brings: [tell us](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues) how it runs on yours.
- The settings have a layout for phones, sideways and upright, with bigger lines. The touch buttons step aside while it is open.
- A quick tap always counts, also when the game is busy.
- The touch buttons work during the opening movie.

**Controllers:** press a button on a connected controller and it plays, also when the game had picked another one. The log names every controller it finds.

**Fixed:**
- **Linux AppImage:** the game did not find its settings, so widescreen and most other options, the chosen controller and save states did nothing. Its saves lay beside the AppImage file. Put the new one in the same folder and the Companion brings them over ([docs/LINUX.md](docs/LINUX.md)).
- Opening the settings while the mouse moved could end the game.
- **Randomizer on Linux and Android:** **What masters teach** and **Music of places** shuffled nothing. New seeds do; games you have begun stay as they are.
- **Shared experience** together with **Levels** of the Definitive page: levels won by members who stay out were taken away again.
- A memory card file that cannot be written is said on the screen. Before, the save was lost without a word.
- **Texture filter** no longer cuts a strip from pictures that are turned around or made bigger.
- A save state that does not fit is refused before anything changes.
- A randomized game or an Archipelago room never runs on your ordinary saves: if the game cannot switch folders, it closes and says why.
- Options changed while another program holds the settings file: the menu says that they are not saved, and nothing else in the file is lost.
- In a folder the game cannot write in, the Companion says so. The game would only have closed.
- The preset **Original** brings back the start-up screen too.
- **Field Guide:** it says where the key for the colony's machine is.

Saves, save states and settings stay.

## 0.1.4

**Android:**
- The touch buttons did nothing when the phone's graphics chip could not start for the game. They work now even then. Players told us about dead buttons, and we do not know yet if this was the reason on their phones: if yours still are, please [tell us](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues).
- The graphics chip starts on more phones: OpenGL ES 3.0 is enough now, and an extra that a phone offers but then refuses is left out.
- When the settings menu cannot open, **Settings** and **Save states** say why instead of doing nothing.
- **Tools**, **Problem report** now holds the game's own log: why the graphics or the menu did not start, and which buttons were pressed.
- Every line of the settings can be tapped. At the left, the thumb pad took the finger.
- Held upright, the settings use the whole width of the picture.

**The settings menu (Esc)**, on small or 4:3 windows, tablets and phones:
- Names no longer run into what is chosen beside them.
- Long explanations are shown whole, and no longer lie under "Starts working after a restart".

**Also:**
- **Stick dead zone** works at once, without a restart.

Saves, save states and settings stay.

## 0.1.3

**New: Cheats**, a page of its own in the settings and the Companion, all off as shipped ([docs/CHEATS.md](docs/CHEATS.md)):
- Party health: full after every battle, or nobody falls. AP that never runs out. Max stats. Enemies that fall at one hit. Used items that stay. Enemies that always leave what they carry.
- They rest in the few fights the story wants you to lose, so nobody gets stuck.
- **Random battles**, **Experience**, **Shared experience** and **Zenny** moved there from Comfort. What you chose stays.

**The picture, sharper than the PlayStation's:**
- No more black lines between the tiles of a map, and no stripes on walls or beside windows. A tester's pictures showed where they were.
- **Close gaps** works together with **Smooth motion**.

**Controllers:**
- The hero no longer walks by himself when a stick does not rest in the middle: the dead zone is 24% now, not 10%.
- New: **Stick dead zone** on the page **Game**. A dead zone you chose in the Companion stays.

**Fixed, all three by [g8x0](https://github.com/g8x0):**
- **Archipelago:** a game begun while the server could not be reached was gone at the next start.
- **Speedrun timer:** each list of splits keeps its own best run.
- **Problem report:** it no longer holds the room, server or name of your Archipelago game.

**Companion**, launcher 0.21.1:
- A save backup that cannot be put back completely leaves your saves as they were.
- Keys of the number pad stay keys of the number pad.
- A damaged file with controller settings no longer keeps the Companion from opening.

Saves, save states and settings stay.

## 0.1.2

- **Android:** after the demo at the title had started, the START button was gone, so the game could not be started. All buttons are there now.
- **Smooth motion** works together with **Close gaps** and **Enhanced**. Before, Close gaps switched it off without a word; now Close gaps rests while Smooth motion is on.

Saves, save states and settings stay.

## 0.1.1

**The Android app is here:** the same game and the same Companion, with touch controls you can move, resize or hide ([docs/ANDROID.md](docs/ANDROID.md)).
It needs Android 8 or newer on a 64-bit ARM phone or tablet. It was tried in an emulator only, so please say how it runs on yours.

Windows and Linux are the same as 0.1.0. Saves, save states and settings stay.

## 0.1.0

The first public version, for Windows and Linux. What it can do is in the [README](README.md).

**Not tried by a person yet:** playing it from start to finish, playing on Linux, a real RetroAchievements unlock, a real fan translation.
