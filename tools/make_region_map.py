#!/usr/bin/env python3
"""Write what the game of another country needs, here called japan: aot/overlays_japan.json (its code files),
src/japan_where.inc and src/japan_code.inc (its addresses, for src/bof3_where.h), game_japan.toml and title_japan.toml.

    python tools/make_region_map.py japan --decomp path/to/bof3-decomp --usa "Breath of Fire III (USA).cue" --disc "Breath of Fire III (Japan).cue"

Both discs hold the same program, translated from the same source: the same files, the same pieces, nearly the same
instructions. Each piece of the American one is laid over its twin, instruction by instruction, with the
addresses inside them left out. What lies where in the one then says where it lies in the other. An address that this
does not settle stops the tool. The output holds names, addresses, sizes and hashes, and single instructions our code
looks for; nothing else of the game. Needs PyYAML.
"""
import argparse
import bisect
import collections
import difflib
import hashlib
from pathlib import Path
import re
import struct
import sys
import tomllib
import zlib

from make_code_map import ROOT, SECTOR, collect, emi_slots, merge_copies, sha, write_map

USA_LOAD = 0x80096800
USA_TEXT, USA_TEXT_END, THERE_TEXT = 0x8014AA0C, 0x8017F42C, 0x8014AA0C         # the code of the boot program
# Two programs of the game can lie at the same address, at different times. Which one our source means, where the start
# of a function does not tell already.
MEANT = {**dict.fromkeys((0x801CEECC, 0x801CFBD8, 0x801D4ADC), "logo"), 0x801D4088: "ETC/SISYOU.EMI", 0x801DA028: "ETC/SHISU.EMI", 0x801F58C0: "AREA075.EMI",
         **dict.fromkeys((0x801F4DFC, 0x801F4E00, 0x801F4E04, 0x801F4E08, 0x801F38E4), "AREA068.EMI"), 0x801F2E04: "AREA091.EMI", 0x801F2D80: "AREA170.EMI", 0x801F6138: "AREA189.EMI", **dict.fromkeys((0x801EEC90, 0x801EF508), "MAGIC065.EMI"), **dict.fromkeys((0x801EEC28, 0x801F0A98), "MAGIC003.EMI"), **dict.fromkeys((0x801EECDC, 0x801EF078), "MAGIC216.EMI"), 0x801D1E8C: "BATTLE/BATTLE.EMI",
         **dict.fromkeys((0x801E206C, 0x801E2408, 0x801EB4D8, 0x801EB4DC, 0x801EB4E8, 0x801EB4F0, 0x801EB550, 0x801EB5B0, 0x801EB630), "BATTLE/BATTLE.EMI")}
# What the code does not tell, by hand.
# japan: the tables of things to carry. A name takes 8 bytes there and not 12, so each record is 4 shorter. 92 items of 14 and
# 16 key items of 12 end where the first weapon is, 83 weapons of 20 where the first armor is, 68 of 18 where the first accessory
# is. The last one is a name: the 57th item, where the fish begin.
KNOWN = {"japan": {0x801C8964: 0x801C995C, 0x801C90DC: 0x801C9F24, 0x801C98A4: 0x801CA5A0, 0x801C9E7C: 0x801CAA68, 0x801C8D54: 0x801C9C6C},
         "france": {}, "germany": {}, "britain": {}}
# The disc as the preservation lists have it: the first track alone.
REGIONS = {"japan": {"id": "SLPS-00990", "exe": "SLPS_009.90", "say": "Japanese", "disc": "Breath of Fire III (Japan)", "track": 442768704},
           "france": {"id": "SLES-01319", "exe": "SLES_013.19", "say": "French", "disc": "Breath of Fire III (France)", "track": 442716960},
           "germany": {"id": "SLES-01320", "exe": "SLES_013.20", "say": "German", "disc": "Breath of Fire III (Germany)", "track": 442862784},
           "britain": {"id": "SLES-01304", "exe": "SLES_013.04", "say": "British", "disc": "Breath of Fire III (Europe)", "track": 442806336,
                       # The copy redump.org lists, disc 2325: just as long, with one faulty sector. Ours has none.
                       "also": {"md5": "382a17c57b6c9c2fab40893628528861", "sha1": "9ce923228ddb90fbc16310a7f1a49c5e4f2dc6ec", "crc32": "53a45e38"}}}
LOGO_LOAD = 0x801CE000


