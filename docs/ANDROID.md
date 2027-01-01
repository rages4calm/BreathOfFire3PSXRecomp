# Android

The same game and the same Companion, as an app. You need your own **Breath of Fire III** PlayStation disc, American, British, Japanese, French or German, as a file, as on
Windows. Nothing of the game is included.

**We test it in an Android emulator only.** What we know about real phones comes from players, so please
[say how it went](https://github.com/rages4calm/BreathOfFire3PSXRecomp/issues), with the name of the phone.

1. Copy your disc to the phone or tablet: a `.chd`, or the big `.bin` file (Track 1).
2. Download `breathoffire3-x.y.z-android-arm64.apk` there and open it. Android asks once to allow installing from your browser or file
   manager. It needs a 64-bit ARM device with Android 8 or newer and OpenGL ES 3.0.
3. Open **Breath of Fire III**, choose your disc on the **Disc** page and wait for the check. The app keeps a copy of its own (about 440 MB).
4. Press **Play**.

## Touch controls

The buttons say what they do and change with the situation: **Talk** on the field becomes **OK** in menus. The one at the top left
changes who leads, the one at the top right looks around, and both turn pages in menus. **START** skips the opening.
□ only shows up in a menu where it does something: **Remove** or **Save**. Where the game wants every button, such as writing a name,
they all show their PlayStation signs.

The **…** button opens the pause panel: settings, save states, rewind, START and SELECT, **Touch controls** (size, visibility,
vibration, labels, left-handed, high contrast) and **Move buttons**, where you drag each button where you want it, make it bigger or hide it.
**Settings** there is the same menu as Esc on a computer. Tap a line to read about it, tap its value to change it, and slide the list for
more. With the phone held sideways the touch buttons step aside while it is open; **Close** brings them back.

Tap the picture to use the game's own menus. It can be switched off under **Touch controls**.

**Buttons that do nothing?** Get the newest version first. If they still do nothing: Companion, **Tools**, **Problem report**, and send the text to us.

With a controller connected, the buttons on the screen go away when you use it. Touch the screen to bring them back.

## If it is slow

Which settings to start with, and what players told us about their phones: [the Android box](../README.md#android). **Choppy music usually means the phone cannot keep up**, so the same steps help.

- **3D sharpness** (Picture) is what costs most. Try **2x** or **Original** first, and switch **Smooth edges** off.
- Switch your phone's **power saving** off. It slows the processor down.
- A hot phone slows itself down. Take it off the charger or out of its case, and let it cool.
- **Smooth motion** and **Rewind** cost speed on older phones. Both are off as shipped. When the game falls behind, smooth motion leaves out pictures by itself, so that the game keeps its speed and the music plays on.
- The app asks for a 60 Hz screen, which fits the game. If your phone has a setting of its own for it, 60 Hz is the right one.

Still slow? Play for a few minutes where it is slow, close the game, then Companion, **Tools**, **Problem report**. It says how fast the game
ran, how hot the phone was and how much memory was free. You choose who gets it.

## Saves

The game saves on its memory cards, as on Windows. Going to the home screen pauses the game.

**Uninstalling the app deletes its saves.** On the Companion's **Saves** page, *Save a copy elsewhere…* first; *Add a backup from a file…* brings
them back. A newer APK over the old one keeps saves and settings.

## A fan translation (Spanish, for example)

1. In the Companion, page **Disc**: choose the disc the translation was made for. For most European ones that is the British disc, SLES-01304. The American one does not work with them.
2. Page **Hacks & languages**: add the file of the translation, `.xdelta`, `.ppf`, or a `.zip` or `.7z` with one inside. A disc you already patched on a PC can be added there too.
3. **Play**. Your own disc file is not changed, and the translation has saves of its own.

No translation comes with the app, and we cannot send you one.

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
