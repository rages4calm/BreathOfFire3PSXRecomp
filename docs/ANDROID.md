# Android

The same game and the same Companion, as an app. You need your own **Breath of Fire III (USA)** PlayStation disc as a file, as on
Windows. Nothing of the game is included.

**New in 0.1.1, and tested in an Android emulator only.** Nobody has tried it on a real phone yet, so speed and sound there are unknown. If you do,
please [say how it went](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues).

1. Copy your disc to the phone or tablet: a `.chd`, or the big `.bin` file (Track 1).
2. Download `breathoffire3-x.y.z-android-arm64.apk` there and open it. Android asks once to allow installing from your browser or file
   manager. It needs a 64-bit ARM device with Android 8 or newer and OpenGL ES 3.0.
3. Open **Breath of Fire III**, choose your disc on the **Disc** page and wait for the check. The app keeps a copy of its own (about 440 MB).
4. Press **Play**.

## Touch controls

The buttons say what they do and change with the situation: **Talk** on the field becomes **OK** in menus. The one at the top left
changes who leads, the one at the top right looks around, and both turn pages in menus. **START** skips the opening.

The **…** button opens the pause panel: settings, save states, rewind, START and SELECT, **Touch controls** (size, visibility,
vibration, labels, left-handed, high contrast) and **Move buttons**, where you drag each button where you want it, make it bigger or hide it.
**Settings** there is the same menu as Esc on a computer.

Tap the picture to use the game's own menus. It can be switched off under **Touch controls**.

**Buttons that do nothing?** Get the newest version first. If they still do nothing: Companion, **Tools**, **Problem report**, and send the text to us.

With a controller connected, the buttons on the screen go away when you use it. Touch the screen to bring them back.

## Saves

The game saves on its memory cards, as on Windows. Going to the home screen pauses the game.

**Uninstalling the app deletes its saves.** On the Companion's **Saves** page, *Save a copy elsewhere…* first; *Add a backup from a file…* brings
them back. A newer APK over the old one keeps saves and settings.

## What is different from Windows

Not there: window and mouse settings, choosing the reading voice, and making an Archipelago room (joining one works). Movies, widescreen, 3D
sharpness, smooth motion, the randomizer, hacks and translations from your own files are there; how much of it a phone can carry depends on the phone.

## Building it

With the Android SDK, its NDK, a JDK 21 and the .NET 10 SDK with its Android workload:

```
python tools/build.py --disc "path/to/Breath of Fire III (USA).cue" --mode release --android
python tools/package_android.py
```

`tools/package_android.py` says where it looks for them and how to sign.
