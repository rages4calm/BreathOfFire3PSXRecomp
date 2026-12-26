# RetroAchievements

The game can earn the [Breath of Fire III set on RetroAchievements](https://retroachievements.org/game/11269) while you
play, in **Casual** mode.

**This is new, and nobody has earned a real achievement with it yet.** It was tested with a stand-in for the site. Please
report what happens when you try it.

## What you need

- The original English game. With a hack or a translation, achievements stay off.
- A [retroachievements.org](https://retroachievements.org) account.
- An internet connection while you play.

## Signing in

**In the Companion:** open the **RetroAchievements** page, type your name and password, press **Sign in**.

**In the game:** press Esc, go to **RetroAchievements**, choose **Sign in**, type your name, press Enter, type your
password, press Enter. With a controller, up and down change the letter, right goes to the next, B erases and Start is
done.

Your password is sent once, over HTTPS, to retroachievements.org. It is never stored or logged. Only your name and a
sign-in token are kept, in `retroachievements.token` beside the game. Treat that file like a password.

**Sign out** in either place deletes the token. **Use RetroAchievements** turns it off without signing out. Without a
sign-in the game never contacts the site.

## What to expect

- **Casual mode only.** This port has save states and rewind, so there is no Hardcore mode.
- Unlocks are sent as they happen. If the connection drops, the game keeps trying while you play.
- The game's page also lists all achievements and what they ask for.
- No connection, a server error or a wrong password never stops the game.
- After a save state or a rewind, anything an achievement was counting starts over.
- While Party health, AP, Max stats, Enemies or Add items and skills on the page [Cheats](CHEATS.md) is changed, nothing unlocks. Set them back and it
  goes on; what an achievement was counting starts over.

## How it works

The game's memory is laid out as on the PlayStation, which is what the set reads. The official
[rcheevos](https://github.com/RetroAchievements/rcheevos) library (MIT) checks it once for every picture. Requests from the
game go out as `BreathOfFireIIIRecomp/<version> (Windows)`, those from the Companion as `BreathOfFire3Companion`.