class Disc:
    """The files of a disc image, by path."""

    def __init__(self, cue, track=0):
        self.length = track                         # of the first track, where one file holds them all
        self.track = open(cue.parent / re.search(r'FILE "([^"]+)"', cue.read_text())[1], "rb")
        top = self.sector(16)[156:190]
        self.files = {}
        self.walk(*struct.unpack_from("<I4xI", top, 2), "")

    def sector(self, n):
        self.track.seek(n * 2352 + 24)
        return self.track.read(SECTOR)

    def read_at(self, lba, size):
        self.track.seek(lba * 2352)
        raw = self.track.read((size + SECTOR - 1) // SECTOR * 2352)
        return b"".join(raw[i + 24:i + 24 + SECTOR] for i in range(0, len(raw), 2352))[:size]

    def walk(self, lba, size, before):
        data, i = self.read_at(lba, size), 0
        while i < len(data):
            n = data[i]
            if not n:
                i = (i // SECTOR + 1) * SECTOR
                continue
            name = data[i + 33:i + 33 + data[i + 32]]
            where = struct.unpack_from("<I4xI", data, i + 2)
            if name not in (b"\0", b"\1"):
                name = before + name.decode("latin1").split(";")[0]
                if data[i + 25] & 2:
                    self.walk(*where, name + "/")
                else:
                    self.files[name] = where
            i += n

    def read(self, name):
        return self.read_at(*self.files[name])

    def size(self):
        return self.length or self.track.seek(0, 2)

    def sums(self):
        found, crc = {k: hashlib.new(k) for k in ("md5", "sha1", "sha256")}, 0
        left = self.size()
        self.track.seek(0)
        while part := self.track.read(min(left, 1 << 22)):
            left -= len(part)
            crc = zlib.crc32(part, crc)
            for h in found.values():
                h.update(part)
        return {k: h.hexdigest() for k, h in found.items()} | {"crc32": f"{crc:08x}"}


def words(data):
    return list(struct.unpack(f"<{len(data) // 4}I", data[:len(data) // 4 * 4]))


def shape(w):
    """An instruction without the address in it. Offsets from the stack stay."""
    op, base = w >> 26, w >> 21 & 31
    if op in (2, 3):
        return op << 26
    if op == 15 and 0x8000 <= w & 0xFFFF <= 0x8020:
        return w & 0xFFFF0000 | 0x8000
    if (op in (9, 13) or 32 <= op <= 46) and base != 29:
        return w & 0xFFFF0000
    return w


def lay_over(a, b, k=6):
    """Runs (i, j, n) with a[i:i+n] == b[j:j+n], both rising: from groups of six that occur once, then in between them."""
    def once(x):
        seen = {}
        for i in range(len(x) - k + 1):
            group = tuple(x[i:i + k])
            seen[group] = -1 if group in seen else i
        return seen
    left, right = once(a), once(b)
    pairs = sorted((i, right[g]) for g, i in left.items() if i >= 0 and right.get(g, -1) >= 0)
    tails, last, before = [], [], [-1] * len(pairs)
    for n, (_, j) in enumerate(pairs):
        q = bisect.bisect_left(tails, j)
        before[n] = last[q - 1] if q else -1
        tails[q:q + 1], last[q:q + 1] = [j], [n]
    chain, n = [], last[-1] if last else -1
    while n >= 0:
        chain.append(pairs[n])
        n = before[n]
    runs, x, y = [], 0, 0

    def between(i, j):
        if i > x and j > y and (i - x) * (j - y) < 9_000_000:
            for m in difflib.SequenceMatcher(None, a[x:i], b[y:j], autojunk=False).get_matching_blocks():
                if m.size > 1:
                    runs.append((x + m.a, y + m.b, m.size))
    for i, j in reversed(chain):
        if i < x or j < y:
            continue
        while i > x and j > y and a[i - 1] == b[j - 1]:
            i, j = i - 1, j - 1
        between(i, j)
        n = 0
        while i + n < len(a) and j + n < len(b) and a[i + n] == b[j + n]:
            n += 1
        runs.append((i, j, n))
        x, y = i + n, j + n
    between(len(a), len(b))
    return runs


def low(w):
    return (w & 0xFFFF) - (w << 1 & 0x10000)


class Piece:
    def __init__(self, name, usa_at, usa, there_at, there, entries):
        self.name, self.usa_at, self.there_at, self.entries = name, usa_at, there_at, entries
        self.usa, self.there = words(usa), words(there)
        self.runs = lay_over([shape(w) for w in self.usa], [shape(w) for w in self.there])
        self.starts = [r[0] for r in self.runs]
        self.known = sum(r[2] for r in self.runs) / max(1, len(self.usa))

    def holds(self, address):
        return self.usa_at <= address < self.usa_at + 4 * len(self.usa)

    def twin(self, address):
        i = (address - self.usa_at) // 4
        n = bisect.bisect(self.starts, i) - 1
        if n >= 0 and i < self.runs[n][0] + self.runs[n][2]:
            return self.there_at + 4 * (self.runs[n][1] + i - self.runs[n][0])
        return None

    def names(self):
        """Pairs of addresses that an instruction, or a pair of them, names in both."""
        high, end = {}, None
        for i, j, n in self.runs:
            if (i, j) != end:
                high = {}
            for k in range(n):
                a, b = self.usa[i + k], self.there[j + k]
                op, rs, rt, rd = a >> 26, a >> 21 & 31, a >> 16 & 31, a >> 11 & 31
                if op == 3:
                    yield 0x80000000 | (a & 0x3FFFFFF) << 2, 0x80000000 | (b & 0x3FFFFFF) << 2
                elif op == 15 and 0x8000 <= a & 0xFFFF <= 0x8020 and 0x8000 <= b & 0xFFFF <= 0x8020:
                    high[rt] = (a & 0xFFFF) << 16, (b & 0xFFFF) << 16
                elif op == 9 or 32 <= op <= 46:
                    if rs in high:
                        yield high[rs][0] + low(a), high[rs][1] + low(b)
                    if op <= 38:
                        high.pop(rt, None)
                elif op == 0 and a & 63 == 0x21 and (rs in high) != (rt in high):
                    high[rd] = high[rs if rs in high else rt]
                elif op == 0 and a & 63 not in (8, 0x11, 0x13, 0x18, 0x19, 0x1A, 0x1B):
                    high.pop(rd, None)
                elif op in (8, 10, 11, 12, 13, 14, 15):
                    high.pop(rt, None)
            end = i + n, j + n


class Where:
    def __init__(self, pieces, loads, known):
        self.pieces, self.loads, self.known, self.named = pieces, loads, known, collections.defaultdict(collections.Counter)
        for p in pieces:
            for a, b in p.names():
                self.named[a][b] += 1
        self.sorted = sorted(self.named)

    def find(self, address):
        """(address there, how it is known), or (None, why not)."""
        if address in self.known:
            return self.known[address], "counted"
        over = [p for p in self.pieces if p.holds(address)]
        if address in MEANT:
            mine = [p for p in self.pieces if MEANT[address] in p.name]
            over = [p for p in mine if p.holds(address)]
            if not over:                            # its data, behind the code
                named = collections.defaultdict(set)
                for p in mine:
                    for a, b in p.names():
                        named[a].add(b)
                near = [max((a for a in named if a <= address), default=None), min((a for a in named if a >= address), default=None)]
                moved = {b - a for a in near if a is not None for b in named[a]}
                return (address + moved.pop(), "its data") if len(moved) == 1 and None not in near else (None, f"data of {MEANT[address]}: {near} {moved}")
        elif any(address in p.entries for p in over):
            over = [p for p in over if address in p.entries]
        elif over and address in self.named:        # inside the code of one program, and a number of another
            found = {p.twin(address) for p in over} | set(self.named[address])
            return (found.pop(), "code and data") if len(found) == 1 and None not in found else (None, "code of " + ", ".join(sorted({p.name for p in over}))
                   + "; named by others as " + ", ".join(f"{b:#x} ({n})" for b, n in self.named[address].most_common(3)))
        if over:
            found = {p.twin(address) for p in over}
            if len(found) == 1 and None not in found:
                return found.pop(), "code"
            called = self.named[address].most_common(2) if address in self.named else []
            if found == {None} and called and called[0][1] > 20 * sum(n for _, n in called[1:]):       # it begins otherwise there
                return called[0][0], "called"
            return None, "in " + ", ".join(sorted({p.name + (" -> %#x" % t if (t := p.twin(address)) else " -> ?") for p in over})[:9])
        if self.loads.get(address):
            return (self.loads[address].copy().pop(), "a file goes there") if len(self.loads[address]) == 1 else (None, "a file goes there, or not")
        if address in self.named:
            best = self.named[address].most_common(2)
            if len(best) == 1 or best[0][1] >= 20 * best[1][1]:
                return best[0][0], "data"
            return None, "named as " + ", ".join(f"{b:#x} ({n})" for b, n in best)
        n = bisect.bisect(self.sorted, address)
        near = [(a, self.named[a].most_common(1)[0][0] - a) for a in self.sorted[max(0, n - 1):n + 1]]
        if len(near) == 2 and near[0][1] == near[1][1]:
            return address + near[0][1], "between"
        return None, "between " + ", ".join(f"{a:#x} {d:+#x}" for a, d in near)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("region", choices=REGIONS)
    for name in ("decomp", "usa", "disc"):
        p.add_argument("--" + name, type=Path, required=True)
    a = p.parse_args()
    images, _ = collect(a.decomp, a.usa)
    region, about = a.region, REGIONS[a.region]
    usa, there = Disc(a.usa), Disc(a.disc)
    there.length = about["track"] if there.size() > about["track"] else 0
    program = there.read(about["exe"])
    there_load = struct.unpack_from("<I", program, 24)[0]

    names = tomllib.loads((a.decomp / "config/symbols/exe+slus_004_22.toml").read_text(encoding="utf-8"))
    boot = usa.read("SLUS_004.22")[SECTOR:], program[SECTOR:]
    pieces = [Piece("boot", USA_TEXT, boot[0][USA_TEXT - USA_LOAD:USA_TEXT_END - USA_LOAD],
                    THERE_TEXT, boot[1][THERE_TEXT - there_load:USA_TEXT_END + 0x1800 - there_load],
                    {f["addr"] for f in names["exe/slus_004_22"].values() if f.get("type") == "func"})]
    logo = [d.read("LOGO/LOGO.EXE")[SECTOR:] for d in (usa, there)]
    pieces.append(Piece("logo", LOGO_LOAD, logo[0], LOGO_LOAD, logo[1], set()))
    loads = collections.defaultdict(set)            # where the files go, in the one and in the other
    for name in usa.files:
        if name.endswith(".EMI"):
            for (_, _, x), (_, _, y) in zip(emi_slots(usa.read_at(usa.files[name][0], SECTOR)), emi_slots(there.read_at(there.files[name][0], SECTOR))):
                loads[x].add(y)
    twins, odd = [], []
    for image in images:
        data = there.read(image["file"])
        at, size, load = emi_slots(data)[image["slot"]]
        piece = Piece(f"{image['file']}#{image['slot']}", image["load"], image["body"], load, data[at:at + size], image["entries"])
        pieces.append(piece)
        first, last = piece.runs[0], piece.runs[-1]
        start = 4 * max(0, first[1] - first[0])
        end = min(size, 4 * (last[1] + len(piece.usa) - last[0]))
        if first[0] or last[0] + last[2] < len(piece.usa):
            odd.append(f"{piece.name}: {first[0]} before the first, {len(piece.usa) - last[0] - last[2]} after the last")
        entries = {t for e in image["entries"] if (t := piece.twin(e))}
        twins.append({"file": image["file"], "at": at + start, "load": load + start, "body": data[at + start:at + end], "entries": entries,
                      "lost": len(image["entries"]) - len(entries)})
    extents = [{"file": t["file"], "address": hex(t["at"]), "size": hex(len(t["body"])), "load_addr": hex(t["load"]), "sha256": sha(t["body"]),
                **({"entries": [hex(e) for e in sorted(t["entries"])]} if t["entries"] else {})} for t in merge_copies(twins)]
    sums = there.sums()
    write_map(ROOT / f"aot/overlays_{region}.json", about["id"], sums["sha1"], f"build/generated/{region}/overlays_static.c", extents)
    total = sum(len(q.usa) for q in pieces)
    print(f"{len(pieces)} pieces, {len(extents)} different, {sum(q.known * len(q.usa) for q in pieces) / total:.2%} of {total} instructions laid over; "
          f"{sum(t['lost'] for t in twins)} function starts not found. Edges unsure: {len(odd)}")
    print(*odd[:12], sep="\n")

    where, table, open_ = Where(pieces, loads, KNOWN[region]), {}, []
    for path in sorted((ROOT / "src").glob("*.*")) + [ROOT / "game.toml", ROOT / "title.toml"]:
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            if line.lstrip().startswith("#") or line.startswith(("load_address", "entry_pc")):
                continue
            for text in re.findall(r"\bus\((0x[0-9A-Fa-f]{8})\)" if path.suffix != ".toml" else r"\b0x80[01][0-9A-Fa-f]{5}\b", line):
                address = int(text, 16)
                if address in table:
                    continue
                found, how = where.find(address)
                if found is None:
                    open_.append(f"{path.name}:{number} {text} {how}")
                else:
                    table[address] = found
    said = {}
    for path in sorted((ROOT / "src").glob("*.cpp")):
        for at, index, word in re.findall(r"\bcode\((0x[0-9A-F]{8}), (\d), (0x[0-9A-F]{8})\)", path.read_text(encoding="utf-8")):
            at, index, word = int(at, 16), int(index), int(word, 16)
            reads = {q.there[(t - q.there_at) // 4 + index] for q in pieces if q.holds(at) and (t := q.twin(at)) == table.get(at)
                     and q.usa[(at - q.usa_at) // 4 + index] == word}
            if len(reads) == 1:
                said[at, index] = reads.pop()
            else:
                open_.append(f"{path.name} code({at:#x}, {index}, {word:#x}): {len(reads)} readings")
    robot, lost = {}, {}
    for path in sorted((ROOT / "tools/robot").glob("*.py")):
        for text in re.findall(r"\bus\((0x[0-9A-Fa-f]{8})\)", path.read_text(encoding="utf-8")):
            address = int(text, 16)
            if address not in table and address not in robot:
                found, how = where.find(address)
                (robot if found is not None else lost)[address] = found if found is not None else f"{path.name} {how}"
    (ROOT / f"tools/robot/{region}_where.inc").write_text("/* Written by tools/make_region_map.py: what only the robot reads. */\n"
        + "".join(f"{{0x{a:08X}, 0x{b:08X}}},\n" for a, b in sorted(robot.items())), encoding="utf-8", newline="\n")
    print(len(robot), "more for the robot, not found:", *(f"{a:#x} {how}"[:150] for a, how in sorted(lost.items())), sep="\n  ")
    print(len(table), "addresses and", len(said), "instructions settled,", len(open_), "open")
    print(*sorted(set(open_)), sep="\n")
    folder, exe, track = f"build/disc_{region}", about["exe"], about["disc"] + " (Track 1).bin"
    settings = {"name": '"Breath of Fire III"', "id": f'"{about["id"]}"', "exe": f'"{folder}/{exe}"', "disc": f'"{folder}/{about["disc"]}.cue"',
                "load_address": f'"{there_load:#x}"', "text_size": f'"{len(program) - SECTOR:#x}"', "out_dir": None,
                "bin_name": f'"{track}"', "cue_name": f'"{about["disc"]}.cue"', "boot_exe": f'"{exe}"',
                "known_sizes": f"[{there.size()}]", **{"known_" + k: str([v, *([about["also"][k]] if k in about.get("also", {}) else [])]).replace("'", '"') for k, v in sums.items()}, "seeds": f'"seeds/{region}_funcs.txt"',
                "window_title": '"Breath of Fire III"'}
    section, lines = "", [f"# Written by tools/make_region_map.py from game.toml: the {about['say']} game, {about['id']}. Do not edit."]
    for line in (ROOT / "game.toml").read_text(encoding="utf-8").splitlines():
        if line.startswith("["):
            section = line
        key = line.split(" = ")[0]
        if key == "out_dir":
            line = f'out_dir = "{folder if section == "[prepare_disc]" else f"build/generated/{region}"}"'
        elif settings.get(key):
            line = f"{key} = {settings[key]}"
        elif line.startswith("#"):
            continue
        else:
            line = re.sub(r"\b0x80[01][0-9A-Fa-f]{5}\b", lambda m: f"0x{table[int(m[0], 16)]:08X}" if int(m[0], 16) in table else m[0], line)
        if line or lines[-1]:
            lines.append(line)
    (ROOT / f"game_{region}.toml").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    text = (ROOT / "title.toml").read_text(encoding="utf-8")
    sites = [table[int(x, 16)] for x in re.findall(r"0x[0-9A-F]{8}", re.search(r"native_idle_wait_sites = .*", text)[0])]
    (ROOT / f"title_{region}.toml").write_text("# Written by tools/make_region_map.py. The rest is that of title.toml.\n"
        'inherits = "title.toml"\n\n[title]\nexecutable = "BreathOfFire3' + region.title() + '"\ngame_config = "game_' + region + '.toml"\n\n[build]\n'
        'definitions = ["BOF3_' + region.upper() + '"]\nnative_idle_wait_sites = [' + ", ".join(f'"0x{x:08X}"' for x in sites) + "]\n", encoding="utf-8", newline="\n")
    (ROOT / f"src/{region}_where.inc").write_text(f"/* Written by tools/make_region_map.py: an address of the American game, and where the same lies in the {about['say']} one. */\n"
        + "".join(f"{{0x{a:08X}, 0x{b:08X}}},\n" for a, b in sorted(table.items())), encoding="utf-8", newline="\n")
    (ROOT / f"src/{region}_code.inc").write_text(f"/* Written by tools/make_region_map.py: an instruction in the American game, by its place, and what the {about['say']} one has there. */\n"
        + "".join(f"{{0x{a:08X}, {i}, 0x{w:08X}}},\n" for (a, i), w in sorted(said.items())), encoding="utf-8", newline="\n")
    if open_:
        sys.exit(1)


if __name__ == "__main__":
    main()
