"""Addresses. Those written here are the American game's; with BOF3_JAPAN=1 the robot drives the Japanese one and finds them in
src/japan_where.inc and, for what only the robot reads, japan_where.inc beside this file (tools/make_japan_map.py writes both)."""
import os
from pathlib import Path
import re

JAPAN = os.environ.get("BOF3_JAPAN") == "1"
WHERE = {int(a, 16): int(b, 16) for f in ("../../src/japan_where.inc", "japan_where.inc")
         for a, b in re.findall(r"\{(0x\w+), (0x\w+)\}", (Path(__file__).parent / f).read_text())} if JAPAN else {}


class Unknown(int):
    """Not found in the Japanese game: only of use as a number to read once it is."""


def us(american):
    return WHERE.get(american, Unknown(0)) if JAPAN else american
