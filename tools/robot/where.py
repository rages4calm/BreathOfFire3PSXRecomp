"""Addresses. Those written here are the American game's; with BOF3_REGION=japan, france, germany or britain the robot drives that one and finds them in
src/<region>_where.inc and, for what only the robot reads, the file of that name beside this one (tools/make_region_map.py writes both)."""
import os
from pathlib import Path
import re

REGION = os.environ.get("BOF3_REGION", "")
WHERE = {}
for file in (f"../../src/{REGION}_where.inc", f"{REGION}_where.inc") if REGION else ():
    WHERE |= {int(a, 16): int(b, 16) for a, b in re.findall(r"\{(0x\w+), (0x\w+)\}", (Path(__file__).parent / file).read_text())}


class Unknown(int):
    """Not found in that game: only of use as a number to read once it is."""


def us(american):
    return WHERE.get(american, Unknown(0)) if REGION else american
