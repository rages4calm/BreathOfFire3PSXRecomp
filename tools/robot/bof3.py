"""Drive a debug build of the game for testing: hidden, silent, one step at a time.

It reads the game's memory instead of looking at pictures. Addresses come from bof3-decomp (CC0).
Only for testing: it needs the debug build (`tools/build.py --mode debug`), never a release.
The work folder holds saves, states and pictures, which are game data: keep it outside the repo.
"""
from __future__ import annotations

from collections import deque
import json
import os
import re
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import time

import minigames
from where import REGION, us

NAMES = json.loads(Path(__file__).with_name("names.json").read_text())
BUTTONS = {n: 1 << i for i, n in enumerate(
    "SELECT L3 R3 START UP RIGHT DOWN LEFT L2 R2 L1 R1 TRIANGLE CIRCLE CROSS SQUARE".split())}
# The robot names buttons by what they do in the American game; the Japanese one has the same jobs on other buttons.
MOVED = {"CROSS": "CIRCLE", "CIRCLE": "SQUARE", "SQUARE": "TRIANGLE", "TRIANGLE": "CROSS"} if REGION == "japan" else {}

GAME_MODE, SUBSTATE, REQUEST = us(0x80143B90), us(0x80143B92), us(0x80143BB0)
AREA, SPAWNED, SAVE, GAME = us(0x80143F00), us(0x80143FC8), us(0x801448D8), us(0x80145E90)
SCENARIO, MESSAGE, BATTLE, MAP = us(0x80146870), us(0x801490A0), us(0x801462E0), us(0x8014931C)
ENCOUNTER_STEPS = us(0x80143F22)
LEADER_ID = 0x79
# the game keeps its button settings in this order
PAD_ORDER = "L2 R2 L1 R1 TRIANGLE CIRCLE CROSS SQUARE SELECT L3 R3 START UP RIGHT DOWN LEFT".split()
ACTORS, ACTOR, AREA_LOADS, ENEMIES = us(0x80146888), 0x98, us(0x8017F974), us(0x801EB630)
MODES = ("new game", "area load", "field", "menu", "message", "battle", "camera", "shop", "fishing",
         "ability menu", "shisu", "scene camera")
MEMBER, CHARACTER = 0x140, 0xA4
# cell types nobody can stand on (upper four bits of a cell's code)
LAYER_RECTS = 6      # which of the map's records holds the floor rectangles


# the pad turns with the map, not the camera: one map step is always the same two buttons
WAYS = {(0, -1): ("UP", "RIGHT"), (1, 0): ("RIGHT", "DOWN"), (0, 1): ("DOWN", "LEFT"), (-1, 0): ("LEFT", "UP")}


class Stuck(RuntimeError):
    pass


class Ground:
    live = False                             # whether the marked cells carry current: the factory
    wide = False                             # Garr takes two by two cells, counted from the upper left one

    def room(self, at, floor):
        """Whether the other three cells Garr covers there are free and level."""
        for dx, dy in ((1, 0), (0, 1), (1, 1)):
            n = at[0] + dx, at[1] + dy
            code = self.code(*n)
            if n in self.shut or code & 0xF0 in (0x10, 0x30, 0x40, 0xF0) and not (code == 0x11 and floor):
                return False
            beside = [at] if dx + dy < 2 else [(n[0] - 1, n[1]), (n[0], n[1] - 1)]
            if any(self.climb(b, n, floor) > 4 for b in beside):
                return False
        return True

    def code(self, x, y):
        return self.codes[y * self.w + x] if 0 <= x < self.w and 0 <= y < self.h else 0x10

    def climb(self, a, b, floor):
        """How big the step from one cell to the next is; the game refuses more than 4."""
        (ax, ay), (bx, by) = sorted((a, b))
        one, two = ay * self.w + ax, by * self.w + bx
        lift = 2 * floor * (self.lift[one] - self.lift[two])
        c = self.corners
        if ax != bx:
            return abs(c[4 * one + 1] + c[4 * one + 3] - c[4 * two] - c[4 * two + 2] + lift)
        return abs(c[4 * one + 2] + c[4 * one + 3] - c[4 * two] - c[4 * two + 1] + lift)

    def steps(self, at, extra=()):
        """The cells next to this one that can be walked to, as (x, y, floor)."""
        x, y, floor = at
        here = self.code(x, y)
        for facing, (dx, dy) in ((1, (0, -1)), (3, (1, 0)), (5, (0, 1)), (7, (-1, 0))):
            n = x + dx, y + dy
            if self.belts.get((x, y), (dx, dy)) != (dx, dy):
                continue                     # on a belt there is only one way
            if n in self.shut or not (0 <= n[0] < self.w and 0 <= n[1] < self.h):
                continue
            code, kind = self.code(*n), self.code(*n) & 0xF0
            low = self.climb((x, y), n, floor) <= 4
            if n in extra:
                ok = True
            elif here & 0xF0 == 0xB0 and (here & 15 == facing or here & 15 == 8 and facing in (3, 5)):
                ok = kind != 0x10            # climbing a ladder
            elif kind == 0x10:
                ok = code == 0x11 and floor
            elif kind == 0xA0:               # places on the world map can be stood on
                ok = self.world and (here & 0xF0 in (0xA0, 0xC0) or n in self.bare) and low
            elif kind in (0x30, 0x40, 0xD0, 0xF0):       # 0xD0: moss on a roof, the party slides off it
                ok = kind == 0xD0 and n in self.belts
            elif kind == 0x80 and self.live:
                ok = False                   # a circuit with current in it
            elif kind == 0x50:
                ok = code == 0x52 and low
            elif kind == 0x70:
                ok = low or here == 0x70     # hopping down a ledge
            elif kind == 0x20:
                ok = low and not (here & 0xF0 == 0x20 and (here ^ code) & 1)
            else:
                ok = low
            if ok and (not self.wide or n in extra or self.room(n, floor)):
                yield (*n, self.floors.get(n, floor))


