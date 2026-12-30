"""Does anything on the maps change its size or its foot by itself? Walks a little in every area that has plants and compares every
corner of every plant, picture by picture, with the place the camera gives it. What is left is what the game or this port adds: the
rounding to whole dots, and faults.

  python tools/robot/steady.py GAME.exe DISC.cue WORK [--areas 6,37] [--new] [--views 4]

WORK/cards/card1.mcd is a card with a save in place 1; without one a new game is started. The options are those of the bof3.ini and the
settings.toml beside GAME.exe. --new: with "New trees and plants" on, where one picture that looks at the camera is all there is.
With Steady 3D nothing may move by more than a tenth of a dot from one picture to the next. Without it every corner lies on a whole dot,
as on the PlayStation: then run it once without and once with the wind, and the numbers have to be the same.
"""
import argparse
from collections import defaultdict
import math
import os
from pathlib import Path
import struct

from bof3 import Game, Stuck
from where import us

MAP = us(0x80104000)
PARTS, CORNER_X, CORNER_Y = us(0x8017F79C), us(0x8017F7A8), us(0x8017F814)
DRAW, DRAW_END = us(0x8015642C), us(0x8015684C)


def plants(g):
    """Where the plants of this map stand, as (x, y, kind)."""
    raw, at, out = g.read(MAP + 4 * g.u16(MAP + 0x24), 0x8000), 0, []
    while at + 4 < len(raw) and any(raw[at:at + 4]):
        size = 4 * struct.unpack_from("<H", raw, at + 2)[0]
        r = at + 4
        while r < min(at + size, len(raw) - 4) and raw[r + 2]:
            kind = raw[r + 3]
            if kind and (kind < 15 and kind != 4 or 49 <= kind < 63 and kind != 52):
                out.append((raw[at + 1] - 1, raw[at], kind & 15))
            r += 4 * raw[r + 2]
        if not size:
            break
        at += size
    return out


