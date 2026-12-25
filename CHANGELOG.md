# Changes in each version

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