class Game:
    def __init__(self, exe, disc, work, load=None, size="640x480"):
        self.bumps = {}
        self.peace = False              # True: no random fights while walking
        self.walls = {}                 # area -> cells found to be blocked by walking into them
        self.work = Path(work).resolve()
        for name in ("cards", "shots"):
            (self.work / name).mkdir(parents=True, exist_ok=True)
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        exe = Path(exe).resolve()
        env = dict(os.environ, PSX_X_DEBUG_PAUSE="1", SDL_AUDIODRIVER="dummy", BOF3_NO_BOXES="1",
                   # a controller somebody plays another game with must not press buttons here
                   SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT="0x0001/0x0001", SDL_JOYSTICK_HIDAPI="0", SDL_XINPUT_ENABLED="0")
        self.log = open(self.work / "game.log", "w")
        flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
        self.process = subprocess.Popen(
            [str(exe), "--hidden-window", "--no-launcher", "--game", f"game_{REGION}.toml" if REGION else "game.toml", "--disc", str(disc),
             "--memcard-dir", str(self.work / "cards"), "--debug-port", str(port)],
            cwd=exe.parent, env=env, stdout=self.log, stderr=subprocess.STDOUT, creationflags=flags)
        self._tie()
        self.port = port
        try:
            self._connect()
            self.cmd("turbo", enabled=1)
            self.frame = self.cmd("pause")["frame"]
            if load:
                self.load(load)
        except BaseException:
            self.close()
            raise

    def _tie(self):
        """Windows: the game ends with this script, however the script ends."""
        if os.name != "nt":
            return
        import ctypes
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel.CreateJobObjectW.restype = ctypes.c_void_p
        info = (ctypes.c_byte * 144)()
        struct.pack_into("<I", info, 16, 0x2000)     # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        self._job = ctypes.c_void_p(kernel.CreateJobObjectW(None, None))
        if not (kernel.SetInformationJobObject(self._job, 9, info, 144) and
                kernel.AssignProcessToJobObject(self._job, ctypes.c_void_p(int(self.process._handle)))):
            print("warning: the game may outlive this script")

    # --- connection -------------------------------------------------------------------------
    def _connect(self):
        end = time.monotonic() + 30
        while time.monotonic() < end:
            if self.process.poll() is not None:
                raise Stuck(f"the game closed with code {self.process.returncode}, see game.log")
            try:
                return self.cmd("frame")
            except OSError:
                time.sleep(0.1)
        raise Stuck("no answer from the debug server")

    def cmd(self, command, **fields):
        """One command. The server takes one per connection."""
        with socket.create_connection(("127.0.0.1", self.port)) as s:
            s.settimeout(40)            # set after connecting: a connect with a time limit costs 15 ms on Windows
            s.sendall((json.dumps(dict(id=1, cmd=command, **fields)) + "\n").encode())
            parts = []
            while not (parts and parts[-1].endswith(b"\n")):
                data = s.recv(1 << 20)
                if not data:
                    break
                parts.append(data)
        if not parts:
            raise Stuck(f"{command}: no reply, see game.log")
        reply = json.loads(b"".join(parts))
        if not reply.get("ok"):
            raise Stuck(f"{command}: {reply.get('error') or reply.get('err')}")
        return reply

    def close(self):
        try:
            self.cmd("quit")
            self.process.wait(10)
        except Exception:
            self.process.kill()          # the process this object started, nothing else
            self.process.wait(10)
        self.log.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    # --- time and buttons -------------------------------------------------------------------
    def step(self, frames=1, *buttons):
        mask = 0xFFFF
        for b in buttons:
            mask &= ~BUTTONS[MOVED.get(b, b)]
        if frames <= 2000:
            self.frame = self.cmd("step", frames=frames, buttons=f"0x{mask:04X}", wait=True)["frame"]
            return
        self.cmd("set_input", buttons=f"0x{mask:04X}")
        start = self.cmd("step", frames=frames)["frame"]
        end = time.monotonic() + 20 + frames / 20
        while True:
            self.frame = self.cmd("frame")["frame"]
            if self.frame >= start + frames:
                return
            if time.monotonic() > end:
                raise Stuck(f"frame {self.frame}: the game stopped moving")

    def tap(self, button, hold=4, wait=8):
        self.step(hold, button)
        self.step(wait)

    # --- memory -----------------------------------------------------------------------------
    def read(self, address, size):
        self._known(address)
        return bytes.fromhex(self.cmd("read_ram", addr=f"0x{address:08X}", len=size)["hex"])

    @staticmethod
    def _known(address):
        if address < 0x100000:
            raise Stuck("an address this game's list does not have: see where.py")

    def write(self, address, data):
        self._known(address)
        for i in range(0, len(data), 1024):
            self.cmd("write_bulk", addr=f"0x{address + i:08X}", hex=data[i:i + 1024].hex())

    def u8(self, a): return self.read(a, 1)[0]
    def u16(self, a): return struct.unpack("<H", self.read(a, 2))[0]
    def u32(self, a): return struct.unpack("<I", self.read(a, 4))[0]
    def w8(self, a, v): self.write(a, bytes([v & 255]))
    def w16(self, a, v): self.write(a, struct.pack("<H", v & 0xFFFF))
    def w32(self, a, v): self.write(a, struct.pack("<I", v & 0xFFFFFFFF))

    # --- what is going on -------------------------------------------------------------------
    def state(self):
        lo = us(0x80143B00)
        ram = self.read(lo, 0x5600)      # one read covers everything below

        def at(address, fmt):
            return struct.unpack_from("<" + fmt, ram, address - lo)
        mode, = at(GAME_MODE, "H")
        x, y = at(GAME + 0x34, "ii")
        scenario = at(SCENARIO, "6B")
        message = at(MESSAGE, "4B")
        flags, walk = at(GAME + 0x3C8, "HH")
        request, = at(REQUEST, "B")
        return {"frame": self.frame, "mode": MODES[mode] if mode < len(MODES) else mode, "request": request,
                "area": at(AREA, "H")[0], "x": x >> 16, "y": y >> 16, "facing": at(GAME + 8, "B")[0],
                "party": at(GAME + 0x3C4, "B")[0], "scenario": scenario[0], "scene": list(scenario[1:]),
                "message": list(message), "flags": flags, "walk": walk, "battle": list(at(BATTLE, "5B")),
                "leader": at(GAME + 1, "B")[0],
                # the leader runs mode 1 only while the pad steers them; scenes use mode 2
                "free": mode == 2 and request == 0 and not walk & 1 and not flags & 0x100
                        and not walk & 0x1040 and at(GAME + 1, "B")[0] == 1}

    def characters(self):
        raw = self.read(SAVE + 0x90, 8 * CHARACTER)
        out = []
        for i in range(8):
            c = raw[i * CHARACTER:(i + 1) * CHARACTER]
            hp, ap = struct.unpack_from("<HH", c, 0x14)
            top, tap = struct.unpack_from("<HH", c, 0x1C)
            out.append({"slot": i, "id": c[5], "level": c[6], "joined": c[7] & 1, "hp": hp, "max_hp": top,
                        "ap": ap, "max_ap": tap})
        return out

    def people(self):
        """Everyone and everything on the map that has a body. Slots 30 to 33 are the party."""
        raw = self.read(ACTORS, 34 * ACTOR)
        out = []
        for i in range(34):
            a = raw[i * ACTOR:(i + 1) * ACTOR]
            if a[0] & 1:
                x, y, z = struct.unpack_from("<iii", a, 0x34)
                out.append({"slot": i, "flags": a[0], "mode": a[1], "x": x / 65536, "y": y / 65536, "z": z >> 16,
                            "facing": a[8], "wide": a[0x70], "script": a[0x77],
                            "talk": struct.unpack_from("<H", a, 0x7C)[0], "kind": a[6]})
        return out

    def enemies(self):
        raw = self.read(ENEMIES, 5 * 0x118)
        out = []
        for i in range(5):
            e = raw[i * 0x118:(i + 1) * 0x118]
            if e[0]:
                out.append({"slot": i, "name": e[0x74:0x7C].split(b"\0")[0].decode("latin1"), "id": e[0x7C],
                            "hp": struct.unpack_from("<H", e, 0x94)[0],
                            "max": struct.unpack_from("<H", e, 0xA0)[0]})
        return out

    def exits(self):
        """Doors and map edges of this area: where they are and where they lead."""
        area = self.u16(AREA)
        record = self.u32(AREA_LOADS + 4 * area)
        if not us(0x801F2C00) <= record < 0x80200000:
            return []
        raw = self.read(record, 0x44)
        rows, last = struct.unpack_from("<I", raw, 0x20)[0], raw[0x30]
        if not rows or last == 0xFF:
            return []
        data, out = self.read(rows, 12 * (last + 1)), []
        w, h, codes = self.grid()
        for i in range(last + 1):
            cx, cy, to, x, y, tall, span, kind, _ = struct.unpack_from("<BBHHHBBBB", data, 12 * i)
            cells = [(cx, cy + n) if tall else (cx + n, cy) for n in range(span)]
            if to == 0xFFFF:                    # leads somewhere else as the story goes on: the first row whose bit is set, else the last
                lists, counts = struct.unpack_from("<II", raw, 0x24)
                story, count = self.flags(), self.read(counts + x, 1)[0]
                choices = self.read(self.u32(lists + 4 * x), 10 * (count + 1))
                for n in range(count + 1):
                    to, x, y, row, bit, kind = struct.unpack_from("<HHHBBB", choices, 10 * n)
                    if n < count and story[8 * row + bit // 8] >> (bit % 8) & 1:
                        break
            # the map marks the cells a door is entered from; above one there may be a ledge
            sides = [(a + dx, b + dy) for a, b in cells for dx, dy in (((1, 0), (-1, 0)) if tall else ((0, 1), (0, -1)))]
            marked = [(a, b) for a, b in sides if 0 <= a < w and 0 <= b < h and codes[b * w + a] & 0xF0 == 0xC0]
            if marked and codes[cy * w + cx] == 0xA3:       # a hole with a ladder: over its rim, from one step further
                marked += [(2 * a - c, 2 * b - d) for c, d in cells for a, b in marked if abs(a - c) + abs(b - d) == 1]
            out.append({"cells": cells, "to": to, "x": x >> 8, "y": y >> 8, "tall": bool(tall), "kind": kind,
                        "from": marked or sides + cells, "marked": bool(marked)})
        return out

    def flags(self):
        """Every story bit kept in a save: what changes tells whether a step of the story worked."""
        return self.read(SAVE + 0x5B0, 0xC8)

    def grid(self):
        width, height = self.read(us(0x80104000), 2)
        codes = self.u32(MAP)
        raw = self.read(codes, width * height)
        return width, height, raw

    def draw_grid(self, radius=20):
        w, h, raw = self.grid()
        s = self.state()
        who = {(p["x"], p["y"]) for p in self.people()}
        mark = {0x00: ".", 0x60: ".", 0xC0: "+", 0xA0: "E", 0x10: "#", 0x20: "%", 0x30: "c", 0x40: "#",
                0x50: "?", 0x70: "v", 0x80: "!", 0xB0: "H", 0xF0: "t"}
        lines = []
        for y in range(max(0, s["y"] - radius), min(h, s["y"] + radius)):
            lines.append(f"{y:3} " + "".join(
                "@" if (x, y) == (s["x"], s["y"]) else "P" if (x, y) in who else
                mark.get(raw[y * w + x] & 0xF0, "x")
                for x in range(max(0, s["x"] - 2 * radius), min(w, s["x"] + 2 * radius))))
        return "\n".join(lines)

    # --- pictures and states ----------------------------------------------------------------
    def shot(self, name):
        path = self.work / "shots" / f"{name}.png"
        self.cmd("screenshot_hires", path=path.as_posix())
        return path

    def _slot(self, op):
        before = self.cmd("savestate_status")["generation"]
        self.cmd("savestate", op=op, slot=0)
        for _ in range(120):
            self.step(1)
            now = self.cmd("savestate_status")
            if now["generation"] != before:
                if not now["last_ok"]:
                    raise Stuck(f"state {op} was refused")
                return
        raise Stuck(f"state {op} never happened")

    def _slot_file(self):
        found = sorted(self.work.rglob("*.pst"), key=lambda p: p.stat().st_mtime)
        found = [p for p in found if p.parent != self.work / "states"]
        if not found:
            raise Stuck("no state file")
        return found[-1]

    def save(self, name):
        self._slot("save")
        (self.work / "states").mkdir(exist_ok=True)
        shutil.copy2(self._slot_file(), self.work / "states" / f"{name}.pst")

    def load(self, name):
        if not any(p.parent != self.work / "states" for p in self.work.rglob("*.pst")):
            self._slot("save")          # makes the slot file, so its place is known
        shutil.copy2(self.work / "states" / f"{name}.pst", self._slot_file())
        self._slot("load")

    # --- waiting ----------------------------------------------------------------------------
    def until(self, test, frames=3600, press=None, every=12):
        end = self.frame + frames
        while self.frame < end:
            if test():
                return True
            if press:
                self.tap(press, 3, every - 3)
            else:
                self.step(every)
        return bool(test())

    def new_game(self):
        """From power-on to the first moment the player can act."""
        self.step(max(1, 2700 - self.frame))
        self.tap("START", 6, 600)
        for _ in range(4):               # the name screen: START accepts the name
            self.tap("START", 6, 54)
            self.tap("CROSS", 6, 54)
            self.tap("CROSS", 6, 170)
        return self.play_on(12000)

    def load_game(self, file=1):
        """From power-on: LOAD GAME, card 1, the given file."""
        self.step(max(1, 2700 - self.frame))
        self.tap("START", 6, 540)
        self.tap("CROSS", 4, 300)        # with a save on the card LOAD GAME is already lit
        self.tap("CROSS", 4, 300)
        for _ in range(file - 1):
            self.tap("DOWN", 4, 20)
        self.tap("CROSS", 4, 60)
        self.tap("CROSS", 4, 60)
        return self.until(lambda: self.state()["free"], 3600)

    def save_game(self, file=1):
        """On the save screen (a diary or an inn opens it): card 1, the given file, yes."""
        if not self.until(lambda: self.u16(GAME_MODE) == 7, 60):
            return False
        self.step(400)
        card = self.work / "cards" / "card1.mcd"
        empty = not card.exists() or {"": b"BASLUS-00422", "japan": b"BISLPS-00990", "france": b"BESLES-01319", "germany": b"BESLES-01320", "britain": b"BESLES-01304"}[REGION] not in card.read_bytes()[:8192]
        self.tap("CROSS", 4, 500)            # memory card 1
        if empty:
            self.tap("CROSS", 4, 90)         # "No save file found"
        for _ in range(file - 1):
            self.tap("DOWN", 4, 20)
        self.tap("CROSS", 4, 90)
        self.tap("LEFT", 4, 20)              # the hand starts on No
        self.tap("CROSS", 4, 60)
        for _ in range(12):
            self.step(120)
            if self.u16(GAME_MODE) != 7:
                return self.play_on(1200)
            self.tap("CROSS", 4, 4)
        return False

    def play_on(self, frames=6000):
        """Press through dialogue, scenes and battles until the player can walk again."""
        end = self.frame + frames
        calm = turn = 0
        asked = []                           # the questions so far and the answers given
        while self.frame < end:
            s = self.state()
            if s["free"]:
                calm += 1
                if calm >= 4:
                    return True
                self.step(4)
                continue
            calm = 0
            if minigames.afloat(self):       # at the wheel: that is control too
                return True
            if minigames.play(self):
                continue
            if s["mode"] == "battle":
                self.fight()
                if self.cheat and not self.lose:
                    self.heal()              # those who fell come back with 1 HP
            elif s["mode"] == "field":       # a scene is playing; a few want the pad shaken (the cage on the train)
                turn = (turn + 1) % 4
                self.step(3, "CROSS", ("UP", "RIGHT", "DOWN", "LEFT")[turn])
                self.step(7)
            elif s["mode"] in ("shop", "menu"):
                self.tap("TRIANGLE", 3, 12)  # nothing to buy or save here: back out
            else:
                if s["message"][0] in (4, 5) and s["message"][1] == 2:
                    self.reply(asked)
                else:
                    self.tap("CROSS", 3, 7)
        return False

    def reply(self, asked):
        """Answer the question on screen: the answers of the story guide, one after another, or the first one; when
        the same question keeps coming back, the others in turn."""
        entry, last = self.u32(MESSAGE + 0x0C), self.u8(MESSAGE + 0x26)
        before = sum(q == entry for q, _ in asked)
        want = self.answers[len(asked)] if len(asked) < len(self.answers) else self.answers[-1] if self.answers else 0
        if before > 2 and len(asked) >= len(self.answers):
            want = before % (last + 1)
        for _ in range(12):
            if self.u8(MESSAGE + 0x27) == min(want, last):
                break
            self.tap("DOWN", 2, 3)
        asked.append((entry, want))
        self.tap("CROSS", 3, 12)

    # --- battle -----------------------------------------------------------------------------
    climbed = False
    answers = ()        # which answers to give to questions, 0 being the first choice
    lose = False        # a fight the story wants lost
    cheat = False       # weak enemies and a full party: for getting through the story, not for testing fights

    def weaken(self):
        """Leave ordinary enemies one hit from defeat. Those the story decides about (65535 HP) are left alone."""
        rows = self.enemies()
        for e in rows:
            if e["name"] == "Beyd" and len(rows) > 1:   # on our side against Zig
                self.w16(ENEMIES + e["slot"] * 0x118 + 0x94, e["max"])
            elif 1 < e["hp"] <= e["max"] < 60000:
                self.w16(ENEMIES + e["slot"] * 0x118 + 0x94, 1)
        self.heal()

    def heal(self):
        """Everyone full, in the save block and in the battle's own copies."""
        rows = [SAVE + 0x90 + i * CHARACTER for i in range(8)]
        rows += [GAME + i * MEMBER + 0x74 for i in range(self.u8(GAME + 0x3C4))]
        fighting = self.u16(GAME_MODE) == 5
        for at in rows:
            hp, ap, top, tap = struct.unpack("<HH4xHH", self.read(at + 0x14, 12))
            if fighting and at >= GAME and top:          # it skipped the small fights, so the big ones hit too hard
                top = 999
            if top and (hp, ap) != (top, tap):
                self.write(at + 0x14, struct.pack("<HH", top, tap))
            if top and self.u16(GAME_MODE) == 2 and self.u16(at + 0x0C):
                self.w16(at + 0x0C, 0)       # cured too: with somebody ill nobody can run

    def fight(self, frames=30000):
        """Everyone attacks until the battle is over."""
        end = self.frame + frames
        turn = 0
        while self.frame < end:
            s = self.state()
            if s["mode"] != "battle":
                return True
            if self.lose and turn % 20 == 0:
                for i in range(self.u8(GAME + 0x3C4)):
                    if self.u16(GAME + i * MEMBER + 0x74 + 0x14) > 1:
                        self.w16(GAME + i * MEMBER + 0x74 + 0x14, 1)
            elif self.cheat and turn % 8 == 0:
                self.weaken() if turn < 1200 else None      # a fight that will not end may be one to lose
            turn += 1
            if s["area"] == 92 and len(self.enemies()) > 1:   # Beyd's duel: guard, helping openly loses it
                self.step(3, "RIGHT")
                self.step(3, "RIGHT", "CROSS")
                self.step(4)
            elif turn % 90 == 0:
                self.tap("TRIANGLE", 3, 40)     # out of a list with nothing to choose; wait, or the next press opens it again
            else:
                self.tap("CROSS", 3, 7)
        raise Stuck(f"battle not over after {frames} frames: {self.enemies()}")

    # --- walking ----------------------------------------------------------------------------
    def spot(self):
        x, y = struct.unpack("<ii", self.read(GAME + 0x34, 8))
        return x / 65536, y / 65536

    def ground(self):
        """The walking rules of this area as the game has them: ground codes, corner heights and the
        rectangles that put the party on the upper or the lower floor (bridges, walkways)."""
        head = self.read(us(0x80104000), 0x30)
        w, h = head[0], head[1]
        heights = struct.unpack_from("<H", head, 0x2A)[0] * 4
        floors = {}
        # Two lists hold them; the second counts its kinds from 3.
        for rules, kind in ((struct.unpack_from("<H", head, at)[0] * 4, k) for at, k in ((0x20, LAYER_RECTS), (0x22, LAYER_RECTS - 3))):
            for _ in range(400 if rules else 0):
                word = self.u32(us(0x80104000) + rules)
                count = word >> 16 & 0xFF
                if not word or not count:
                    break
                if word >> 24 & 0x3F == kind:
                    for (rect,) in struct.iter_unpack("<I", self.read(us(0x80104004) + rules, 4 * (count - 1))):
                        x, y, rw, rh = rect >> 24, rect >> 16 & 0xFF, rect >> 9 & 0x7F, rect >> 2 & 0x7F
                        floors.update({(cx, cy): rect & 1 for cx in range(x, x + rw) for cy in range(y, y + rh)})
                rules += 4 * count
        g = Ground()
        g.w, g.h, g.floors, g.world = w, h, floors, self.u8(AREA + 2) & 1
        g.codes = self.read(self.u32(MAP), w * h)
        g.corners = struct.unpack(f"<{4 * w * h}b", self.read(us(0x80104030), 4 * w * h))
        g.lift = struct.unpack(f"<{w * h}b", self.read(us(0x80104000) + heights, w * h))
        g.shut, g.wide = self.shut(), self.leader() == 2
        g.live = self.u16(AREA) == 140
        g.belts = minigames.belts(self)
        doors = [c for e in self.exits() for c in e["cells"]] if g.world else ()
        g.bare = {(i % w, i // w) for i, code in enumerate(g.codes) if g.world and code & 0xF0 == 0xA0 and
                  all(abs(i % w - x) + abs(i // w - y) > 2 for x, y in doors)}      # marked as a place, but there is none
        for p in self.people():          # with the half cells they cover
            if p["slot"] < 30 and not p["flags"] & 0x40:
                for dx in (0, 0.99) if p["x"] % 1 else (0,):
                    for dy in (0, 0.99) if p["y"] % 1 else (0,):
                        g.shut.add((int(p["x"] + dx), int(p["y"] + dy)))
        x, y = self.spot()
        g.start = int(x), int(y), self.u8(GAME + 0x12C) & 1
        return g

    def shut(self):
        """Cells of this map not to walk on: those that turned out to be blocked, and known traps."""
        area = self.u16(AREA)
        return self.walls.get(area, set()) | minigames.TRAPS.get(area, set())

    def path(self, goals, avoid=()):
        g, goals = self.ground(), set(goals)
        goals = (goals - set(avoid) - self.shut()) or goals
        came, queue = {g.start: None}, deque([g.start])
        g.shut = (g.shut | set(avoid)) - goals
        if g.wide:
            goals |= {n for x, y in goals for n in ((x - 1, y), (x, y - 1), (x - 1, y - 1)) if g.room(n, g.start[2])}
        while queue:
            at = queue.popleft()
            if at[:2] in goals:
                way = []
                while at != g.start:
                    way.append(at[:2])
                    at = came[at]
                return way[::-1]
            for n in g.steps(at, goals):
                if n not in came:
                    came[n] = at
                    queue.append(n)
        return None

    def reach(self):
        """Every cell the leader can walk to from here."""
        g = self.ground()
        seen, queue = {g.start}, deque([g.start])
        while queue:
            for n in g.steps(queue.popleft()):
                if n not in seen:
                    seen.add(n)
                    queue.append(n)
        return {n[:2] for n in seen}

    def drive(self, tx, ty):
        """Run in a straight line to a cell. Returns True there, False when blocked, None when a scene starts."""
        blocked, limit = 0, self.frame + 1200
        run = [] if self.leader() in (3, 6) and minigames.rocks(self) else ["CIRCLE"]    # those two kick rocks when they run
        if self.leader() == 2:               # Garr stands across two by two cells
            tx, ty = tx + 0.5, ty + 0.5
        while self.frame < limit:
            if self.peace:
                self.w16(ENCOUNTER_STEPS, 0)
            x, y = self.spot()
            dx, dy = tx - x, ty - y
            if abs(dx) < 0.3 and abs(dy) < 0.3:
                self.step(5)             # the last half step still has to finish
                x, y = self.spot()
                if abs(tx - x) < 0.3 and abs(ty - y) < 0.3:
                    return True
                dx, dy = tx - x, ty - y
            if abs(dx) >= abs(dy):
                way, far = ((dx > 0) - (dx < 0), 0), abs(dx)
            else:
                way, far = (0, (dy > 0) - (dy < 0)), abs(dy)
            if far > 1.6:
                self.step(int((far - 1) * 9), *run, *WAYS[way])
            else:
                self.step(4, *WAYS[way])
            if not self.state()["free"]:
                if self.ride():
                    self.climbed = True      # a belt took the party along: plan the rest of the way anew
                    return False
                return None
            now = self.spot()
            if abs(now[0] - x) + abs(now[1] - y) < 0.05:
                blocked += 1
                if blocked == 3 and self.ladder(way):
                    return False             # up or down it now: plan the rest of the way anew
                if blocked > 4:
                    return False
            else:
                blocked = 0
        return False

    def ride(self):
        """Wait while a belt carries the party. True when it did."""
        belts, on = minigames.belts(self), False
        for _ in range(120):
            s = self.state()
            if s["free"] or (s["x"], s["y"]) not in belts and not s["walk"] & 7:
                break
            on = True
            self.step(10)
        return on

    def ladder(self, way):
        """A ladder two cells wide is only climbed from its middle. True when that moved the party."""
        g, (x, y) = self.ground(), self.spot()
        if g.code(int(x), int(y)) != 0x70 or g.code(int(x) + way[0], int(y) + way[1]) != 0x70:
            return False
        self.between(way)
        for _ in range(40):
            self.step(8, *WAYS[way])
            a, b = self.spot()
            if self.state()["free"] and abs(a - x) + abs(b - y) > 0.9:
                break
        self.climbed = abs(a - x) + abs(b - y) > 0.9
        return self.climbed

    def go(self, *goals, tries=12):
        """Walk to any of these cells. True there, False with no way, None when something else began."""
        if not minigames.guarded(self):
            return self.walk(goals, tries)
        self.walls.setdefault(self.u16(AREA), set()).update(minigames.POSTS)
        was = minigames.blind(self, True)
        got = self.walk(goals, tries)
        if not was and minigames.guarded(self):
            minigames.blind(self, False)
        return got

    def walk(self, goals, tries):
        avoid = set()
        for _ in range(tries):
            way = self.path(goals, avoid)
            if way is None:
                if not avoid:
                    return False
                avoid = set()
                self.step(30)
                continue
            corners = [c for i, c in enumerate(way) if i + 1 == len(way) or i == 0 or
                       (way[i + 1][0] - c[0], way[i + 1][1] - c[1]) != (c[0] - way[i - 1][0], c[1] - way[i - 1][1])]
            self.ride()
            x, y = self.spot()
            half = 0.5 if self.leader() == 2 else 0
            if (x % 1 != half or y % 1 != half) and way:         # standing between two cells: line up first, or corners catch
                if self.drive(int(x), int(y)) is None:
                    return None
            for c in corners:
                got = self.drive(*c)
                if got is None:
                    return None
                if not got:
                    if self.climbed:
                        self.climbed = False
                        break
                    x, y = self.spot()
                    nxt = next((n for n in way if abs(n[0] - x) + abs(n[1] - y) >= 0.9), c)
                    avoid.add(nxt)
                    # furniture is not in the ground codes: remember it, unless it was somebody walking by
                    if not any(p["slot"] < 30 and not p["flags"] & 0x40 and
                               abs(p["x"] - nxt[0]) + abs(p["y"] - nxt[1]) < 2.5 for p in self.people()):
                        key = self.u16(AREA), nxt
                        self.bumps[key] = self.bumps.get(key, 0) + 1
                        if self.bumps[key] > 1:
                            self.walls.setdefault(key[0], set()).add(nxt)
                    break
            else:
                return True
        return False

    def push(self, way, frames=60):
        """Hold one direction until something happens."""
        area = self.u16(AREA)
        for _ in range(frames // 6):
            self.step(6, *WAYS[way])
            s = self.state()
            if s["area"] != area or not s["free"]:
                return True
        return False

    def settle(self, frames=1200):
        """Wait for an area change to finish, without pressing anything."""
        end = self.frame + frames
        calm = 0
        while self.frame < end:
            s = self.state()
            if s["free"]:
                calm += 1
                if calm > 3:
                    return True
            elif s["mode"] in ("message", "battle"):
                return False
            else:
                calm = 0
            self.step(6)
        return False

    def leave(self, which):
        """Go through an exit: one row of exits(), or the number of the area it leads to."""
        rows = self.exits()
        rows = [r for r in rows if r["to"] == which] if isinstance(which, int) else [which]
        area, near = self.u16(AREA), {}
        world = self.u8(AREA + 2) & 1
        if world:                            # the place itself lies next to its edge
            g = self.ground()
            for c in {c for r in rows for c in r["cells"]}:
                near.update({c: d for d in WAYS if g.code(c[0] + d[0], c[1] + d[1]) & 0xF0 == 0xA0})
        for r in rows if not near else ():
            # a row of cells from top to bottom is crossed sideways, one from left to right up or down
            for c in r["cells"]:
                for d in (((1, 0), (-1, 0)) if r["tall"] else ((0, 1), (0, -1))):
                    near.setdefault((c[0] - d[0], c[1] - d[1]), d)
            g = self.ground()                # some rows are a cell longer than the stairs or the door itself
            real = {k: d for k, d in near.items() if g.code(k[0] + d[0], k[1] + d[1]) & 0xF0 == 0xA0}
            near = real or near
            for r in rows:
                for a, b in r["from"] if r["marked"] else ():
                    for c, d in r["cells"]:
                        if (a - c == 0) != (b - d == 0) and abs(a - c) + abs(b - d) == 2:
                            near.setdefault((a, b), ((c - a) // 2, (d - b) // 2))
            marked = {c for r in rows if r["marked"] for c in r["from"]}
            near = {k: d for k, d in near.items() if k in marked} or near
        cells = {c for r in rows for c in r["cells"]} if not world else set()
        reach = self.reach()
        spots = [c for c in near if c in reach and c not in cells]
        # some, like stairs with a rail, work from one side only: try each
        for _ in range(2):
            sides = {near[c] for c in spots}
            got = self.go(*(spots or cells))
            x, y = self.spot()
            way = near.get((int(x), int(y)), (0, 1))
            if got and self.leader() == 2 and self.over(rows, way):
                self.push(way)
            elif got and self.leader() == 2 and not world and spots:      # both halves of Garr have to go through
                doors = [(c, d) for c in spots for d in (near[c],) if (c[0] + abs(d[1]), c[1] + abs(d[0])) in spots
                         ] or [(c, near[c]) for c in spots]
                c, way = min(doors, key=lambda e: abs(e[0][0] - x) + abs(e[0][1] - y))
                self.drive(c[0] - (way[0] > 0), c[1] - (way[1] > 0))
                x, y = self.spot()
                self.push(way)
            elif got:
                if self.u8(AREA + 2) & 1:    # on the world map: step in, wait for the name, press CROSS
                    self.step(20, *WAYS[way])
                    self.step(40)
                    if self.state()["free"]:
                        self.tap("CROSS", 4, 20)
                else:
                    if not self.over(rows, way):
                        self.between(way)
                    self.push(way)
            through = self.state()["request"] == 5 or self.u16(AREA) != area
            self.settle()
            now = self.spot()
            if through or self.u16(AREA) != area or abs(now[0] - x) + abs(now[1] - y) > 6:
                return True
            spots = [c for c in spots if near[c] != way]
            if not got or not spots or len(sides) < 2:
                break
        return False

    def over(self, rows, way):
        """A hole with a ladder behind a rim is entered from exactly its middle. True when this is one."""
        x, y = self.spot()
        if self.ground().code(int(x) + 2 * way[0], int(y) + 2 * way[1]) != 0xA3:
            return False
        side = 1 if way[1] else 0
        first = min(c[1 - side] for r in rows for c in r["cells"])
        for i in range(30):
            off = first + 0.5 - self.spot()[1 - side]
            if abs(off) < 0.1:
                break
            d = (off > 0) - (off < 0)
            self.step(2 + i // 4, *WAYS[(d, 0) if side else (0, d)])
            self.step(8)
        return True

    def between(self, way):
        """Stairs two cells wide are only taken from the middle: move half a cell to stand there."""
        g, (x, y) = self.ground(), self.spot()
        along = (0, 1) if way[0] else (1, 0)
        cells = [(int(x) + way[0] + along[0] * n, int(y) + way[1] + along[1] * n) for n in (0, 1, -1)]
        if g.code(*cells[0]) not in (0x70, 0xA0, 0xA3):
            return
        code = g.code(*cells[0])
        to = next((n for n, c in ((1, cells[1]), (-1, cells[2])) if g.code(*c) == code or code + g.code(*c) == 0x141), 0)
        for i in range(20):
            x2, y2 = self.spot()
            if to == 0 or (x2 % 1 if along[0] else y2 % 1) == 0.5:
                break
            if i % 4 == 3:                   # not from here: lean against the stairs, or come from the other cell
                aside = along[0] * to, along[1] * to
                self.step(40, *set(WAYS[way]) & set(WAYS[aside]))
                if not self.state()["free"] or self.spot() != (x2, y2):
                    continue
                self.go((round(x2) + aside[0], round(y2) + aside[1]))
                to = -to
            self.step(2 + i // 4, *WAYS[along[0] * to, along[1] * to])
            self.step(12)

    def leader(self):
        """The character number of who walks in front."""
        return self.u8(GAME + LEADER_ID)

    def switch(self):
        """Put the next one of the party in front: some things only work for one of them, like locks for Rei."""
        was, button = self.leader(), self.u16(us(0x80145AB4) + 8)
        for _ in range(4):
            self.tap(PAD_ORDER[button.bit_length() - 1], 4, 60)
            self.settle()
            if self.leader() != was:
                return True
        return False

    def lead(self, who, tries=24):
        """Put this one in front. All three change places only with room around them, and Garr needs a lot of it."""
        cells, (x, y) = self.reach(), self.spot()
        doors = {tuple(c) for e in self.exits() for c in e["cells"]}
        wide = [c for c in cells if all((c[0] + i, c[1] + j) in cells - doors for i in range(-3, 4) for j in range(-3, 4))]
        near = sorted(wide or cells - doors, key=lambda c: abs(c[0] - x) + abs(c[1] - y))
        for n in range(tries):
            if self.leader() == who:
                return True
            if who not in self.read(us(0x80144F5A), 3):
                return False
            if n % 4 == 0 and near:
                self.go(near[n * 5 % len(near)])
            if n:
                self.step(10, *list(WAYS.values())[n % len(WAYS)])
            self.step(60)
            self.switch()
            if not self.state()["free"]:
                self.play_on()
        return self.leader() == who

    def talk(self, who):
        """Walk to someone on the map, face them and talk. `who` is a slot number from people()."""
        done = set()
        for _ in range(8):
            p = next((p for p in self.people() if p["slot"] == who), None)
            if not p:
                return False
            around = {}
            for d in WAYS:
                for far in (1, 2):
                    c = round(p["x"]) - d[0] * far, round(p["y"]) - d[1] * far
                    if (c, d) not in done:
                        around.setdefault(c, d)
            got = self.go(*around)
            if got is None:
                return True
            if not got:                      # somebody is in the way there: try another side
                x, y = self.spot()
                worst = min(around, key=lambda c: abs(c[0] - x) + abs(c[1] - y), default=None)
                if worst is None:
                    return False
                done.add((worst, around[worst]))
                continue
            p = next((q for q in self.people() if q["slot"] == who), p)
            x, y = self.spot()
            here = round(x), round(y)
            dx, dy = p["x"] - x, p["y"] - y
            way = around.get(here) or (((dx > 0) - (dx < 0), 0) if abs(dx) >= abs(dy) else (0, (dy > 0) - (dy < 0)))
            done.add((here, way))
            done |= {(c, d) for c, d in around.items() if abs(c[0] - x) + abs(c[1] - y) < 0.6}
            for _ in range(8):               # right up to them
                was = self.spot()
                self.step(4, *WAYS[way])
                if self.spot() == was or not self.state()["free"]:
                    break
            self.step(4)
            self.tap("CROSS", 3, 20)
            if not self.state()["free"]:
                return True
        return False

    # --- test tools: jump anywhere, change anything -------------------------------------------
    def warp(self, area, x, y, facing=5):
        """Go to a map by its number or name, by the game's own area change."""
        area = NAMES["areas"].get(area, area)
        self.write(AREA + 0x10, struct.pack("<HHII", area, 0, int(x * 65536), int(y * 65536)))
        self.w8(AREA + 0x1C, facing)
        maps = struct.unpack("<11H", self.read(us(0x801C8384), 22))
        self.w8(AREA + 0x1D, 11 if area in maps else 1)
        self.w8(REQUEST, 5)
        ok = self.until(lambda: self.u16(AREA) == area and self.u16(GAME_MODE) != 1 and self.u8(REQUEST) != 5, 1800)
        self.step(30)
        self.w16(GAME + 0x3CA, self.u16(GAME + 0x3CA) & ~0x17)     # nobody has to walk in from a door
        return ok

    def battle(self, which):
        """Start one of the game's set battles where the party stands, by number or name. Its enemies come
        from the area's own files, so go to the right area first."""
        n = NAMES["battles"].get(which, which)
        x, y = self.u32(GAME + 0x34), self.u32(GAME + 0x38)
        self.write(us(0x80143F24), struct.pack("<2I", x, y))
        for i, (dx, dy) in enumerate(((0, 0), (1, 0), (0, 1))):
            self.write(us(0x80143F2C) + 8 * i, struct.pack("<2I", x + (dx << 16), y + (dy << 16)))
        self.w8(us(0x801462EC), self.u8(us(0x801CD78C) + 4 * n + 1))
        self.w8(us(0x801462EA), n)
        self.write(GAME + 1, bytes([5, 0, 0, 0]))
        self.w16(GAME + 0x3CA, self.u16(GAME + 0x3CA) | 0x1000)
        self.w8(us(0x80146325), self.u8(us(0x801CD78C) + 4 * n))
        return self.until(lambda: self.u16(GAME_MODE) == 5, 1200)

    def random_battle(self, tries=400):
        """Walk to and fro until a random fight starts here; False where there are none."""
        for i in range(tries):
            if self.u16(GAME_MODE) == 5:
                return True
            if not self.u16(GAME + 0x128) and i > 5:
                return False
            self.w16(us(0x80143F22), 0x7000)             # steps walked since the last one
            self.step(20, "CIRCLE", ("LEFT", "RIGHT")[i // 3 % 2])
        return False

    def party(self, *who):
        """Choose who is in the party (names or numbers). Only the trios the game has pictures for: with adult Ryu
        any three, with young Ryu Nina + Rei... as in the story."""
        ids = [NAMES["characters"].get(w, w) for w in who]
        chars = {c["id"]: c for c in self.characters()}
        for n in ids:
            if n not in chars:
                raise Stuck(f"character {n} is not in this save: {sorted(chars)}")
            at = SAVE + 0x90 + chars[n]["slot"] * CHARACTER + 7
            self.w8(at, self.u8(at) | 1)
        trios = self.read(us(0x80181B34), 57)
        if not any(set(ids) <= set(trios[i:i + 3]) for i in range(0, 57, 3)):
            raise Stuck(f"the disc has no pictures for {who} together")
        row = bytes(ids + [0xFF] * (3 - len(ids)))
        self.write(SAVE + 0x682, row + row)
        # opening and closing the main menu makes the game load the new pictures
        self.tap("SQUARE", 4, 150)
        self.w8(us(0x80148661), 1)
        self.tap("TRIANGLE", 4, 60)
        self.until(lambda: self.u16(GAME_MODE) == 2, 900)

    def item(self, number, count=1, kind=0):
        """Put items in the bag. Kinds: 0 item, 1 weapon, 2 armour, 3 accessory."""
        ids = self.read(SAVE + 0x774 + 0x80 * kind, 0x80)
        slot = ids.index(number) if number in ids else ids.index(0)
        self.w8(SAVE + 0x774 + 0x80 * kind + slot, number)
        self.w8(SAVE + 0x974 + 0x80 * kind + slot, count)

    def zenny(self, amount):
        self.w32(SAVE + 0x678, amount)

    def story(self, row, bit, on=True):
        """Set or clear one story flag."""
        at = SAVE + 0x5B0 + 8 * row + bit // 8
        old = self.u8(at)
        self.w8(at, old | 1 << bit % 8 if on else old & ~(1 << bit % 8))

    def no_battles(self):
        """No random fights until the next map."""
        self.w16(GAME + 0x128, 0)

    def mark(self, name):
        """Keep a spot: a state to come back to, a picture, and where it was."""
        self.shot(name)
        self.save(name)
        (self.work / "states" / f"{name}.json").write_text(json.dumps(self.state()))