def places(g, most):
    """Cells to stand on, so that every kind of plant is in the picture at least once."""
    w, h, codes = g.grid()
    all_plants, out = plants(g), []
    left = {kind for *_, kind in all_plants}
    free = [(x, y) for y in range(2, h - 2) for x in range(2, w - 2) if codes[y * w + x] & 0xF0 in (0, 0x60)]
    near = {p: [k for x, y, k in all_plants if abs(x + y - sum(p)) < 9 and abs(x - y - p[0] + p[1]) < 9] for p in free[::1 + len(free) // 700]}
    while left and near and len(out) < most:
        best = max(near, key=lambda p: 50 * len(left & set(near[p])) + len(near[p]))
        if not left & set(near[best]):
            break
        out.append(best)
        left -= set(near.pop(best))
    return out


def read_log(lines):
    """The pictures in the log of bof3_smooth.cpp (write_stood)."""
    camera, rows = None, []
    for line in lines:
        q = line.split()
        if q[0] == "P":
            if camera:
                yield camera, rows
            v = [int(x) for x in q[1:]]
            camera, rows = {"n": v[0], "area": v[1], "turn": [[c / 4096 for c in v[2 + 3 * i:5 + 3 * i]] for i in range(3)], "move": v[11:14],
                            "middle": (v[14] / 65536, v[15] / 65536), "h": v[16]}, []
        elif DRAW <= int(q[2], 16) < DRAW_END and len(q) == 24:
            rows.append({"key": tuple(int(x) for x in q[3:9]), "tall": int(q[9]), "corners": [(int(q[13 + 3 * i]) / 65536, int(q[14 + 3 * i]) / 65536) for i in range(4)]})
    if camera:
        yield camera, rows


def seen(camera, at):
    v = [camera["move"][i] + sum(a * b for a, b in zip(camera["turn"][i], at)) for i in range(3)]
    return (camera["middle"][0] + v[0] * camera["h"] / v[2], camera["middle"][1] + v[1] * camera["h"] / v[2]) if v[2] > 1 else (1e6, 1e6)


def errors(camera, rows, corners, new):
    """For every plant in the picture: how far each corner is from its place, without the lean that all upper ones share."""
    found = defaultdict(list)
    for r in rows:
        found[r["key"]].append(r)
    for key, parts in found.items():
        kind, (x, y, low) = key[0] & 15, key[3:]
        off, inside = [], False
        for j, part in enumerate(parts):
            ox, oy = corners[kind - 1][j]
            if new:
                right = camera["turn"][0][:2]
                wide = math.hypot(*corners[kind - 1][0]) / math.hypot(*right) * (-1 if j else 1)
                ox, oy = right[0] * wide, right[1] * wide
            for i, (dx, dy) in enumerate(part["corners"]):
                ex, ey = seen(camera, (x + (i < 2) * ox, y + (i < 2) * oy, low - (0 if i & 1 else part["tall"])))
                inside |= 0 < ex < 320 and 0 < ey < 240
                off.append((dx - ex, dy - ey, i))
        if inside:
            lean = sum(a for a, _, i in off if not i & 1) / sum(1 for *_, i in off if not i & 1)
            yield key, [(a - (0 if i & 1 else lean), b) for a, b, i in off]


def main():
    args = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    args.add_argument("game"); args.add_argument("disc"); args.add_argument("work")
    args.add_argument("--areas", help="only these, by number")
    args.add_argument("--views", type=int, default=4, help="at most so many places in an area")
    args.add_argument("--new", action="store_true")
    a = args.parse_args()
    log = Path(a.work).resolve() / "stand.log"
    log.parent.mkdir(parents=True, exist_ok=True)
    os.environ["BOF3_STAND_LOG"] = str(log)
    worst, missed = {}, []                       # plant -> the most a corner moved from one picture to the next
    with Game(a.game, a.disc, a.work) as g:
        if (g.work / "cards/card1.mcd").exists():
            g.load_game(1)
        else:
            g.new_game()
        raw = [struct.unpack("<54h", g.read(at, 108)) for at in (CORNER_X, CORNER_Y)]
        corners = [list(zip(raw[0][6 * k:6 * k + 6], raw[1][6 * k:6 * k + 6])) for k in range(9)]
        for area in [int(n) for n in a.areas.split(",")] if a.areas else range(200):
            try:
                views = places(g, a.views) if g.warp(area, 10, 10) else missed.append(area) or []
                for x, y in views:
                    g.warp(area, x, y)
                    g.no_battles()
                    g.step(16)
                    start = log.stat().st_size
                    for button in ("RIGHT", "DOWN", "LEFT", "UP"):
                        g.step(22, button)
                    g.step(12)
                    with log.open() as f:
                        f.seek(start)
                        text = f.read()
                    last = {}
                    for camera, rows in read_log(text[text.find("P "):].splitlines()):
                        if camera["area"] != area:
                            continue
                        for key, now in errors(camera, rows, corners, a.new):
                            n, was = last.get(key, (0, []))
                            last[key] = camera["n"], now
                            step = max(max(abs(p - r), abs(q - s)) for (p, q), (r, s) in zip(now, was)) if n == camera["n"] - 1 and len(was) == len(now) else 0
                            worst[area, key] = max(worst.get((area, key), 0), step)
            except (Stuck, OSError) as e:
                missed.append(area)
                print(f"area {area}: {e}")
                if g.process.poll() is not None:
                    break
    for most in (0.1, 0.5, 1.0):
        bad = [k for k, step in worst.items() if step > most]
        print(f"more than {most} dot in one picture: {len(bad)} of {len(worst)} plants, in {len({k[0] for k in bad})} of {len({k[0] for k in worst})} areas")
    print(f"the most: {max(worst.values(), default=0):.2f} dots", *(["not reached:", *missed] if missed else []))


if __name__ == "__main__":
    main()
