#!/usr/bin/env python3
"""The map of the Field Guide against the game's own data, in all 200 areas. Hidden and silent, about two minutes each.

usage: check_map.py things|places --exe DEBUG_EXE --disc CUE --work DIR [AREA ...]

WORK/cards/card1.mcd has to hold a saved game in its first file. The work folder gets game data: keep it outside the repo.

things  Reads the lists of each area out of the game's memory by itself: what can be examined, chests, sacks, hidden things and
        dragon genes, whatever part of the story they belong to. For each it sets the story so that the thing is there, and
        asks the map: there, not taken yet; then, with its bit set, there and taken. What stands on the map at this moment
        has to be in the list too.
places  Goes into every area and looks where the map puts the party: after arriving, after turning the view to both sides, after
        a save state was loaded in another area, after a fight and after leaving through an exit. Doors have to lie on doors.
"""
import argparse
import json
import os
from pathlib import Path
import struct
import sys
import time

sys.dont_write_bytecode = True
os.environ["BOF3_MAP_ALL"] = "1"                 # the whole of a place counts as seen
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "robot"))
from bof3 import AREA, AREA_LOADS, GAME, GAME_MODE, SAVE, SCENARIO, Game, Stuck, us  # noqa: E402

STORY, SPOTS, CHESTS, GENES = SAVE + 0x5B0, SAVE + 0x6EC, SAVE + 0x72C, SAVE + 0xC70
ACTORS = us(0x80146888)
CUPBOARD, CHEST, BAG, UNSEEN, GENE, OTHER = range(6)
SIZE = [17, 16, 19, 18, 17, 18, 16, 17, 12, 13, 14, 14, 2, 4, 7]
# In neither list: the picture each is made of, its event, what it looks like. The Flower Jewel, parts of the ship, gear for Beyd, a key, HE Shells.
LYING = {62: (720, 104, OTHER), 75: (490, 0, OTHER), 86: (490, 0, OTHER), 94: (75, 0, CHEST), 145: (79, 0, BAG), 170: (258, 121, CHEST)}
CLEARINGS = (20, 29, 63, 64, 72, 73, 110, 124, 125)


class Area:
    """What the program of an area puts on its map."""

    def __init__(self, g, n):
        self.start = 0x801F2C00
        self.data = b"".join(g.read(self.start + i, 0x1000) for i in range(0, 0x9000, 0x1000))
        self.at = g.u32(AREA_LOADS + 4 * n)

    def get(self, at, size=1):
        return int.from_bytes(self.data[at - self.start:at - self.start + size], "little")

    def rows(self):
        table, last = self.get(self.at + 0x2C, 4), struct.unpack("b", bytes([self.get(self.at + 0x31)]))[0]
        return [tuple(self.get(table + 8 * i + j) for j in range(8)) for i in range(last + 1)] if table else []

    def records(self):
        """(type, bytes, tests on the way) of every record: a test is (which, number, wanted)."""
        out, p = [], self.get(self.at, 4)

        def read(ends, tests):
            nonlocal p
            while True:
                op = self.get(p)
                if op in ends:
                    p += op != 0xFF
                    return op
                if op < 0xF0:
                    size = SIZE[op >> 4]
                    out.append((op >> 4, bytes(self.get(p + i) for i in range(size)), tests))
                    p += size
                elif op in (0xF0, 0xF1):
                    test, number, wanted = self.get(p + 1) & 31, self.get(p + 2), op == 0xF0
                    p += 3
                    end = read((0xFD, 0xFE, 0xFF), (*tests, (test, number, wanted)))
                    while end == 0xFD:
                        wanted = not wanted
                        end = read((0xFD, 0xFE, 0xFF), (*tests, (test, number, wanted)))
                    if end == 0xFF:
                        return end
                elif op == 0xF4:
                    test, before = self.get(p + 1), ()
                    p += 2
                    while self.get(p) != 0xF5:
                        more = before
                        if self.get(p) == 0xF6:
                            more, before = (*before, (test, self.get(p + 1), True)), (*before, (test, self.get(p + 1), False))
                        p += 2 if self.get(p) == 0xF6 else 1
                        if read((0xF8, 0xFF), (*tests, *more)) == 0xFF:
                            return 0xFF
                    p += 1
                else:
                    p += 2 if op == 0xF9 or op == 0xF6 and 0xF8 in ends else 1

        if p:
            read((0xFF,), ())
        return out


