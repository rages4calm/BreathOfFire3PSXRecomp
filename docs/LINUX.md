# Linux and Steam Deck

The same game and the same Companion as on Windows. **It is new:** it starts on six distributions in our tests, and players have it running. Two of them run it on SteamOS, one on a Steam Deck and one on a Legion Go. We have neither here to test on.
Please [say how it went](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues).

You need a 64-bit PC, a system with glibc 2.29 or newer (from about 2019 on) and OpenGL 3.3. Nothing else has to be installed; .NET is inside.

**AppImage:** put `BreathOfFire3-x.y.z-Linux-x64.AppImage` where you want the game, make it executable and open it. [Where the game is](#where-the-game-is).

**Saves from version 0.1.4 or older:** that AppImage kept them beside its own file (`card1.mcd`, `card2.mcd` and the folder `openbios`). Put the new AppImage in the same folder and open it: the Companion copies them, unless you have saved with the new one already. From anywhere else: **Tools**, **Memory card 1: use a card file**.

**Zip:** unzip `breathoffire3-x.y.z-linux-x64.zip` into a folder you can write to and start `Breath of Fire III Companion`.

**Steam Deck:** in Desktop Mode, add either of them to Steam as a non-Steam game. The Companion works with a controller.

## Where the game is

An AppImage cannot be written to, so the first start puts the game, about 510 MB, in the folder **Breath of Fire III Recomp** beside the AppImage. Saves and settings are in it too. Where nothing can be written beside the AppImage, it goes to `~/.local/share/breath-of-fire-3-recomp`.

**Versions up to 0.7.0** always used `~/.local/share/breath-of-fire-3-recomp`. If your game is there, it stays there until you move it.

**To move it, to an SD card for example:** Companion, page **Disc**, **Move the game**, and choose a folder. Everything comes along, the Companion starts again from there, and the old folder is removed. The drive must allow programs to start from it: ext4 and btrfs do, as on a card formatted by the Steam Deck.

What stays in your home folder is small: the Companion's own choices and its save backups in `~/.local/share/CompanionGames`, and `~/.local/share/breath-of-fire-3-recomp.place`, which says where the game is.

After an update from the page **Updates** the version before stays beside the new one until you delete its folder. Opening a newer AppImage instead replaces it.

## Reading aloud

**Read aloud** uses the desktop's own voice (`spd-say`, from speech-dispatcher). Captions work without it.
