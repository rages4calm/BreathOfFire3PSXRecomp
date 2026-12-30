#!/usr/bin/env python3
"""Write recomplauncher.json, which lets RecompLauncher (recomplauncher.com) set up and start the game.

    python tools/make_recomplauncher.py OUT.json

RecompLauncher checks the player's disc by its size and CRC32 (game.toml, game_japan.toml, game_france.toml, game_germany.toml, game_britain.toml), then opens
the Breath of Fire III Companion with it. The player's files stay in RecompLauncher's data folder, which an update never replaces. It shows no
settings of its own: they are all in the Companion and in the game (Esc). The file with the RetroAchievements sign-in is not listed as a save,
because saves can be uploaded.
"""
import json
from pathlib import Path
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]


def main(out):
    discs = {name: tomllib.loads((ROOT / file).read_text(encoding="utf-8"))["prepare_disc"]
             for name, file in (("USA", "game.toml"), ("Japan", "game_japan.toml"), ("France", "game_france.toml"), ("Germany", "game_germany.toml"), ("Europe", "game_britain.toml"))}
    options = json.loads((ROOT / "options/options.json").read_text(encoding="utf-8"))
    options = {o["id"]: o for o in options["options"]}

    def stored(option, value):
        """As settings.toml has it: words in quotes."""
        return value if option["kind"] == "bool" or option.get("number") else f'"{value}"'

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
                     "(SLPS-00990), French (SLES-01319), German (SLES-01320) or British (SLES-01304): pick the .cue file, with its .bin tracks beside it. It is only read. "
                     "Patched discs do not work here.",
            "formats": [{"type": "file", "extensions": ["cue"]}],
            "check": {"iso9660": "SYSTEM.CNF"},                 # on every PlayStation disc; the game itself says when it is another one
            "dumps": [{"name": name, "size": disc["known_sizes"][0], "crc32": crc} for name, disc in discs.items() for crc in disc["known_crc32"]],
        }],
        "start": {
            # The Companion, never the game itself: every setting is there. It finds the player's files in {data} by itself
            # (launcher/RecompLauncherHome.cs). --companion is for the AppImage's AppRun; --launcher opens the window in Big Picture mode too.
            "program": ["Breath of Fire III Companion.exe", "BreathOfFire3-Linux-x64.AppImage", "Breath of Fire III Companion"],
            "args": ["--companion", "--launcher", "--disc", "{input:game}"],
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
            "notes": "More 3D sharpness needs a faster graphics card. On Windows the Companion needs the free .NET 8 Desktop Runtime; Windows offers it if it is missing.",
        },
        "exit_codes": {"0": "ok"},
    }
    Path(out).write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main(sys.argv[1])