def bit(g, at, n, on):
    old = g.u8(at + n // 8)
    g.w8(at + n // 8, old | 1 << n % 8 if on else old & ~(1 << n % 8))


def things(g):
    return [tuple(map(int, t.split(","))) for t in g.cmd("mod_cmd", name="bof3.things", args="")["reply"].split()]


def map_now(g):
    """What the map page would show: (area, x, y, shown), doors, things."""
    head, doors, found = g.cmd("mod_cmd", name="bof3.map", args="")["reply"].split("|")
    n = [int(v) for v in head.split()]
    return (n[0], n[1], n[2], n[4]), [tuple(map(int, d.split(","))) for d in doors.split()], found.split()


def arrivals(g):
    """A cell to arrive at in each area: where a door of another one leads."""
    kept = g.work / "arrivals.json"
    if kept.exists():
        return {int(k): v for k, v in json.loads(kept.read_text()).items()}
    out = {}
    for n in range(200):
        g.load("base")
        g.warp(n, 20, 20)
        for e in g.exits():
            if e["to"] < 200 and (e["to"] != n or n not in out):
                out.setdefault(e["to"], [e["x"], e["y"]])
        if n not in out:
            seen = [p for p in g.people() if p["slot"] < 30]
            if seen:
                out.setdefault(-n - 1, [int(seen[0]["x"]) + 1, int(seen[0]["y"])])
    out = {n: out.get(n) or out.get(-n - 1) or [20, 20] for n in range(200)}
    out.update({n: [20, 20] for n in CLEARINGS})
    kept.write_text(json.dumps(out))
    return out


def go(g, n, cell):
    g.load("base")
    g.warp(n, *cell)
    for _ in range(12):
        g.step(20)
        if g.u16(GAME_MODE) == 2 and map_now(g)[0][0] == n:
            break


def check_things(g, areas, cells):
    count = {k: [0, 0] for k in ("cupboards", "chests, bags, hidden", "always full", "genes", "lying there in the story", "standing there now")}
    bad = []

    def say(what, ok, where):
        count[what][0] += 1
        count[what][1] += not ok
        if not ok:
            bad.append(f"{what}: {where}")

    for n in areas:
        go(g, n, cells[n])
        if g.u16(AREA) != n:
            bad.append(f"area {n}: could not get there")
            continue
        area = Area(g, n)
        world = g.u8(AREA + 2) & 1
        kept = g.read(SCENARIO, 1), g.read(STORY, 0xC8), g.read(SPOTS, 0x60), g.read(GENES, 4), g.read(SAVE + 0xB74, 32)
        now, standing = things(g), []
        for i in range(32):                      # who was made from a record for a chest, a sack or something hidden
            a = g.read(ACTORS + 0x98 * i, 0x98)
            if a[0] & 1 and a[6] == 9 and not world:
                x, y = struct.unpack_from("<h", a, 0x36)[0], struct.unpack_from("<h", a, 0x3A)[0]
                standing.append((x, y, a[5]))
                say("standing there now", any(t[:2] == (x, y) and t[3] in (CHEST, BAG, UNSEEN) for t in now), (n, x, y))

        def story(tests):
            """The point of the story at which all of these hold."""
            g.write(SCENARIO, kept[0]); g.write(STORY, kept[1])
            for test, number, yes in tests:
                if test == 0 and yes:
                    g.w8(SCENARIO, number)
            for test, number, yes in tests:
                if test in (2, 12):
                    bit(g, STORY + (8 * g.u8(SCENARIO) if test == 2 else 0xA0), number, yes)

        wanted = {}
        for x, y, _, _, flag, item, kind, _ in () if world else area.rows():
            if not item & 0x80 and flag | item | kind:
                wanted.setdefault((CUPBOARD, flag, (x, y) if flag == 0xFF else 0), (x, y, ()))
        for kind, b, tests in () if world else area.records():
            if kind == 9:
                what = UNSEEN if b[11] & 1 else BAG if b[12] & 1 else CHEST
                wanted[what, b[8], tests] = b[5], b[7], tests
            elif kind <= 5 and b[1] << 8 | b[2] == 0x279:
                for test, number, _ in tests:
                    if test == 16:
                        wanted[GENE, number, tests] = b[7], b[9], tests
        full, parts = set(), 0
        for (what, flag, _), (x, y, tests) in wanted.items():
            story(tests)
            name = "genes" if what == GENE else "always full" if flag == 0xFF else "cupboards" if what == CUPBOARD else "chests, bags, hidden"
            if flag == 0xFF:                     # a cupboard; or one of several sacks, where the game put it this time
                if what != CUPBOARD:
                    x, y = next((v[:2] for v in standing if v[2] == 0xFF), (-1, -1))
                if (x, y) not in full:
                    say(name, (x, y, flag, what, 0) in things(g), (n, x, y))
                full.add((x, y))
                continue
            at = GENES if what == GENE else CHESTS if what == CUPBOARD else SPOTS
            got = []
            for on in (False, True):
                bit(g, at, flag, on)
                got.append((x, y, flag, what, int(on)) in things(g))
            say(name, all(got), (n, x, y, flag, what, got))
        for kind, b, tests in area.records() if n in LYING else ():
            if kind > 5 or b[1] << 8 | b[2] != LYING[n][0] or b[10] != 4:       # 6: somebody who only stands there
                continue
            story(tests)
            x, y, item = b[7], b[9], None
            if n == 94:
                at, number = STORY + 8 * g.u8(SCENARIO), next(v for t, v, _ in tests if t == 2 and v in (34, 35))
            elif n in (75, 86):
                at, number, parts = STORY + 80, 32 + 5 * (n == 86) + parts, parts + 1
            else:
                at, number = STORY + 0xA0, LYING[n][1]
            got = []
            for on in (False, True):
                if n == 145:                     # counts as taken while the key is in the bag
                    g.w8(SAVE + 0xB74 + 31, 11 * on)
                else:
                    bit(g, at, number, on)
                got.append(any(t[:2] == (x, y) and t[3] == LYING[n][2] and t[4] == on for t in things(g)))
            say("lying there in the story", all(got), (n, x, y, got))
        g.write(SCENARIO, kept[0]); g.write(STORY, kept[1]); g.write(SPOTS, kept[2]); g.write(GENES, kept[3]); g.write(SAVE + 0xB74, kept[4])
    return count, bad


def check_places(g, areas, cells):
    count = {k: [0, 0] for k in ("arrived", "view turned left", "view turned right", "state loaded", "after a fight", "through an exit", "doors")}
    bad, skipped = [], []

    def here(what, n):
        for _ in range(8):
            (area, x, y, shown), doors, _things = map_now(g)
            sx, sy = g.spot()
            ok = shown and area == g.u16(AREA) and (x, y) == (int(sx), int(sy))
            if ok:
                break
            g.step(15)
        count[what][0] += 1
        count[what][1] += not ok
        if not ok:
            bad.append(f"{what}: area {n}, the map says {area} {x},{y} {shown}, the party is in {g.u16(AREA)} at {sx:.1f},{sy:.1f}")
        return doors

    def after_fight(n):
        """In a clearing one starts after a few steps."""
        g.step(60)
        if g.state()["mode"] != "battle":
            return False
        g.fight()
        g.settle()
        if g.state()["free"]:
            here("after a fight", n)
        return True

    for n in areas:
        try:
            go(g, n, cells[n])
            if map_now(g)[0][0] != n or not g.state()["free"]:
                skipped.append(n)
                continue
            doors = here("arrived", n)
            for e in g.exits():                  # its mark lies in front of the middle of its cells, and leads where the exit leads
                count["doors"][0] += 1
                if not any(min(abs(x - a) + abs(y - b) for a, b in e["cells"]) <= 1 and to == e["to"] for x, y, to, _ in doors):
                    count["doors"][1] += 1
                    bad.append(f"doors: area {n}, {e['cells'][0]} to {e['to']}")
            g.save("there")
            for button, what in (("LEFT", "view turned left"), ("RIGHT", "view turned right")):
                g.step(40, "R1", button)
                g.step(30)
                here(what, n)
                x, y = map(int, g.spot())
                g.step(20, "DOWN")
                g.step(20)
                if after_fight(n):
                    break
                if (x, y) != tuple(map(int, g.spot())):
                    here(what, n)
            g.load("base")
            g.step(30)
            g.load("there")
            here("state loaded", n)
            if n % 10 == 0 and g.random_battle(60):
                after_fight(n)
            g.load("there")
            ways = [e for e in g.exits() if e["to"] != n and e["to"] < 200]
            if ways and g.leave(ways[0]) and g.u16(AREA) != n and g.state()["free"]:
                here("through an exit", g.u16(AREA))
        except (Stuck, OSError, ValueError) as e:
            skipped.append(n)
            print(f"area {n}: {str(e)[:120]}", flush=True)
            if g.process.poll() is not None:
                raise
    return count, bad, skipped


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("what", choices=("things", "places"))
    p.add_argument("--exe", required=True); p.add_argument("--disc", required=True); p.add_argument("--work", type=Path, required=True)
    p.add_argument("areas", nargs="*", type=int)
    a = p.parse_args()
    start, skipped = time.time(), []
    with Game(a.exe, a.disc, a.work) as g:
        if not g.load_game(1):
            sys.exit("no saved game in WORK/cards/card1.mcd")
        g.warp(77, 115, 7)                       # somewhere with a map, so that this playthrough has its number
        g.step(100)
        g.save("base")
        cells = arrivals(g)
        if a.what == "things":
            count, bad = check_things(g, a.areas or range(200), cells)
        else:
            count, bad, skipped = check_places(g, a.areas or range(200), cells)
    for what, (all_, wrong) in count.items():
        print(f"{what:22} {all_:5} checked {wrong:4} wrong")
    print(*bad, sep="\n")
    if skipped:
        print("not walked in:", *skipped)
    print(f"{time.time() - start:.0f} s")
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
