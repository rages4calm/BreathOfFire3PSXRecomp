#!/usr/bin/env python3
"""Checks where the saves of an Archipelago game are when it began without a server.   python tools/test/ap/offline_check.py

Builds offline_check.cpp and the game's side of Archipelago with clang++. It needs no disc, no game and no Archipelago."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
FAILED = []


def main():
    compiler = shutil.which("clang++") or next(iter(Path.home().glob(".local/share/retcomm/toolchains/*/latest/bin/clang++.exe")), None)
    if not compiler:
        sys.exit("clang++ was not found")
    with tempfile.TemporaryDirectory() as folder:
        program = Path(folder, "check.exe")
        subprocess.run([str(compiler), "-std=c++20", "-Wno-deprecated-declarations", "-O1", "-static", "-I", str(ROOT / "psxrecomp/runtime/include"), str(HERE / "offline_check.cpp"),
                        str(ROOT / "src/bof3_ap.cpp"), str(ROOT / "src/bof3_rando_gen.cpp"), "-o", str(program)]
                       + (["-lcrypt32"] if sys.platform == "win32" else []), check=True)

        def starts(what, *steps):
            """Each step: the room at the start, the room that answers later, and the folder the saves are in."""
            data = Path(folder, what.replace(" ", "-"))
            data.mkdir()
            for number, (first, later, wanted) in enumerate(steps, 1):
                got = subprocess.run([str(program), str(data), "Ryu", first, later], capture_output=True, text=True, check=True).stdout.strip()
                print(f"{'PASS' if got == wanted else 'FAIL'} {what}, start {number}: {got}" + ("" if got == wanted else f", not {wanted}"))
                if got != wanted:
                    FAILED.append(what)

        starts("the server is there", ("A", "-", "ap/A-Ryu"), ("-", "-", "ap/A-Ryu"), ("B", "-", "ap/B-Ryu"), ("A", "-", "ap/A-Ryu"))
        starts("the server answers late", ("-", "A", "ap/offline-Ryu"), ("A", "-", "ap/offline-Ryu"), ("-", "-", "ap/offline-Ryu"),
               ("B", "-", "ap/B-Ryu"), ("A", "-", "ap/offline-Ryu"))
        starts("the server answers the next day", ("-", "-", "ap/offline-Ryu"), ("A", "-", "ap/offline-Ryu"), ("B", "-", "ap/B-Ryu"), ("-", "-", "ap/B-Ryu"),
               ("A", "-", "ap/offline-Ryu"))
    sys.exit(1 if FAILED else 0)


if __name__ == "__main__":
    main()
