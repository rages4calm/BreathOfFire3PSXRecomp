#!/usr/bin/env python3
"""Write recomplauncher.json, which lets RecompLauncher (recomplauncher.com) set up and start the game.

    python tools/make_recomplauncher.py OUT.json

RecompLauncher checks the player's disc by its size and CRC32 (game.toml, game_japan.toml, game_france.toml, game_germany.toml), then starts the game with its own data folder
(--data-dir), which an update never replaces. A Japanese, French or German disc
is passed on by the program itself (src/bof3_other_disc.cpp). The settings it shows come from options/options.json, like the launcher's and
the in-game menu's. The file with the RetroAchievements sign-in is not listed as a save, because saves can be uploaded.
"""
import json
from pathlib import Path
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]
SHOWN = ("video.fullscreen", "video.vsync", "picture.shape", "video.internal_resolution", "video.smooth_motion",
         "video.geometry_correction", "screen.glow", "audio.volume", "comfort.text_speed", "comfort.battle_speed",
         "comfort.run", "comfort.encounters", "comfort.flashing")
# Not there: rows that take typed text (RecompLauncher has none), lists only this PC knows, what needs a file of the player's,
# the achievements, whose sign-in is in the game, and what only the European discs have. All of them are in the game's own menu.
NOT_THERE = ("comfort.europe_speed", "video.window_width", "voice.name", "randomizer.seed", "retroachievements.enabled")
PAGES_NOT_THERE = ("archipelago", "packs")


def main(out):
    discs = {name: tomllib.loads((ROOT / file).read_text(encoding="utf-8"))["prepare_disc"]
             for name, file in (("USA", "game.toml"), ("Japan", "game_japan.toml"), ("France", "game_france.toml"), ("Germany", "game_germany.toml"))}
    options = json.loads((ROOT / "options/options.json").read_text(encoding="utf-8"))
    pages = {p["id"]: p["label"] for p in options["pages"]}
    options = {o["id"]: o for o in options["options"]}

    def stored(option, value):
        """As the file has it: settings.toml puts words in quotes, bof3.ini nothing."""
        bare = option["store"] == "game" or option["kind"] == "bool" or option.get("number")
        return value if bare else f'"{value}"'

    def setting(option):
        key = option["id"].replace(".", "/")
        choices = option.get("choices") or [["false", "Off"], ["true", "On"]]
        row = {"id": option["id"].replace(".", "_"), "in": "own" if option["store"] == "game" else "main",
                "label": option["label"], "help": option["help"], "group": pages[option["page"]],
                "choices": [{"label": label, "set": {key: stored(option, value)}} for value, label in choices],
                "defaults": {key: stored(option, option["default"])}}
        needs = {name: values[0] for name, values in (option.get("when") or {}).items()
                 if len(values) == 1 and options[name]["store"] == option["store"]}      # it can only ask for one value, in the same file
        if needs:
            row["when"] = {name.replace(".", "/"): stored(options[name], value) for name, value in needs.items()}
        if option["id"] not in SHOWN:
            row["advanced"] = True
        return row

    rows = [options[name] for name in SHOWN] + [o for o in options.values() if o["id"] not in SHOWN + NOT_THERE and o["page"] not in PAGES_NOT_THERE]
    order = list(pages)
    rows.sort(key=lambda o: order.index(o["page"]))
    first = {o["id"].replace(".", "/"): stored(o, o["default"]) for o in options.values()
             if o["store"] == "settings" and o["default"] and not o.get("controllers")}
    manifest = {
        "$schema": "https://recomplauncher.com/schema/recomplauncher.json",
        "format": 1,
        "name": "Breath of Fire III",
        "repo": "rages4calm/BreathOfFire3PSXRecomp",
        "inputs": [{
            "id": "game",
            "label": "Your own copy of the Breath of Fire III disc for the PlayStation, American (SLUS-00422), Japanese "
                     "(SLPS-00990), French (SLES-01319) or German (SLES-01320): pick the .cue file, with its .bin tracks beside it. It is only read. "
                     "Other European and patched discs do not work here.",
            "formats": [{"type": "file", "extensions": ["cue"]}],
            "check": {"iso9660": "SYSTEM.CNF"},                 # on every PlayStation disc; the game itself says when it is another one
            "dumps": [{"name": name, "size": disc["known_sizes"][0], "crc32": disc["known_crc32"][0]} for name, disc in discs.items()],
        }],
        "start": {
            "program": ["BreathOfFire3PSXRecomp.exe", "BreathOfFire3-Linux-x64.AppImage", "BreathOfFire3PSXRecomp"],
            "args": ["--no-launcher", "--data-dir", "{data}", "--disc", "{input:game}"],
            # The log goes to {data}/logs. A controller used in RecompLauncher's overlay must not play the game behind it.
            "env": {"BOF3_LOG": "1", "SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS": "0"},
        },
        "config": [
            {"id": "main", "format": "toml", "file": [{"path": "{data}/settings.toml"}], "new": {"settings_format": "2", **first}},
            {"id": "own", "format": "ini", "file": [{"path": "{data}/bof3.ini"}]},
        ],
        "saves": ["{data}/saves", "{data}/stats.json", "{data}/speedrun"],
        "folders": {name: [{"path": "{data}/" + name}] for name in ("saves", "logs", "pictures", "hd-pictures", "music")},
        "actions": [
            {"id": "saves", "label": "Open the folder with your saves", "open": "saves"},
            {"id": "pictures", "label": "Open the folder for picture packs", "open": "pictures"},
            {"id": "music", "label": "Open the folder for music packs", "open": "music"},
        ],
        "mods": False,
        "looks": {"graphics": "opengl", "lines": 240},
        "system": {
            "windows": {"version": "10", "graphics": {"opengl": "3.3"}},
            "linux": {"glibc": "2.29", "graphics": {"opengl": "3.3"}},
            "notes": "More 3D sharpness needs a faster graphics card.",
        },
        "exit_codes": {"0": "ok"},
        "settings": [setting(o) for o in rows],
    }
    Path(out).write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main(sys.argv[1])
