#!/usr/bin/env python3
"""Checks that the speedrun timer keeps a best run for each list.   python tools/test/timer/check.py

Builds check.cpp and the timer with clang++ and runs it in a temporary folder. It needs no disc and no game."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def main():
    compiler = shutil.which("clang++") or next(iter(Path.home().glob(".local/share/retcomm/toolchains/*/latest/bin/clang++.exe")), None)
    if not compiler:
        sys.exit("clang++ was not found")
    with tempfile.TemporaryDirectory() as folder:
        program = Path(folder, "check.exe")
        subprocess.run([str(compiler), "-std=c++17", "-O1", "-static", str(HERE / "check.cpp"), str(HERE.parents[2] / "src/bof3_timer.cpp"),
                        "-o", str(program)], check=True)
        sys.exit(subprocess.run([str(program), folder]).returncode)


if __name__ == "__main__":
    main()
