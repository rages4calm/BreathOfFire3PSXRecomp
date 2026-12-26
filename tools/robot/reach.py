"""What can be reached at a point of the story without moving the story on: which maps, chests and hiding places.

  python tools/robot/reach.py GAME.exe DISC.cue WORK STATE [--minutes 30] [--without 5]

The robot walks through every door it can get to, from a saved state on, and looks which places it could stand next to.
A door that starts a scene is noted and not taken. The places are read from the area data in memory (chests, and the
search points of the setup stream). --without takes a story item (its number) out of the bag first: what is left is where
somebody can go who still lacks it. --at AREA,X,Y begins in another place at the same point of the story, for ways the robot
does not take by itself (the travel machines, ships). One line per map goes to WORK/reach-STATE.jsonl; Archipelago's logic is made from it.
"""
import argparse
import json
import os
import struct
import sys
import time
from collections import deque

from bof3 import AREA, AREA_LOADS, Game, Stuck
from where import us

VITAL = us(0x801448D8) + 0xB74                   # the story items in the bag
LENGTHS = us(0x801C8444)                         # how long each record of a setup stream is, by its kind
CONTROL = {0xF0: 3, 0xF1: 3, 0xF4: 2, 0xF5: 1, 0xF6: 2, 0xF7: 1, 0xF8: 1, 0xF9: 2, 0xFA: 1, 0xFD: 1, 0xFE: 1}


def places(g):
    """[(hidden, flag, x, y, number of cells)] of this area. A chest record is a run of cells, a search point one."""
    at, out = g.u32(AREA_LOADS + 4 * g.u16(AREA)), []
    last = struct.unpack("b", g.read(at + 0x31, 1))[0]
    if last >= 0:
        raw = g.read(g.u32(at + 0x2C), 8 * (last + 1))
        for x, y, flags, length, flag, item, kind, _ in struct.iter_unpack("8B", raw):
            if flag != 255 and (item or kind) and not (item & 0x80 and kind != 255):
                out.append((0, flag, x, y))
    lengths, raw, i = g.read(LENGTHS, 16), g.read(g.u32(at), 0x1800), 0
    while raw[i] != 0xFF:
        code = raw[i]
        if code >= 0xF0:
            if code not in CONTROL:
                break
            i += CONTROL[code]
            continue
        if code >> 4 == 9 and raw[i + 8] != 255:
            out.append((1, raw[i + 8], raw[i + 5], raw[i + 7]))
        i += lengths[code >> 4]
    return out


def main():
    args = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    args.add_argument("game"); args.add_argument("disc"); args.add_argument("work"); args.add_argument("state")
    args.add_argument("--minutes", type=float, default=30)
    args.add_argument("--without", type=int, default=0)
    args.add_argument("--at", default="", metavar="AREA,X,Y")
    a = args.parse_args()
    a.name = a.state + (f"-no{a.without}" if a.without else "") + (f"-at{a.at.split(',')[0]}" if a.at else "")
    os.environ["PSX_X_STATE_ALLOW_PROFILE_MISMATCH"] = "1"
    end, seen, found, doors = time.time() + 60 * a.minutes, {}, {}, set()
    out = open(os.path.join(a.work, f"reach-{a.name}.jsonl"), "w", encoding="utf-8")
    with Game(a.game, a.disc, a.work, a.state) as g:
        def ready():
            g.no_battles()
            g.peace = True
            return g.play_on(3000)
        ready()
        for i in range(32):
            if a.without and g.u8(VITAL + i) == a.without:
                g.w8(VITAL + i, 0)
        if a.at:
            if not g.warp(*map(int, a.at.split(","))):
                raise SystemExit("could not go to " + a.at)
            ready()
        story = g.flags()

        def arrive(name, came):
            """Look round here; remember it when it is new ground."""
            area, cells = g.u16(AREA), g.reach()
            old = seen.setdefault(area, set())
            if cells <= old:
                return False
            old |= cells
            got = [p[:2] for p in places(g) if any((p[2] + dx, p[3] + dy) in cells for dx, dy in
                   ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1), (2, 0), (-2, 0), (0, 2), (0, -2)))]
            for p in got:
                found.setdefault(p, area)
            g.save(name)
            print(json.dumps(dict(area=area, came=came, cells=len(cells), places=got)), file=out, flush=True)
            return True

        queue, count = deque(), 0
        if arrive("reach-0", None):
            queue.append("reach-0")
        while queue and time.time() < end:
            node = queue.popleft()
            g.load(node); ready()
            area, exits, reach = g.u16(AREA), g.exits(), g.reach()
            for e in exits:
                if e["to"] >= 200 or not reach.intersection(e["from"]) or (e["x"], e["y"]) in seen.get(e["to"], ()) \
                        or (area, e["to"], e["x"], e["y"]) in doors:
                    continue
                doors.add((area, e["to"], e["x"], e["y"]))
                g.load(node); ready()
                note = ""
                try:
                    if not g.leave(e):
                        note = "no way"
                    elif not g.play_on(4000):
                        note = "no control"
                    elif g.flags() != story:
                        changed = [i for i, (p, q) in enumerate(zip(story, g.flags())) if p != q]
                        note = "story" if min(changed) < 160 else ""       # below: rows of the story; above: event flags
                except (Stuck, OSError) as error:
                    note = str(error)[:80]
                    if g.process.poll() is not None:
                        raise
                if note:
                    print(json.dumps(dict(area=area, to=e["to"], note=note)), file=out, flush=True)
                    continue
                count += 1
                if arrive(f"reach-{count}", [area, e["to"]]):
                    queue.append(f"reach-{count}")
        with open(os.path.join(a.work, f"cells-{a.name}.json"), "w", encoding="utf-8") as f:
            json.dump({area: sorted(cells) for area, cells in seen.items()}, f)
        print(json.dumps(dict(done=not queue, areas=sorted(seen), places=sorted(found), left=len(queue))), file=out, flush=True)
        print(a.name, len(seen), "maps", len(found), "places", "all" if not queue else f"{len(queue)} left")


if __name__ == "__main__":
    sys.exit(main())
