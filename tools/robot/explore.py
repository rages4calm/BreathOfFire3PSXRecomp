"""Play on without being told how: talk to everyone, take every way out, and notice when the story moves.

A step of the story shows as a changed story flag, so nothing here needs to know the plot. Each step is saved as a
state named after how many came before it, and a later run can start from any of them.
"""
from __future__ import annotations

import json
import random
import time
from pathlib import Path

import minigames
from bof3 import SAVE, WAYS, Stuck
from where import us

WAYS_FILE = Path(__file__).with_name("ways.json")


FIELDS = 20, 63, 64, 72, 73, 110, 124, 125        # the open fields where one meets monsters of the world map


class Explorer:
    def __init__(self, game, name="story", seed=1, log=print, guide=()):
        """`guide` says where the story goes on, step by step (story.json): `areas`, the `flag` that shows the step is
        done, like "1.24", and when needed the cells to stand on (`at`), who to talk to (`talk`), who must lead
        (`leader`), which answer to give (`answer`), the areas on the way (`way`), and what to `do` once one of the
        cells in `from` can be walked to (a function of minigames.py). The explorer goes there first and
        tries everything there; without a guide, or when the way is not known yet, it looks everywhere."""
        self.g, self.name, self.log, self.random = game, name, log, random.Random(seed)
        self.tried, self.visits, self.links, self.steps, self.lead = {}, {}, {}, [], 0
        self.guide, self.now = list(guide), None
        self.ways = {int(a): set(to) for a, to in json.loads(WAYS_FILE.read_text())["ways"].items()}
        self.fresh, self.passed, self.idle, self.cannot, self.done = False, set(), 0, set(), -1
        self.last, self.flips = game.flags(), {}
        self.start = time.time()

    def news(self, why):
        now = self.g.flags()
        changed = [i * 8 + b for i in range(len(now)) for b in range(8) if (now[i] ^ self.last[i]) >> b & 1]
        self.last = now
        for f in changed:                    # guards on patrol flip theirs all the time: not news
            self.flips[f] = self.flips.get(f, 0) + 1
        changed = [f for f in changed if self.flips[f] < 4]
        if not changed:
            return False
        s = self.g.state()
        self.tried.clear()
        self.fresh, self.idle = True, 0
        self.steps.append(dict(frame=s["frame"], area=s["area"], scenario=s["scenario"], flags=changed, why=why))
        self.log(f"[{time.time() - self.start:4.0f}s] story {s['scenario']} flags "
                 f"{['%d.%d' % (f // 64, f % 64) if f < 1280 else 'e%d' % (f - 1280) for f in changed]} "
                 f"area {s['area']} at {s['x']},{s['y']} frame {s['frame']}: {why}")
        return True

    def reached(self, i, step):
        """Is this step of the guide done? By its flag, a byte of memory, or by standing in the area it leads to."""
        if "flag" in step:
            f = step["flag"]                 # "2.5", or "e39" for one of the event flags
            n = 1280 + int(f[1:]) if f[0] == "e" else int(f.split(".")[0]) * 64 + int(f.split(".")[1])
            return bool(self.last[n // 8] >> n % 8 & 1)
        if i not in self.passed:
            if "item" in step:
                done = step["item"] in self.g.read(SAVE + 0x774, 0x80)
            elif "vital" in step:                # keys, letters and the like have a bag of their own
                done = step["vital"] in self.g.read(SAVE + 0xB74, 32)
            elif "party" in step:
                done = step["party"] in self.g.read(us(0x80144F5A), 3)
            elif "memory" in step:
                address, mask, *value = step["memory"]
                done = self.g.u8(int(address, 16)) & mask == (value or [mask])[0]
            else:
                done = self.now is step and self.g.u16(us(0x80143F00)) == step["to"] and ("do" not in step or step.get("did"))
            if not done:
                return False
            self.passed.add(i)
        return True

    def goal(self):
        """The step the story wants next, or nothing. Steps before the last one done count as done. When nothing helps
        for a long time it looks one or two steps further: a flag in the guide may be the wrong one."""
        last = -1
        while True:                          # flags far ahead can be set early: only believe the next ten
            near = [i for i in range(last + 1, min(last + 11, len(self.guide)))
                    if (i == last + 1 or self.guide[i].get("flag", "")[:3] != "20."       # row 20 holds switches, not the story
                                       and "party" not in self.guide[i]                  # may be so by chance
                                       and not self.guide[i].get("early"))
                    and self.reached(i, self.guide[i])]
            if not near:
                break
            last = near[-1]
        self.done = last
        i = last + 1 + self.idle // 80 % 3
        step = self.guide[i] if i < len(self.guide) else {}
        if step is not self.now:
            self.now = step
            if step:
                self.fresh = True            # worth a state of its own
                self.log(f"next: {step.get('flag', '-')} in {step['areas']} {step.get('note', '')}")
        return step

    def far(self, goals):
        """How many doors lie between each area and the nearest of these."""
        back, out, todo = {}, {a: 0 for a in goals}, list(goals)
        for a, tos in self.ways.items():
            for to in tos:
                back.setdefault(to, []).append(a)
        for at in todo:
            for a in back.get(at, ()):
                if a not in out:
                    out[a] = out[at] + 1
                    todo.append(a)
        return out

    def rooms(self, area, exits, reach, targets):
        """Many maps are several rooms joined by doors back into the same map. Which doors here lead to one of these
        cells: door number -> how many doors it still takes. Nothing when a target can be walked to already."""
        beside = lambda c: {c, (c[0] + 1, c[1]), (c[0] - 1, c[1]), (c[0], c[1] + 1), (c[0], c[1] - 1)}
        wanted = set().union(*(beside(tuple(c)) for c in targets)) if targets else set()
        if not wanted or wanted & reach:
            return {}
        ground, inner = self.g.ground(), {n: e for n, e in enumerate(exits) if e["to"] == area}
        rooms = {}
        for n, e in inner.items():
            start = (e["x"], e["y"], ground.floors.get((e["x"], e["y"]), 0))
            seen, queue = {start}, [start]
            for at in queue:
                for to in ground.steps(at):
                    if to not in seen:
                        seen.add(to)
                        queue.append(to)
            rooms[n] = {c[:2] for c in seen}
        left = {n: 0 for n in inner if rooms[n] & wanted}
        queue = list(left)
        for n in queue:
            for m in inner:
                if m not in left and rooms[m].intersection(inner[n]["from"]):
                    left[m] = left[n] + 1
                    queue.append(m)
        return left

    def options(self):
        g, area = self.g, self.g.u16(us(0x80143F00))
        reach = g.reach()
        x, y = g.spot()
        step = self.goal()
        out, goals, leader = [], step.get("areas", ()), g.leader()
        here = area in goals
        way = step.get("way", [])
        far_off = {} if here or not goals else self.far([way[way.index(area) + 1]] if area in way[:-1] else goals)
        if here:
            for cx, cy in step.get("at", ()):
                key = area, "at", cx, cy, leader
                near = [c for c in ((cx, cy), (cx + 1, cy), (cx, cy + 1), (cx - 1, cy), (cx, cy - 1)) if c in reach]
                done = self.tried.get(key, 0)
                if near and done < max(2, len(near)):    # some things only answer from one side
                    out.append((done * 300 - 1000 + len(out), key, (near[done % len(near)], (cx, cy))))
        for p in g.people():
            if p["slot"] >= 30 or p["talk"] == 0xFFFF:
                continue
            if any((round(p["x"]) + dx, round(p["y"]) + dy) in reach
                   for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1), (2, 0), (-2, 0), (0, 2), (0, -2))):
                thing = 200 if p["flags"] & 0x40 else 0
                key = area, "talk", p["script"], p["talk"], thing, leader
                if thing and key in self.tried:      # beds, books and shelves say the same thing every time
                    continue
                wanted = -900 if here and p["talk"] & 0x7FFF in step.get("talk", ()) else 0
                out.append((self.tried.get(key, 0) * 1000 + wanted + thing + abs(p["x"] - x) + abs(p["y"] - y), key, p))
        exits = g.exits()
        done = any(k[:3] == (area, "do", step.get("do")) for k in self.tried)
        targets = (step.get("at") if done and step.get("at") else step.get("from", step.get("at", ()))) if here else ()
        if here and "talk" in step and not targets:
            targets = [(round(p["x"]), round(p["y"])) for p in g.people() if p["talk"] & 0x7FFF in step["talk"]]
        if far_off:
            best = min((far_off.get(e["to"], 99) for e in exits if e["to"] != area), default=99)
            targets = [c for e in exits if e["to"] != area and far_off.get(e["to"], 99) == best < 99 for c in e["cells"]]
        rooms = self.rooms(area, exits, reach, targets)
        if targets and area in minigames.LEVERS and (pull := minigames.lever(g, targets)):
            dx, dy = minigames.LEVERS[area][pull]
            out.append((-2900, (area, "look", *pull, "lever"), {(pull[0] - dx, pull[1] - dy): (dx, dy)}))
        for n, e in enumerate(exits):
            if reach.intersection(e["from"]):
                key = area, "exit", n
                far = min(abs(c[0] - x) + abs(c[1] - y) for c in e["cells"])
                cost = self.tried.get(key, 0) * 1000 + 300 + 120 * self.visits.get((e["to"], e["x"] // 8, e["y"] // 8), 0) + far
                if e["to"] in far_off and e["to"] != area:       # on the way: walk past everything else, but not for ever
                    cost = far - 3000 + 500 * far_off[e["to"]] + 700 * self.tried.get(key, 0)
                if n in rooms:
                    cost = far - 2500 + 500 * rooms[n] + 700 * self.tried.get(key, 0)
                elif here and e["to"] == step.get("to"):
                    cost += 200 - 1000                                   # the way out of here, once its things are done
                elif here and e["to"] not in (*goals, area):
                    cost += 1500                                         # stay until everything here was tried
                out.append((cost, key, e))
        ground = g.ground()                  # places to look at or open: keyholes, notes, levers
        for i, code in enumerate(ground.codes):
            if code & 0xF0 == 0x50 and code != 0x52:
                cx, cy = i % ground.w, i // ground.w
                key = area, "look", cx, cy, leader
                sides = {(cx - dx, cy - dy): (dx, dy) for dx, dy in WAYS if (cx - dx, cy - dy) in reach}
                if area in minigames.BELTS and (cx, cy) in minigames.LEVERS.get(area, ()):
                    continue                 # pulled only on purpose
                if sides and key not in self.tried and [cx, cy] not in step.get("avoid", ()):
                    out.append((100 + abs(cx - x) + abs(cy - y), key, sides))
        if not exits:                        # a field by the road: walk off its edge
            for side, (edge, way) in enumerate(((min(reach), (-1, 0)), (max(reach), (1, 0)),
                                                (min(reach, key=lambda c: c[1]), (0, -1)),
                                                (max(reach, key=lambda c: c[1]), (0, 1)))):
                key = area, "edge", side
                out.append((self.tried.get(key, 0) * 1000 + 30 + side, key, (edge, way)))
        # ground nobody has walked yet: stepping on some of it starts scenes
        far = [c for c in reach if (area, "cell", c[0] // 8, c[1] // 8) not in self.tried]
        if far:
            c = min(far, key=lambda c: abs(c[0] - x) + abs(c[1] - y))
            out.append((250 + abs(c[0] - x) + abs(c[1] - y), (area, "cell", c[0] // 8, c[1] // 8), c))
        return sorted(out, key=lambda o: o[0])

    def sail(self):
        """One leg of the voyage: to the step's own spot, or to the shore that leads on."""
        g, step, area = self.g, self.goal(), self.g.u16(us(0x80143F00))
        goals, way = step.get("areas", ()), step.get("way", [])
        if step.get("do") == "ram" and area in goals:
            done = minigames.ram(g)
            if not minigames.afloat(g):
                g.play_on(30000)
            return self.news("ram"), (area, "ram", str(done))
        cells = [tuple(c) for c in step.get("at", ())] if area in goals else []
        if not cells:
            left = {step.get("to"): 0} if area in goals else self.far([way[way.index(area) + 1]] if area in way[:-1] else goals)
            exits = g.exits()
            best = min((left.get(e["to"], 99) for e in exits), default=99)
            cells = [c for e in exits if left.get(e["to"], 99) == best for c in e["cells"]]
            ground = g.ground()              # the landing is just past the edge
            cells = [n for x, y in cells for n in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1), (x, y))
                     if ground.code(*n) >> 4 == 0xA] or cells
        done = minigames.sail(g, cells)
        if done:                             # nothing started by itself: land here
            g.tap("CROSS", 3, 30)
        if not minigames.afloat(g):
            g.play_on(30000)
        return self.news(f"sail to {cells[:1]}"), (area, "sail", str(done))

    def turn(self):
        g = self.g
        g.peace = self.random.random() > 0.1     # now and then a random fight, not at every step
        if minigames.afloat(g):
            return self.sail()
        if g.u16(us(0x80143F00)) == 189:             # the open desert: nobody is ever "free" there
            done = minigames.desert(g)
            return self.news("the desert"), (189, "do", "desert", str(done))
        if not g.state()["free"]:
            if not g.play_on(30000):
                g.shot("stuck")
                raise Stuck(f"no control after 30000 frames: {g.state()}")
            self.news("scene")
        self.idle += 1
        if g.cheat and self.idle % 10 == 1:
            g.heal()
        x, y = g.spot()
        area = g.u16(us(0x80143F00))
        self.tried[area, "cell", int(x) // 8, int(y) // 8] = 1
        choices = self.options()
        step = self.goal()
        there = area in step.get("areas", ())
        answer = step.get("answer", 0) if there else 0
        if not isinstance(answer, list):         # nothing new for a while: the other answer may be the right one
            answer = (answer + self.idle // 10) % 2 if answer < 2 else answer
        g.answers, g.lose = answer if isinstance(answer, list) else [answer], there and "lose" in step
        if area in FIELDS and not there and self.tried.get((area, "edge"), 0) < 6:
            self.tried[area, "edge"] = self.tried.get((area, "edge"), 0) + 1     # a meeting on the world map: any edge leads back to it
            for _ in range(15):
                g.step(60, "CIRCLE", *WAYS[(-1, 0)])
                if g.u16(us(0x80143F00)) != area or not g.state()["free"]:
                    break
            g.settle()
            if g.u16(us(0x80143F00)) != area:
                del self.tried[area, "edge"]
            return self.news("edge"), (area, "edge")
        near = next((c for c in step.get("from", ()) if tuple(c) in g.reach()), None)
        key = area, "do", step.get("do"), str(near)
        if there and "do" in step and (near or not step.get("from")) and self.tried.get(key, 0) < 4:
            self.tried[key] = self.tried.get(key, 0) + 1
            step["did"] = getattr(minigames, step["do"])(g) is not False
            if not g.state()["free"]:
                g.play_on(30000)
            return self.news(f"do {step['do']}"), key
        if "leader" in step and area in step["areas"] and g.leader() != step["leader"] and id(step) not in self.cannot:
            if g.lead(step["leader"]):
                return False, (area, "leader", g.leader())
            self.cannot.add(id(step))
        if (not choices or choices[0][0] > 900) and self.lead < 3 and g.state()["party"] > 1 and not g.u8(us(0x80143F02)) & 1:
            self.lead += 1                   # some things only work for one of the party
            if g.switch():
                return False, (area, "leader", g.leader())
        if not choices or choices[0][0] > 2000:      # out of ideas: perhaps something it bumped into has gone
            g.walls.pop(area, None)
            g.bumps.clear()
            choices = self.options()
        if not choices:
            raise Stuck(f"nothing to do here: {g.state()}")
        _, key, what = choices[0]
        if key[1] == "exit":
            self.lead = 0
        self.tried[key] = self.tried.get(key, 0) + 1
        if key[1] == "talk":
            slot = next((p["slot"] for p in g.people() if (p["script"], p["talk"]) == key[2:4]), None)
            if slot is not None:
                g.talk(slot)
        elif key[1] == "exit":
            if g.leave(what):
                self.links[str(key)] = g.u16(us(0x80143F00))
                to = what["to"], what["x"] // 8, what["y"] // 8
                self.visits[to] = self.visits.get(to, 0) + 1
        elif key[1] == "at":
            if g.go(what[0]):
                (nx, ny), (cx, cy) = what
                way = (cx - nx, cy - ny) if (cx, cy) != (nx, ny) else None
                if way:
                    g.push(way)
                if g.state()["free"]:        # "press": the leader's own action, for switches and bells
                    g.tap("TRIANGLE" if "press" in step else "CROSS", 4, 20)
                for way in () if way else WAYS:     # some places only notice a step across the middle of the cell
                    if not g.state()["free"] or g.u16(us(0x80143F00)) != area or not g.go(what[0]):
                        break
                    g.step(12, *WAYS[way])
                    g.step(6)
        elif key[1] == "look":
            if g.go(*what):
                x, y = g.spot()
                near = min(what, key=lambda c: abs(c[0] - x) + abs(c[1] - y))      # Garr stands between the cells
                for turn in (4, 6, 8):           # a short press is lost while the others still walk
                    if not g.go(near):
                        break
                    g.step(turn, *WAYS[what[near]])
                    g.step(4)
                    g.tap("CROSS", 3, 20)
                    if not g.state()["free"]:
                        break
        elif key[1] == "edge":
            for _ in range(8):               # battles get in the way
                if g.go(what[0]):
                    g.push(what[1])
                    g.settle()
                    break
                if not g.state()["free"]:
                    g.play_on(30000)
                if g.u16(us(0x80143F00)) != area:
                    break
        else:
            g.go(what)
        if not g.state()["free"]:
            g.play_on(30000)
        return self.news(f"{key[1]} {key[2:]}"), key

    def play(self, seconds, done=lambda g: False):
        while time.time() - self.start < seconds and not done(self.g):
            self.turn()
            if self.fresh and self.g.state()["free"]:
                self.fresh = False
                self.goal()                  # one state for each step of the guide
                self.g.save("%s-%03d" % (self.name, self.done + 1))
        (self.g.work / f"{self.name}.json").write_text(json.dumps(dict(steps=self.steps, links=self.links), indent=1))
