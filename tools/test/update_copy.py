#!/usr/bin/env python3
"""Puts a release into a tester's own copy of the game, with the marking keys on (README.md).

usage: update_copy.py ZIP FOLDER [--shortcut FILE.lnk]

Files of the release are replaced; everything else in FOLDER (settings, saves, marks, packs) is left alone. The program
before this one is kept as .bak. Nothing happens while the game or the Companion is open. FOLDER may be new.
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

GAME, COMPANION = "BreathOfFire3PSXRecomp.exe", "Breath of Fire III Companion.exe"
STATES = "BreathOfFire3PSXRecomp.execution.json"             # says which save states that program can load
LIST = "diagnostics/files-of-the-release.txt"
MINE = {"settings.toml", "bof3.ini", "input.ini", "controller-mappings.txt", "keybinds.ini"}
MINE_FOLDERS = {"saves", "diagnostics", "logs", "mods", "music", "pictures", "hd-pictures", "speedrun"}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("zip", type=Path)
    ap.add_argument("folder", type=Path)
    ap.add_argument("--shortcut", type=Path)
    a = ap.parse_args()
    folder = a.folder.resolve()
    if folder.exists() and any(folder.iterdir()) and not (folder / GAME).exists():
        sys.exit(f"{folder} holds something else")
    for f in (folder / GAME, folder / COMPANION, *folder.glob("*.dll")):
        try:
            if f.exists():
                f.open("r+b").close()
        except PermissionError:
            sys.exit("The game or the Companion is open. Nothing was changed.")
    with zipfile.ZipFile(a.zip) as z:
        names = [n for n in z.namelist() if not n.endswith("/")]
        # the files may be inside one folder of the zip
        top = names[0].split("/")[0] + "/" if all("/" in n for n in names) and len({n.split("/")[0] for n in names}) == 1 else ""
        new = {n[len(top):]: n for n in names}
        clash = [n for n in new if n in MINE or n.split("/")[0] in MINE_FOLDERS or ".." in Path(n).parts]
        if clash or GAME not in new:
            sys.exit(f"Not a release, or it would replace the tester's files: {clash}")
        (folder / "diagnostics").mkdir(parents=True, exist_ok=True)
        for f in (GAME, STATES):
            if (folder / f).exists():
                shutil.copy2(folder / f, folder / (f + ".bak"))
        for name, inside in new.items():
            to = folder / name
            to.parent.mkdir(parents=True, exist_ok=True)
            to.write_bytes(z.read(inside))
    before = (folder / LIST).read_text().splitlines() if (folder / LIST).exists() else []
    for name in set(before) - set(new):                       # only what an earlier release brought
        (folder / name).unlink(missing_ok=True)
    (folder / LIST).write_text("\n".join(sorted(new)) + "\n")
    (folder / "diagnostics/on.txt").write_text("The marking keys are on while this file is here: B mark, N note, comma copy.\n")
    if a.shortcut:
        def q(p):
            return "'" + str(p).replace("'", "''") + "'"
        exe = folder / COMPANION
        subprocess.run(["powershell.exe", "-NoProfile", "-Command",
                        f"$s = (New-Object -ComObject WScript.Shell).CreateShortcut({q(a.shortcut.resolve())}); $s.TargetPath = {q(exe)}; "
                        f"$s.WorkingDirectory = {q(folder)}; $s.IconLocation = {q(str(exe) + ',0')}; $s.Save()"], check=True)
    print(subprocess.run([str(folder / GAME), "--version"], capture_output=True, text=True).stdout.strip(), "in", folder)


if __name__ == "__main__":
    main()
