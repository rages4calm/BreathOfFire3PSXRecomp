# Linux and Steam Deck

The same game and the same Companion as on Windows. **It is new:** it starts on six distributions in our tests, and players have it running. We have not heard from a Steam Deck yet.
Please [say how it went](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues).

You need a 64-bit PC, a system with glibc 2.29 or newer (from about 2019 on) and OpenGL 3.3. Nothing else has to be installed; .NET is inside.

**AppImage:** make `BreathOfFire3-x.y.z-Linux-x64.AppImage` executable and open it. The game, saves and settings go to `~/.local/share/breath-of-fire-3-recomp`.

**Saves from version 0.1.4 or older:** that AppImage kept them beside its own file (`card1.mcd`, `card2.mcd` and the folder `openbios`). Put the new AppImage in the same folder and open it: the Companion copies them, unless you have saved with the new one already. From anywhere else: **Tools**, **Memory card 1: use a card file**.

**Zip:** unzip `breathoffire3-x.y.z-linux-x64.zip` into a folder you can write to and start `Breath of Fire III Companion`.

**Steam Deck:** in Desktop Mode, add either of them to Steam as a non-Steam game. The Companion works with a controller.

**Read aloud** uses the desktop's own voice (`spd-say`, from speech-dispatcher). Captions work without it.
