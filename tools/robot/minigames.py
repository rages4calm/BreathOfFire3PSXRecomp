"""The games inside the game that cannot be passed by pressing CROSS. Each looks at the game's own counters and
presses at the right moment. `play(game)` returns True when one was on."""
import struct
from where import us

FLAGS = us(0x801448D8) + 0x5B0
ITEM_IDS, ITEM_COUNTS, ACTORS = us(0x801C893C), us(0x801C8950), us(0x80143FC8)
VARS = us(0x80146864)       # the small numbers a scene keeps for itself


def chop(g):
    """Bunyan's wood: Teepo throws a log, Ryu has to hit it in the air. 16 of them in 30 seconds."""
    for _ in range(1500):
        swung, thrown, count = g.read(VARS + 1, 3)
        if count & 0x80:
            g.step(4)
            return
        if thrown == 2 and swung == 0:
            g.tap("TRIANGLE", 3, 1)
        else:
            g.step(1)


def bell(g):
    """The bell in the manor garden calls the guard away from the dog's yard. Ryu or Teepo can hit it."""
    from bof3 import WAYS
    for _ in range(4):
        if g.leader() in (0, 3):
            break
        g.switch()
    for spot, way in (((69, 63), (0, -1)), ((70, 62), (-1, 0))):
        if g.go(spot):
            g.step(4, *WAYS[way])
            g.step(8)
            g.tap("TRIANGLE", 4, 40)
            if not g.state()["free"]:
                return


# Two guards in the manor garden never move and always turn the party back: ways round them.
POSTS = {(x, y) for x in range(36, 41) for y in (75, 76)} | {(x, y) for x in (52, 53) for y in (76, 77)}


# Light beams at the top of Momo's tower throw the party back; the last column is free.
TRAPS = {48: {(x, y) for x in range(97, 107) for y in (13, 17, 21)}}


# Conveyor belts: a box of cells, the way it carries, and the flag that turns it round.
BELTS = {49: ((60, 32, 61, 50, 5, 2), (42, 20, 43, 30, 1, 2), (11, 9, 28, 10, 7, 2), (7, 17, 8, 25, 1, 3),
              (2, 39, 3, 54, 1, 3), (11, 59, 23, 60, 3, 2), (28, 45, 39, 46, 7, 3)),
         169: ((7, 3, 25, 4, 7, 0), (7, 7, 25, 8, 3, 0)),        # the space station: these two never turn round
         171: ((7, 3, 19, 4, 7, 0), (7, 7, 19, 8, 3, 0))}

# Levers that work again and again, and the way to face them.
LEVERS = {49: {(9, 61): (0, -1), (28, 58): (0, -1), (4, 37): (-1, 0), (59, 52): (-1, 0), (46, 23): (-1, 0),
               (27, 35): (0, -1), (31, 41): (-1, 0), (33, 11): (0, -1), (73, 54): (0, -1)},
          52: {(19, 21): (0, -1), (9, 32): (0, -1)}}       # the dump: moves the crates one can cross the belt on


def belts(g, bits=None):
    """The belts of this map that run now: cell -> the step it carries to. `bits`: with other flags than now."""
    area = g.u16(us(0x80143F00))
    now = lambda flag: g.u8(FLAGS + 160 + flag // 8) >> flag % 8 & 1
    bits = {f: now(f) for f in (2, 3)} if bits is None else bits
    slide = {(x, y): (1, 0) for x in range(34, 39) for y in (19, 20, 21)} if area == 49 else {}  # a slope, down only
    if area == 49 and (g.u8(FLAGS + 9 * 8 + 37 // 8) >> 37 % 8 & 1 or g.u8(FLAGS + 5 * 8 + 58 // 8) >> 58 % 8 & 1):
        return slide                         # the plant stands still later on
    ways, cells = {1: (0, -1), 3: (1, 0), 5: (0, 1), 7: (-1, 0)}, slide
    for x0, y0, x1, y1, facing, flag in BELTS.get(area, ()):
        way = ways[facing ^ 4 if bits.get(flag) else facing]
        cells.update({(x, y): way for x in range(x0, x1 + 1) for y in range(y0, y1 + 1)})
    return cells


def lever(g, targets):
    """On belts: the lever to pull next so that one of these cells can be walked to, or None."""
    turns = {(x, y): flag for x, y, flag in ((9, 61, 2), (28, 58, 2), (4, 37, 2), (59, 52, 2), (46, 23, 2),
                                            (27, 35, 3), (31, 41, 3), (33, 11, 3), (73, 54, 3))}
    levers, ground, x_y = LEVERS[g.u16(us(0x80143F00))], g.ground(), g.spot()
    if g.u16(us(0x80143F00)) == 52:              # no telling how the crates will lie: pull until the way is open
        near = g.reach()
        if any((x + dx, y + dy) in near for x, y in targets for dx, dy in ((0, 0), (0, 1), (0, -1), (1, 0), (-1, 0))):
            return None
        return next((c for c, way in levers.items() if (c[0] - way[0], c[1] - way[1]) in near), None)
    wanted = {(x + dx, y + dy) for x, y in targets for dx, dy in ((0, 0), (0, 1), (0, -1), (1, 0), (-1, 0))}

    def reach(spot, bits):
        ground.belts = belts(g, {2: bits & 1, 3: bits >> 1})
        start = (*spot, ground.floors.get(spot, 0))
        seen, queue = {start}, [start]
        for at in queue:
            for n in ground.steps(at):
                if n not in seen:
                    seen.add(n)
                    queue.append(n)
        return {n[:2] for n in seen}

    now = g.u8(FLAGS + 160) >> 2 & 3
    first = (int(x_y[0]), int(x_y[1])), now
    todo, seen = [(first, None)], {first}
    for (spot, bits), pulled in todo:
        here = reach(spot, bits)
        if here & wanted:
            return pulled
        for c, way in levers.items():
            front = c[0] - way[0], c[1] - way[1]
            to = front, bits ^ (1 if turns[c] == 2 else 2)
            if front in here and to not in seen:
                seen.add(to)
                todo.append((to, pulled or c))
    return None


def guarded(g):
    return g.u16(us(0x80143F00)) == 26 and g.u8(us(0x80146870)) == 2


def blind(g, on):
    """The other guards look about in turn. A cheat, like the one for battles: they see nothing while the robot walks
    (story flag 2.63, which the game sets itself once the sneaking is over)."""
    at = FLAGS + 2 * 8 + 7
    was = g.u8(at)
    g.w8(at, was | 0x80 if on else was & 0x7F)
    return was >> 7


def turn(g, way):
    """Face a way without taking a step."""
    from bof3 import WAYS
    if g.u8(us(0x80145E98)) != {(0, -1): 1, (1, 0): 3, (0, 1): 5, (-1, 0): 7}[way]:
        g.step(3, *WAYS[way])
    g.step(4)


def use(g, spot, way, button="CROSS"):
    """Stand on a cell, face a way and press: CROSS looks or talks, TRIANGLE is the leader's own action."""
    from bof3 import WAYS
    if not g.go(spot) and not g.go((spot[0] - way[0], spot[1] - way[1])):    # on it, or before it when it is solid
        return False
    g.step(4, *WAYS[way])
    g.step(6)
    g.tap(button, 4, 30)
    if not g.state()["free"]:
        g.play_on(6000)
    return True


def gate(g):
    """Momo's tower: of the four levers only the first and the third may be down. Leaving the room resets them."""
    for bit, y in ((8, 2), (10, 8)):
        if not g.u8(FLAGS + 4 * 8 + bit // 8) >> bit % 8 & 1:
            use(g, (70, y), (-1, 0))


def platforms(g):
    """Momo's tower: Nina's wind on the first switch, once, joins the ledges."""
    if g.u8(VARS + 3) == 0x22:
        use(g, (55, 10), (-1, 0), "TRIANGLE")
        g.step(240)
    if g.u8(VARS + 3) & 0x33 == 0:
        use(g, (55, 8), (-1, 0), "TRIANGLE")
        g.step(240)


def lift(g):
    """Momo's tower: a platform that flies as far as Nina's wind has wound it up. Two gusts and six lead to chests,
    eight to the way out."""
    from bof3 import WAYS
    def ride(spot):
        g.go(spot)
        for _ in range(6):
            if g.play_on(1500):
                return
    if (8, 3) not in g.reach():
        ride((23, 13))
    if not g.go((8, 3)):
        return
    for _ in range(20):
        if g.u8(us(0x8014686B)) >= 8:
            break
        g.step(3, *WAYS[(0, -1)])
        g.step(4)
        g.tap("TRIANGLE", 5, 70)
    ride((12, 6))
    g.leave(next(e for e in g.exits() if (e["x"], e["y"]) == (71, 43)))


def beams(g):
    """The top of Momo's tower: Nina's wind on the crystal swaps two light beams for one and back."""
    for spot, way, on in (((102, 23), -1, True), ((102, 18), 1, False), ((102, 15), 1, True)):
        for _ in range(3):
            if bool(g.u8(FLAGS + 161) & 0x20) == on:
                break
            g.go(spot)
            turn(g, (0, way))
            g.tap("TRIANGLE", 5, 150)
    g.leave(next(e for e in g.exits() if (e["x"], e["y"]) == (132, 19)))


def climb(g):
    (beams if (102, 28) in g.reach() else lift)(g)


def give(g, category, item):
    """Put one of something in the bag that the story wants to have been bought. 0 items, 1 weapons, 2 armour."""
    ids, counts = g.u32(ITEM_IDS + 4 * category), g.u32(ITEM_COUNTS + 4 * category)
    row = g.read(ids, 128)
    if item not in row:
        at = row.find(b"\0")
        g.w8(ids + at, item)
        g.w8(counts + at, 1)


def machine(g):
    """The lighthouse: a Flame Chrysm goes into the machine."""
    give(g, 1, 71)
    lit = lambda: g.u8(FLAGS + 6 * 8 + 4) >> 5 & 1
    if not lit():
        use(g, (94, 52), (0, -1))
    if not lit():
        return False
    use(g, (93, 47), (0, -1))


def needle(g):
    """The lighthouse console: a needle runs up and down; stop it in the middle when the light is nearest."""
    if not g.u8(FLAGS + 6 * 8 + 4) >> 5 & 1:         # no chrysm in the machine yet: nothing to win
        g.tap("CROSS", 2, 60)
        return
    for _ in range(6000):
        if g.state()["free"] or g.state()["mode"] == "message":
            return
        raw = g.read(ACTORS, 20 * 0x74)
        dials = [a for a in (raw[i:i + 0x40] for i in range(0, len(raw), 0x74)) if a[0] and a[5] == 0x45 and a[1] == 2]
        if any(a[0x36] == 8 and 28 <= a[0x2E] <= 32 for a in dials):
            g.tap("CROSS", 2, 60)
        g.step(1 if dials else 6)


def ring(g):
    """The flower ring outside Rhapala leads to the fairies: step in and press."""
    if g.go((45, 45)):
        g.step(10)
        g.tap("CROSS", 4, 30)
        g.play_on(3000)


def garr(g):
    """On the world map the camp menu lets one change who walks along: Garr in for the third one."""
    for _ in range(3):
        if g.u8(us(0x80144F5C)) == 2:
            return
        for name, wait in (("SQUARE", 90), ("RIGHT", 20), ("RIGHT", 20), ("RIGHT", 20), ("CROSS", 60), ("RIGHT", 20),
                           ("CROSS", 60), ("DOWN", 30), ("DOWN", 30), ("CROSS", 30), ("RIGHT", 30), ("UP", 30), ("CROSS", 60)):
            g.tap(name, 3, wait)
        for _ in range(5):
            if g.state()["free"]:
                break
            g.tap("TRIANGLE", 3, 60)
        g.step(120)


def peco(g):
    """On the world map: Peco in front, Momo behind. Peco kicks the rocks of the plant, Momo works its machines."""
    g.party(6, 5, 7)
    return g.u8(us(0x80144F5A)) == 6


def line_up(g, stand):
    """Garr has to stand on the exact half cell to push something."""
    from bof3 import WAYS
    if not g.go(stand):
        return False
    for _ in range(12):                      # to the exact half cell, away from the block first
        x, y = stand[0] + 0.5 - g.spot()[0], stand[1] + 0.5 - g.spot()[1]
        if not (x or y):
            break
        g.step(8, *WAYS[((x > 0) - (x < 0), 0) if x else (0, (y > 0) - (y < 0))])
        g.step(15)
    return g.spot() == (stand[0] + 0.5, stand[1] + 0.5)


def shove(g, stand, way, cells):
    """Garr moves a block by walking into it. It goes one cell each time, and breaks if something is behind it."""
    from bof3 import WAYS
    if not line_up(g, stand):
        return False
    want = g.spot()[0] + cells * way[0], g.spot()[1] + cells * way[1]
    for _ in range(cells * 2):
        if g.spot() == want:
            return True
        g.step(46, *WAYS[way])
        g.step(30)
        if not g.state()["free"]:
            g.play_on()
    return g.spot() == want


def angel_tower(g):
    """The blocks in the upper room of Angel Tower: together they make the bridge from the stairs to the way down."""
    if g.state()["area"] != 83 or not g.leave(g.exits()[0]):
        return False
    if g.lead(2) is False:
        return False
    done = shove(g, (45, 63), (0, -1), 2) and shove(g, (57, 61), (-1, 0), 6) and shove(g, (48, 50), (0, 1), 3) \
        and shove(g, (46, 55), (1, 0), 4) and shove(g, (47, 59), (-1, 0), 2) and shove(g, (51, 61), (-1, 0), 6)
    return done and g.leave(g.exits()[5])


def cart(g):
    """The mine: all four rail switches on, then Garr sends the cart down the rails and into the weak wall."""
    from bof3 import WAYS
    event = lambda n: g.u8(FLAGS + 160 + n // 8) >> n % 8 & 1
    for flag, at in ((24, (46, 81)), (25, (54, 69)), (26, (42, 68)), (27, (31, 62))):
        for _ in range(4):
            if event(flag) or g.state()["area"] != 108:
                break
            use(g, at, (-1, 0))
            g.until(lambda: not event(28), 900)
    if g.state()["area"] != 108 or not g.lead(2):
        return False
    # Where the cart can stand, and which way it goes from there; a wrong stop sends it back to the start.
    stops = {(39, 83): (1, 0), (56, 83): (-1, 0), (51, 59): (0, 1), (33, 65): (1, 0), (28, 64): (0, -1)}
    for _ in range(16):
        at = next(((int(p["x"]), int(p["y"])) for p in g.people() if p["slot"] == 31), None)
        if at not in stops or event(29):
            break
        way = stops[at]
        if not line_up(g, (at[0] - 2 * way[0], at[1] - 2 * way[1])):
            if not g.state()["free"]:
                g.play_on(30000)             # a random battle on the way
            g.lead(2)
            continue
        g.step(60, *WAYS[way])
        g.step(120)
        g.until(lambda: g.state()["free"] or event(29), 3000)
    return bool(event(29))


def bridge(g):
    """The mine's drawbridge: three presses from the start bring it level, then over it and out."""
    level = lambda: g.u8(FLAGS + 161) >> 6 == 3 and not g.u8(FLAGS + 162) & 1
    for _ in range(8):
        if level():
            break
        use(g, (27, 6), (1, 0))
        g.step(60)
    return level() and g.leave(g.exits()[6]) and g.leave(g.exits()[7])


def cross(g):
    """The mountain between the grove and the inn: out on the far side."""
    return g.leave(g.exits()[8])


def cross_back(g):
    """The same mountain, from the inn's side back to the grove."""
    return g.leave(g.exits()[9])


def rock(g):
    """Garr's village: up through the right-hand house, let Garr lead on the roof and push the rock from the doorway."""
    pushed = lambda: g.u8(FLAGS + 56) & 0x60
    if pushed():
        g.leave(g.exits()[16])
        return
    for door in (20, 19):
        if (35, 11) not in g.reach():
            if g.leader() == 2:
                g.lead(0)
            g.leave(g.exits()[door])
            g.step(60)
    if (35, 11) not in g.reach():
        return
    g.lead(2)
    for spot, way in (((33, 12), ("UP", "RIGHT")), ((34, 12), ("UP", "RIGHT")), ((33, 7), ("DOWN", "LEFT"))) * 2:
        g.go(spot)
        g.step(60, *way)
        g.step(60)
        if pushed():
            break
    g.leave(g.exits()[16])
    g.step(60)


def fairies_out(g):
    """The way out of the fairy village is a flower ring too, on the grass right of the path."""
    if g.u16(us(0x80143F00)) != 175:
        return
    if (66, 22) not in g.reach():
        g.leave(g.exits()[1])
        g.step(30)
    g.go((66, 22))
    g.play_on(1500)


# (area, scenario, step of the scene, parts of that step) -> who plays it
GAMES = {(8, 1, 6): ((18, 19), chop), (77, 6, 13): (range(2, 256), needle)}


def dress(g):
    """Beyd wants a weapon and armour before the training goes on: a Claymore and Scale Mail."""
    at = us(0x801448D8) + 0x90 + 7 * 0xA4 + 0x0E
    g.w8(at, 8)
    g.w8(at + 3, 10)
    for _ in range(12):
        g.tap("TRIANGLE", 4, 30)
        if g.state()["mode"] != "ability menu":
            return


def rocks(g):
    """Where the rocks that Peco and Teepo can kick lie: slot -> cell."""
    out = {}
    for i in range(32):
        a = g.read(us(0x80143FC8) + i * 0x74, 0x40)
        if a[0] and a[5] == 0x17:
            out[i] = tuple(v >> 16 for v in struct.unpack_from("<ii", a, 0x34))
    return out


def clear(g, rock, way):
    """Whether no follower stands where the rock will roll: it breaks on them."""
    x, y = rocks(g)[rock]
    for i in range(1, g.u8(us(0x80146254))):
        fx, fy = (v / 65536 for v in struct.unpack("<ii", g.read(us(0x80145E90) + i * 0x140 + 0x34, 8)))
        along, beside = (fx - x) * way[0] + (fy - y) * way[1], abs((fx - x) * way[1]) + abs((fy - y) * way[0])
        if -0.5 < along < 9 and beside < 2:
            return False
    return True


def kick(g, rock, way, away, frames=300):
    """Run into a rock from so many cells away. The longer the run, the further it rolls: 2 cells 1, 3 cells 2, 4 cells 3."""
    from bof3 import WAYS
    x, y = rocks(g)[rock]
    start = x - way[0] * away, y - way[1] * away
    if not g.go(start):
        return False
    for far in (7, 10, 14, 4):               # well away and back, so that the others come to this side
        if clear(g, rock, way):
            break
        near = [c for c in g.reach() if (c[0] - x) * way[0] + (c[1] - y) * way[1] <= -away and abs(c[0] - start[0]) + abs(c[1] - start[1]) in (far, far + 1)]
        if near and g.go(*near):
            g.go(start)
    for _ in range(frames // 3):
        g.step(3, "CIRCLE", *WAYS[way])
        if rocks(g).get(rock) != (x, y):
            break
    g.step(200)
    return rocks(g).get(rock) != (x, y)


def roll(g, rock, to):
    """Kick a rock along its row or column to a cell, a few cells at a time."""
    for _ in range(20):
        at = rocks(g).get(rock)
        if at is None or at == to:
            return at == to
        way = (to[0] > at[0]) - (to[0] < at[0]), (to[1] > at[1]) - (to[1] < at[1])
        far = abs(to[0] - at[0]) + abs(to[1] - at[1])
        if not any(kick(g, rock, way, away) for away in range(min(far, 3) + 1, 1, -1)):
            return False
    return False


def corner(g, rock, way, side, cells):
    """For a hard kick: run so many cells along `side`, turn without stopping, one more step and kick."""
    from bof3 import WAYS
    x, y = rocks(g)[rock]
    at = x - way[0] * 2, y - way[1] * 2
    if not g.go((at[0] - side[0] * cells, at[1] - side[1] * cells)):
        return False
    for go in (side, way):
        for _ in range(300):
            if go == side and abs(at[0] - g.spot()[0]) + abs(at[1] - g.spot()[1]) < 0.45:
                break
            if rocks(g).get(rock) != (x, y):
                break
            g.step(1, "CIRCLE", *WAYS[go])
    g.step(200)
    return rocks(g).get(rock) != (x, y)


def levers(g, cell):
    """Pull the levers of the belts that open the way to a cell."""
    for _ in range(8):
        c = lever(g, [cell])
        if c is None:
            break
        way = LEVERS[g.u16(us(0x80143F00))][c]
        use(g, (c[0] - way[0], c[1] - way[1]), way)
        g.step(60)
    return cell in g.reach()


def glass_house(g):
    """The plant: a rock into the right-hand glass house and one into the left-hand one, over the edge of the platforms."""
    done = lambda flag: g.u8(FLAGS + 9 * 8 + flag // 8) >> flag % 8 & 1
    for flag, col, lay, way, side, cells, near in ((38, (33, 60), ((25, 60), (25, 47)), (-1, 0), (0, -1), 6, (30, 60)),
                                                   (39, (8, 61), ((8, 55),), (0, -1), (1, 0), 6, (5, 61))):
        if done(flag) or not levers(g, near):
            continue
        rock = next((i for i, at in rocks(g).items() if at == col or at in lay), None)
        if rock is None or not all(roll(g, rock, cell) for cell in lay if rocks(g)[rock] != lay[-1]):
            continue
        corner(g, rock, way, side, cells)
        g.play_on()
    return done(38) and done(39)


def furnace(g):
    """The plant's storage house: over the belts to its door, and Momo shoots the furnace open."""
    if not g.lead(5) or (12, 90) not in g.reach() and not (levers(g, (38, 42)) and g.leave(g.exits()[1])):
        return False
    g.step(60)
    for x in (11, 12):
        if g.u16(us(0x80143F00)) == 49 and use(g, (x, 86), (0, -1), "TRIANGLE"):
            g.play_on(9000)
    return g.u16(us(0x80143F00)) == 117


ROPE = us(0x801F58C0)       # the rope pull: phase, ..., pose +3, ..., own distance +10, the rival's +12


def rope(g):
    """The champion's rope pull: tap CROSS while the foreman's pose allows it, level with the partner."""
    for _ in range(9000):
        if g.u8(ROPE) not in (1, 2):
            return
        own, rival = struct.unpack("<HH", g.read(ROPE + 10, 4))
        if g.u8(ROPE) == 2 and g.u8(ROPE + 3) in (1, 2) and (own >= rival - 40 or g.u8(ROPE + 8) > 12):
            g.tap("CROSS", 2, 2)
        else:
            g.step(1)


def engine(g):
    """The engine of the ship: put in what it needs, row by row, then close the board."""
    g.step(30)
    row = 0
    for part, count in ((0, 2), (2, 3), (3, 2), (5, 1), (7, 2)):
        while row < part:
            g.tap("DOWN", 2, 10)
            row += 1
        for _ in range(count):
            g.tap("CROSS", 2, 10)
    g.tap("TRIANGLE", 2, 60)


GAMES[128, 10, 4] = (4,), engine


def beyd(g):
    """Beyd only talks shop with Momo."""
    return g.party(7, 5, 2) or True


EVENT = us(0x801448EB)         # the running scene event: mode, step, selection
CRANE = [bytes((0x12, step)) for step in range(20, 32)]
HOOK = 30                  # the crane's hook among what stands in the room; the crates are 0 to 3
FROM = (15.5, 6.5), (19.5, 10.5), (18.5, 14.5), (10.5, 16.5)     # where the crates stand at first


def standing(g, n):
    x, y = struct.unpack("<ii", g.read(FISH + n * 0x98 + 0x34, 8))
    return x / 65536, y / 65536


def hook(g):
    """The crane: hold CROSS while the hook moves away, let go over a crate's row, then the same along the row."""
    crate = next((standing(g, n) for n in (2, 1, 0, 3) if standing(g, n) in FROM), None)
    step = g.u8(EVENT + 1)
    x, y = standing(g, HOOK)
    if step in (22, 23):
        g.step(1, *(["CROSS"] if crate and y > crate[1] else []))
    elif step in (24, 25, 26):
        g.step(3 if step == 24 else 1, *(["CROSS"] if crate and x > crate[0] else []))
        if step == 24 and g.u8(EVENT + 1) == 24:
            g.step(3)
    else:
        g.step(4)


def crane(g):
    """Lift three crates into the gap between the two floors and walk over them."""
    for _ in range(5):
        if sum(standing(g, n)[0] == 32.5 for n in range(4)) == 3:
            break
        if not press(g, (31, 18), (-1, 0)):
            return False
    if not g.go((32, 18)):
        return False
    for _ in range(12):
        g.step(20, "UP", "RIGHT")
        if g.spot()[1] < 9:
            break
    g.step(20)
    return (45, 7) in g.reach()


def play(g):
    s = g.state()
    if s["mode"] == "ability menu" and s["scenario"] == 6 and s["area"] in (94, 92):
        dress(g)
        return True
    if s["mode"] == "shisu":
        cook(g)
        return True
    if s["mode"] == "message":
        return False
    if s["area"] == 135 and g.read(EVENT, 2) in CRANE:
        hook(g)
        return True
    if (s["area"], s["scenario"]) == (75, 10) and g.u8(ROPE) == 2:
        rope(g)
        return True
    found = GAMES.get((s["area"], s["scenario"], s["scene"][3]))
    if not found or s["scene"][4] not in found[0]:
        return False
    found[1](g)
    return True


def power(g):
    """The laboratory's power switch: it is behind the lower door of the neighbouring hall."""
    from bof3 import AREA
    if g.u16(AREA) == 118:
        if (72, 4) not in g.reach() and not g.leave(g.exits()[19]) or not g.leave(g.exits()[10]):
            return False
        g.step(60)
    return g.u16(AREA) == 119 and use(g, (73, 76), (-1, 0))


def notes(g):
    """The yellow book by the first machine of the laboratory: it is read from half a cell to the side of it."""
    if not g.go((61, 72)):
        return False
    g.step(8, "LEFT", "UP")
    g.step(10)
    g.tap("CROSS", 4, 40)
    return g.play_on(9000)


def door_four(g):
    """The laboratory's last door, from the hall with the four machines, and on to what grows behind it."""
    from bof3 import AREA
    if g.u16(AREA) == 117:
        for area, number in ((117, 10), (117, 12), (117, 14), (118, 16), (119, 4)):
            if g.u16(AREA) != area or not g.leave(g.exits()[number]):
                return False
            g.step(60)
    return g.go((10, 2), (10, 3)) is not False and g.play_on(30000)


def ruins_stairs(g):
    """Down the stairs of Angel Tower in one straight line: anyone but Garr who turns on them is called back."""
    from bof3 import WAYS
    if not g.lead(2) or g.go((35, 58), (36, 58)) is False:
        return False
    for _ in range(60):
        if g.spot()[1] >= 67:
            return True
        if g.state()["free"]:
            g.step(8, *WAYS[(0, 1)])
        else:
            g.play_on(6000)
    return False


def rafts(g):
    """The coast cave. The way through is only there at low tide, and the tide turns after every fifth fight in the
    side cave: fight there until the water is low, then through the drained bed and out on the far side."""
    from bof3 import AREA
    high = lambda: g.u8(FLAGS + 160 + 9) >> 7 & 1                # event flag 79
    if g.u16(AREA) == 105 and not g.leave(g.exits()[0]):
        return False
    g.peace = True
    for _ in range(20):
        area, doors = g.u16(AREA), g.exits()
        reach = g.reach()
        near = [i for i, e in enumerate(doors) if any(abs(c[0] - x) + abs(c[1] - y) <= 1 for c in e["cells"] for x, y in reach)]
        if area == 105:
            return True
        if area == 107 and 0 in near:
            g.peace = False
            for i in range(300):
                if not high() or g.u16(AREA) != 107:
                    break
                g.go((52, 34) if i % 2 else (55, 36))
                g.play_on(6000)
            g.peace, want = True, 2
        elif area == 107:
            want = 4
        else:
            want = next((i for i in (2, 5, 3, 10, 9, 8) if i in near), 7)
        if not g.leave(doors[want]):
            g.play_on(6000)
        g.step(60)
    return g.u16(AREA) == 105


def parts(g):
    """The engine parts in the freighter's hall. Four stand behind bridges on the floor: move those at random until the
    way is free. Three lie on top of the crates, where the bridges must be level with them: go up and drop down the
    ledges by the wall."""
    import random
    from bof3 import AREA
    luck = random.Random(3)
    switches = {(50, 20): ((0, -1), (53, 21)), (40, 29): ((-1, 0), (40, 32)), (32, 25): ((-1, 0), (30, 23))}
    sides, tried = ((0, 1), (0, -1), (1, 0), (-1, 0)), set()

    def pull(c):
        way = switches[c][0]
        tried.clear()
        done = use(g, (c[0] - way[0], c[1] - way[1]), way)
        g.step(60)
        return done

    for _ in range(200):
        if g.u16(AREA) != 86:
            return False
        left = [p for p in g.people() if p["talk"] == 0x8000 and p["mode"] == 4]
        if not left:
            return True
        near = g.reach()
        spots = [(p, (round(p["x"]) - dx, round(p["y"]) - dy), (dx, dy)) for p in left for dx, dy in sides]
        spots = [(p, c, way) for p, c, way in spots if c in near and (c, way) not in tried]
        if spots:
            p, c, way = spots[0]
            tried.add((c, way))
            use(g, c, way)
            continue
        ground, on_top = g.ground(), all(512 < p["z"] < 2000 for p in left)
        level = dict(zip(switches, (24, 8, 24 if any(p["x"] == 31 for p in left) else 16)))
        down = [c for c, (way, at) in switches.items() if ground.lift[at[1] * ground.w + at[0]] != level[c]]
        can = [c for c, (way, at) in switches.items() if (c[0] - way[0], c[1] - way[1]) in near]
        if on_top:
            can = [c for c in can if c in down]
        if not can or not pull(luck.choice(can)):
            return False
    return False


def afloat(g):
    """At the wheel of the ship: UP sails ahead, LEFT and RIGHT turn by an eighth, DOWN goes astern."""
    s = g.state()
    return s["mode"] == "field" and s["area"] in (104, 121) and s["leader"] == 12 and s["request"] == 0 \
        and not s["walk"] & 0x1041 and not s["flags"] & 0x100


HEADING = ((-1, -1), (0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0))


def sail(g, goals, limit=6000):
    """Sail to the nearest of these cells. True there; False when there is no way; None when something else starts."""
    from collections import deque
    ground, end, shut = g.ground(), g.frame + limit, set()
    moving = goals if callable(goals) else None      # something to catch: the goals change all the time
    goals = set() if moving else {tuple(c) for c in goals}

    def wet(x, y):
        return 0 <= x < ground.w and 0 <= y < ground.h and (x, y) not in shut \
            and ((x, y) in goals or ground.code(x, y) >> 4 in (0, 0xA, 0xC))

    while g.frame < end:
        if not afloat(g):
            return None
        x, y = g.spot()
        if x % 1 or y % 1:                   # on the way to the next cell
            g.step(1)
            continue
        x, y = int(x), int(y)
        if moving:
            goals = moving()
        if (x, y) in goals:
            if moving:
                g.step(4)
                continue
            return True
        start = x, y, g.u8(us(0x80145E98))
        came, queue, at = {start: None}, deque([start]), None
        while queue:
            at = queue.popleft()
            if at[:2] in goals:
                break
            for key, turn in (("UP", 0), ("LEFT", -1), ("RIGHT", 1), ("DOWN", 0)):
                way = (at[2] + turn) % 8
                dx, dy = HEADING[way]
                sign = -1 if key == "DOWN" else 1
                to = at[0] + sign * dx, at[1] + sign * dy, way
                if to not in came and wet(to[0], to[1]) and (not dx or not dy or wet(to[0], at[1]) and wet(at[0], to[1])):
                    came[to] = at, key
                    queue.append(to)
        else:
            if moving:                       # in shallow water just now
                g.step(10)
                continue
            return False
        while came[at] and came[at][0] != start:
            at = came[at][0]
        g.step(6, came[at][1], *(["CIRCLE"] if moving and came[at][1] == "UP" else []))  # full steam, ahead only
        if g.spot() == (x, y):
            g.step(10, came[at][1])
            if afloat(g) and g.spot() == (x, y):
                shut.add(at[:2])
    return False


POND = us(0x80143FC8)          # the lure, the gauges and the banners of a fishing spot, 0x74 bytes each
FISH = us(0x80146888)          # what swims there, 0x98 bytes each


def fishing(g, item, limit=60000):
    """Fish until this fish is in the bag, then leave. Reads what the player sees: the power gauge, and on the reel
    gauge the fish's arrow against the window."""
    from bof3 import SAVE
    end, wait = g.frame + limit, 0
    has = lambda: item in g.read(SAVE + 0x774, 0x80)
    while g.frame < end and g.state()["mode"] == "fishing" and g.u8(us(0x80145E92)) != 9:
        scene, sub = g.u8(us(0x80145E92)), g.u8(us(0x80145E93))
        if scene == 1:                                   # on the shore
            if sub in (4, 5):                            # "stop fishing?": the second answer
                g.tap("DOWN" if g.u8(us(0x80145E96)) else "CROSS", 2, 6)
            else:
                g.tap("TRIANGLE" if has() else "CROSS", 2, 12)
        elif scene == 2:                                 # a long throw
            if sub == 1 and g.u32(POND + 2 * 0x74 + 0xC) in range(0xE0, 0x101):
                g.tap("CROSS", 2, 2)
            g.step(1)
        elif scene == 3:                                 # wind a little, let it sink a little
            wait += 1
            g.step(10, *(["CROSS"] if wait % 3 == 0 else []))
        elif scene == 4 and sub == 2:
            hooked = FISH + 0x98 * g.u8(us(0x801E3208))
            at = (g.u8(hooked + 0x0A) + 128) % 256 - 128
            middle = (g.u16(POND + 5 * 0x74 + 0x30) + 32768) % 65536 - 32768
            pulls = 0 < g.u32(hooked + 0x10) < 0x80000000
            edge = 12 + 4 * g.u8(g.u32(us(0x801E320C)) + 3)  # half of the window
            if middle - at < 3 and middle < 47 - edge:
                g.step(1, "RIGHT")                       # bring the window over the fish, a little past it
            elif middle < at and pulls:
                g.step(1)                                # out of reach and pulling: winding would snap the line
            elif middle < at:
                g.step(2, "CROSS")                       # it rests: pull it back in quick jerks
                g.step(2)
            else:
                g.step(1, "CROSS")                       # wind in while the fish is left of the middle
        else:
            g.tap("CROSS", 2, 10)
    return has()


def peco_picks(g):
    """Peco knocks the seeds from the tree, Ryu cuts the horseradish, Garr turns the well."""
    return g.party(7, 2, 6) or True


def mackerel(g):
    """The pond south of the gorge. The robot never went shopping for tackle, so it is given the rod and the lures."""
    from bof3 import SAVE
    g.item(43, 9, 3)
    g.w8(SAVE + 0x74E, 43)
    g.w8(SAVE + 0x74F, 9)
    g.w8(SAVE + 0x750, 47)
    for _ in range(3):
        if not g.go((55, 44)):
            continue
        g.step(30)
        g.tap("CROSS", 3, 20)
        if g.until(lambda: g.state()["mode"] == "fishing", 3000):
            return fishing(g, 77)
    return False


def swing(g, item, spots, tries, leader):
    """Use the leader's own action on a tree or a plant until it gives something."""
    from bof3 import SAVE
    if g.leader() != leader and not g.lead(leader):
        return False
    for n in range(tries):
        reach = g.reach()
        near = [(c, w) for x, y in spots for w in ((0, 1), (0, -1), (1, 0), (-1, 0))
                if (c := (x - w[0], y - w[1])) in reach]
        if not near:
            return False
        use(g, *near[n % len(near)], "TRIANGLE")
        g.step(60)
        if not g.state()["free"]:
            g.play_on(6000)
        if item in g.read(SAVE + 0x774, 0x80):
            return True
    return False


def seeds(g):
    return swing(g, 35, [(37, 11)], 80, 6)


def horseradish(g):
    return swing(g, 86, [(20, 50), (20, 52), (22, 54)], 12, 7)


def well(g):
    """The well: TRIANGLE lets the bucket down, eight turns fill it, CROSS brings it up in the same rhythm."""
    lower, lift, presses, down = us(0x801F4DFC), us(0x801F4E00), us(0x801F4E04), us(0x801F4E08)
    if not g.until(lambda: g.u8(lift), 600):
        g.tap("CROSS", 2, 10)
        return
    while g.u8(lower):
        g.tap("TRIANGLE", 2, 10)
    g.step(20)
    for n in range(20):
        if g.u16(down) and not g.u16(presses):
            break
        g.tap(("LEFT", "RIGHT")[n % 2], 2, 30)
    while g.u16(presses) < g.u16(down) and g.u8(lift):
        g.tap("CROSS", 2, 8)
    g.until(lambda: not g.u8(lift), 300)
    g.step(60)


GAMES[68, 11, 5] = range(7, 14), well


SHISU = us(0x801DA028)       # held x4, used x4, kneaded, button, row


def cook(g):
    """The special meal for the mayor: 1 mackerel and 9 seeds in the mix, kneaded once."""
    for _ in range(300):
        if g.state()["mode"] != "shisu":
            return
        step, sub = g.read(us(0x80148650), 2)
        held = g.read(SHISU, 12)
        fish, seeds = held[4], held[5]
        if step != 2 or sub not in (0, 1):
            g.step(8)
        elif sub == 0 and fish and seeds >= 9:
            g.tap("CROSS" if bool(held[9]) == bool(held[8]) else "RIGHT", 2, 10)
        elif sub == 0:
            g.tap("DOWN", 2, 10)
        elif seeds >= 9:
            g.tap("UP", 2, 10)
        elif held[10] == 0:
            g.tap("DOWN" if fish else "CROSS", 2, 10)
        else:
            g.tap("CROSS" if held[10] == 1 else "UP", 2, 10)


def ram(g):
    """The black ship sails round and round the island: come up from behind and run into it."""
    seen = []

    def ship():
        x, y = struct.unpack("<ii", g.read(FISH + 30 * 0x98 + 0x34, 8))
        seen.append((x / 65536, y / 65536, g.frame))
        old = next((s for s in reversed(seen) if seen[-1][2] - s[2] >= 60), seen[0])
        return seen[-1][:2], (seen[-1][0] - old[0], seen[-1][1] - old[1])

    def behind():
        (x, y), (dx, dy) = ship()
        far = max((dx * dx + dy * dy) ** 0.5, 0.01)
        dx, dy = dx / far, dy / far
        mx, my = g.spot()
        astern = -((mx - x) * dx + (my - y) * dy)
        back = 0 if astern > 1 and abs((mx - x) * dy - (my - y) * dx) < astern else 3
        x, y = x - dx * back, y - dy * back
        return {(int(x) + i, int(y) + j) for i in range(2) for j in range(2)}

    for _ in range(90):                      # its course
        ship()
        g.step(1)
    return sail(g, behind, 20000)


def press(g, at, way, answer=0):
    """Stand here, turn that way and press: a console or a switch. The answer is for its question."""
    from bof3 import WAYS
    if not g.go(at):
        return False
    g.step(6, *WAYS[way])
    g.step(4)
    g.tap("CROSS", 3, 30)
    g.answers = answer if isinstance(answer, list) else [answer]
    return g.play_on(12000)


def ride(g):
    """Step onto the black ship's moving platform; it carries the party to its next stop."""
    from bof3 import WAYS
    found = [p for p in g.people() if p["kind"] == 10]
    if not found:
        return False
    x, y = found[0]["x"], found[0]["y"]
    near = min(g.reach(), key=lambda c: abs(c[0] + .5 - x) + abs(c[1] + .5 - y))
    if not g.go(near):
        return False
    dx, dy = x - .5 - near[0], y - .5 - near[1]
    before = g.spot()
    g.step(30, *WAYS[(1 if dx > 0 else -1, 0) if abs(dx) > abs(dy) else (0, 1 if dy > 0 else -1)])
    g.step(200)
    g.play_on(6000)
    return g.spot() != before


def main_switch(g):
    """The platform's second program leads to the ID card, its third one to the main switch."""
    console = (23, 76), (0, -1)

    def door(x, y):
        found = [e for e in g.exits() if any(tuple(c) == (x, y) for c in e["cells"])]
        done = bool(found) and g.leave(found[0])
        g.step(60)
        return done

    if 6 not in g.read(us(0x801448D8) + 0xB74, 32):
        if not (press(g, *console, 1) and ride(g) and ride(g) and door(1, 85) and press(g, (3, 155), (0, -1))
                and door(18, 155)):
            return False
    def back():
        for _ in range(5):
            if console[0] in g.reach():
                return True
            ride(g)
        return False

    return back() and press(g, *console, 2) and ride(g) and ride(g) and ride(g) and door(20, 112) \
        and press(g, (36, 140), (0, -1)) and door(33, 141) and back()


BOOST = us(0x801FD288)         # the counter of the black ship's engine, in the low byte


def boost(g):
    """Talk to Momo at the engine just as the counter comes to 100."""
    momo = next((p for p in g.people() if p["talk"] == 0x8000), None)
    if not momo:
        return False
    if g.u8(BOOST) > 99:                     # too late: talking to her starts it again
        g.talk(momo["slot"])
        g.play_on(6000)
    if not g.go((11, 90), (10, 89), (10, 91), (9, 90)):
        return False
    for _ in range(9000):
        if g.u8(BOOST) in (98, 99):
            break
        g.step(2)
    return g.talk(momo["slot"]) and g.play_on(20000)


def chase(g):
    """Run from the monster on the deck: RIGHT, quickly."""
    g.tap("RIGHT", 2, 2)


GAMES[134, 12, 9] = (18,), chase


def hatch(g):
    """Down the ladder in the deck of the black ship; the last scene there starts on the way."""
    if not g.go((45, 41)):
        return False
    g.step(40, "RIGHT", "DOWN")
    g.step(120, "DOWN")
    return g.play_on(30000)


def mirrors(g):
    """The laser room of the colony: turn each mirror until the beam meets the target, then fire."""
    turned = lambda n: (g.u16(us(0x80147A58) + n * 0x98 + 0x6C) >> 9) & 3
    spots = (63, 99), (58, 94), (58, 104)
    now = [turned(n) for n in range(3)]
    wanted = min(((3, 0, 0), (0, 3, 3)), key=lambda w: sum((a - b) % 4 for a, b in zip(w, now)))
    for n, spot in enumerate(spots):
        for _ in range(4):
            if turned(n) == wanted[n]:
                break
            press(g, spot, (-1, 0))
            g.step(60)
            g.play_on(2000)
    return press(g, (62, 94), (0, -1))


def laser(g):
    """Over the broken edge of the colony's roof into the laser room, and the key into its console."""
    if (63, 94) not in g.reach():
        if not g.go((27, 7)):
            return False
        g.step(120, "DOWN", "LEFT")
        g.play_on(3000)
    before = g.flags()
    for _ in range(4):
        if g.lead(5) and press(g, (64, 94), (0, -1), 0) and g.flags() != before:     # only Momo can read it
            return True
        g.go((62, 96))
    return False


def plates(g):
    """The sliding plates below the dish: six rides around the room, the last one to the middle and its switch."""
    from bof3 import WAYS
    # each ride: the way there, which must not touch a plate, and the direction
    rides = ((((9, 191), (9, 175), (11, 175), (11, 176)), (0, 1)), (((9, 191), (9, 189), (10, 189)), (1, 0)),
             (((26, 189), (26, 192), (24, 192), (24, 191)), (0, -1)),
             (((24, 175), (26, 175), (26, 177), (25, 177)), (-1, 0)),
             (((9, 177), (9, 175), (11, 175), (11, 176)), (0, 1)),
             (((9, 192), (9, 187), (9, 183), (10, 183)), (1, 0)),
             (((17, 183),), (-1, 0)))        # and back
    if g.u8(us(0x801F5C18) + 3) == 0x2F:         # the first plate stands at the other end: back with it
        rides = ((((26, 177), (25, 177)), (-1, 0)),) + rides
    for path, way in rides:
        for at in path:
            g.go(at)
        if g.spot() != path[-1] and tuple(map(int, g.spot())) != path[-1]:
            return False
        for _ in range(40):                  # onto the plate; from there it goes by itself
            g.step(4, *WAYS[way])
            if not g.state()["free"]:
                break
        calm = 0                             # hands off: a button pressed on the way starts the next plate
        while calm < 6:
            g.step(8)
            calm = calm + 1 if g.state()["free"] else 0
        g.step(20, *WAYS[way])               # clear of the plate
        g.step(4)
        if path[-1] == (10, 183):            # the switch in the middle opens the door
            g.step(300)
    return True


def dish(g):
    """The dish on the roof: turn it to where the noise stops."""
    from bof3 import WAYS
    if not g.go((10, 9)):
        return False
    g.step(6, *WAYS[(0, -1)])
    g.step(4)
    g.tap("CROSS", 3, 30)
    for _ in range(900):
        s = g.state()
        if s["free"]:
            break
        if s["scene"][3] == 5 and s["scene"][4] < 2:
            g.step(4)
        elif s["scene"][3] == 5 and s["scene"][4] == 2:
            off = ((g.u32(us(0x80147B5C)) & 0xFFF) - 0x4C0 + 0x800) % 0x1000 - 0x800
            if abs(off) <= 0x20:
                g.step(10)
                g.tap("CROSS", 3, 30)
            else:
                g.step(max(2, min(20, abs(off) // 0x20)), "LEFT" if off > 0 else "RIGHT")
        else:
            g.tap("CROSS", 3, 12)
    return g.play_on(20000)


def portal(g, place=1):
    """The travel machine below the radio tower: 0 the colony, 1 the dragon village, 2 the container yard, 3 Wyndia."""
    area = g.state()["area"]
    if not press(g, (20, 86), (-1, 0), place):
        return False
    g.step(60)
    for at in ((13, 88), (12, 88), (11, 88)):
        g.go(at)
        g.step(60)
        g.play_on(20000)
        if g.state()["area"] != area:
            return True
    return False


def off_portal(g):
    """Straight off the machine below the dragon village (turning on it starts it again) and to the cave's way out."""
    if g.spot()[0] < 61:
        g.step(120, "RIGHT", "DOWN")
    g.go((66, 101))
    g.step(20, "RIGHT", "DOWN")
    return g.play_on(30000)


def swap(g, who):
    """The camp menu on the world map: this character in for the third one, wherever the list shows them."""
    for ups in (2, 1, 0, 2, 1, 0):
        if who in g.read(us(0x80144F5A), 3):
            return True
        for name, wait in (("SQUARE", 90), ("RIGHT", 20), ("RIGHT", 20), ("RIGHT", 20), ("CROSS", 60), ("RIGHT", 20),
                           ("CROSS", 60), ("DOWN", 30), ("DOWN", 30), ("CROSS", 30), ("RIGHT", 30),
                           *[("UP", 30)] * ups, ("CROSS", 60)):
            g.tap(name, 3, wait)
        for _ in range(5):
            if g.state()["free"]:
                break
            g.tap("TRIANGLE", 3, 60)
        g.step(120)
    return False


def nina(g):
    return swap(g, 8)


def momo(g):
    return swap(g, 5)


def rei(g):
    return swap(g, 4)


def wall(g):
    """The cracked wall at the end of the factory's first hall: Momo blows it open."""
    g.lead(5)
    return use(g, (5, 13), (-1, 0), "TRIANGLE")


def last_wall(g):
    """The last cracked wall of the factory."""
    door = next((e for e in g.exits() if (63, 5) in e["cells"]), None)
    if door and not {(3, 7), (4, 7)} & g.reach() and not g.leave(door):
        return False
    g.lead(5)
    return use(g, (3, 7), (-1, 0), "TRIANGLE")


def circuits(g):
    """The factory's live circuits: the first lever moves one block, a dash round to the second lifts the other,
    and the way west stays open just long enough. From there a lower room leads to the north side."""
    door = lambda cell: next(e for e in g.exits() if cell in e["cells"])
    reach = g.reach()
    if (84, 31) in reach and (70, 34) not in reach:
        g.heal()                             # an ill companion slows everybody down
        if not g.go((75, 34)):
            return False
        g.step(3, "LEFT", "UP")
        g.step(2)
        g.tap("CROSS", 3, 4)
        if not dash(g, (75, 33), (73, 33), (73, 37), (78, 37), (78, 32), (80, 32), (80, 30), (84, 30), (84, 31)):
            return False
        g.step(3, "LEFT", "UP")
        g.step(2)
        g.tap("CROSS", 3, 10)
        dash(g, (84, 30), (73, 30), (70, 30), (70, 33))
        g.step(60)
    for cell, inside in (((67, 35), (70, 34)), ((78, 59), (77, 60))):
        if (inside in g.reach() or any(c in g.reach() for c in door(cell)["from"])) and not g.leave(door(cell)):
            return False
    return use(g, (93, 16), (-1, 0)) and use(g, (86, 7), (-1, 0))      # the current off, and the way to the console


def console(g):
    """The little robot of the factory. It copies every step the leader makes on the console's platform, so both
    ways are planned together: to each of the three switches, then the leader walks off the platform."""
    ways = {"UP": (0, -1), "RIGHT": (1, 0), "DOWN": (0, 1), "LEFT": (-1, 0)}
    if not g.go((82, 11)):
        return False
    g.step(3, "LEFT", "UP")
    g.step(2)
    g.tap("CROSS", 3, 60)
    for _ in range(40):
        if g.u8(EVENT) == 0x29 and g.u8(EVENT + 1) == 2:
            break
        if g.state()["message"][:2] == [4, 3]:
            g.tap("DOWN", 3, 12)             # Instructions, Activate, Quit
        g.tap("CROSS", 3, 30)
    ground = g.ground()
    ground.live = False                      # the current does not hurt the robot
    robot = lambda: next((round(p["x"]), round(p["y"])) for p in g.people() if p["slot"] == 1)
    ground.shut.discard(robot())
    lead = {}
    for y in range(6, 14):
        for x in range(78, 87):
            lead[x, y] = {c[:2] for c in ground.steps((x, y, 0))} - {(85, 10), (85, 11)}

    def plan(goal):
        start = (tuple(int(c) for c in g.spot()), robot())
        came, queue = {start: None}, [start]
        for a, b in queue:
            if b == goal:
                route, at = [], (a, b)
                while came[at]:
                    key, at = came[at]
                    route.append(key)
                return route[::-1]
            for key, (dx, dy) in ways.items():
                n, m = (a[0] + dx, a[1] + dy), (b[0] + dx, b[1] + dy)
                if n not in lead.get(a, ()):
                    continue
                if not (68 <= m[0] <= 80 and 6 <= m[1] <= 16 and m in {c[:2] for c in ground.steps((*b, 0))}):
                    m = b
                if (n, m) not in came:
                    came[n, m] = key, (a, b)
                    queue.append((n, m))

    for goal, flag in (((73, 13), 99), ((71, 10), 100), ((71, 8), 101)):
        for _ in range(80):
            route = plan(goal)
            if not route:
                break
            x, y = g.spot()
            for _ in range(40):              # one step at a time
                g.step(2, route[0])
                if g.spot() != (x, y):
                    break
            g.step(30)
        g.step(4, "LEFT")
        g.step(8)
        g.tap("TRIANGLE", 3, 90)
        print(f"the robot at {robot()}: switch {flag} is {g.u8(FLAGS + 160 + flag // 8) >> flag % 8 & 1}")
    for _ in range(4):                       # down the stairs: the console lets go
        if not g.u8(FLAGS + 160 + 102 // 8) >> 102 % 8 & 1:
            break
        g.go((87, 10))
        g.play_on(600)
    return True


def dash(g, *corners):
    """Run along these corners without stopping: for ways that stay open only for a moment."""
    from bof3 import WAYS
    for n, (tx, ty) in enumerate(corners):
        last = n + 1 == len(corners)
        for _ in range(300):
            x, y = g.spot()
            dx, dy = tx - x, ty - y
            if abs(dx) + abs(dy) < 0.1 or not last and max(abs(dx), abs(dy)) < 0.45:
                break
            way = ((dx > 0) - (dx < 0), 0) if abs(dx) >= abs(dy) else (0, (dy > 0) - (dy < 0))
            g.step(2, "CIRCLE", *WAYS[way])
            if not g.state()["free"]:
                return False
    return True


def into_desert(g):
    """Off the edge of the camp, and yes to its question."""
    g.answers = [0]
    g.go((3, 28))
    for _ in range(20):
        if g.u16(us(0x80143F00)) != 193 or not g.state()["free"]:
            break
        g.step(16, "CIRCLE", "LEFT", "UP")
    g.play_on(3000)
    return g.u16(us(0x80143F00)) == 189


def desert(g):
    """The Desert of Death by the directions of the camp's guide: north until the Evening Star stands due west, east
    until it is gone from the sky, then north to the end. Where the star stands is worked out as the game draws it."""
    lead = us(0x80145E90)
    signed = lambda v: v - 0x10000 if v & 0x8000 else v
    legs = [(2, lambda x, y: signed(y) <= 0x1480),       # directly to the west: no shift to either side
            (6, lambda x, y: (x - 0xF00) // 25 + 8 + (0x1400 - y) ** 2 // 98304 >= 0x5A),      # below the horizon
            (2, lambda x, y: False)]
    leg, begun = 0, g.frame
    x, y = g.u16(lead + 0x36), g.u16(lead + 0x3A)
    if y <= 0x1480:                                      # on the way already
        leg = 2 if legs[1][1](x, y) else 1
    while g.frame < begun + 200000:
        area = g.u16(us(0x80143F00))
        if area == 125:                                  # monsters: fight, then off the field again
            if g.state()["free"]:
                g.step(60, "CIRCLE", "LEFT", "UP")
            elif g.u16(us(0x80143B90)) == 1:
                g.step(20)                               # loading
            elif g.state()["mode"] == "battle":
                g.fight()
            else:
                g.tap("CROSS", 3, 7)
            continue
        if area != 189:
            break
        if g.u16(us(0x80143B90)) != 2 or g.u8(us(0x80143BB0)):   # a message: night falls, the water is gone
            g.tap("CROSS", 3, 20)
            continue
        now = g.u16(lead + 0x36), g.u16(lead + 0x3A)
        if legs[leg][1](*now):
            print(f"desert: leg {leg + 1} ends at {now[0]:x},{now[1]:x}")
            leg += 1
        turn = legs[leg][0] - g.u8(lead + 8) & 15
        if turn:
            before = g.u8(lead + 8)
            for _ in range(20):
                g.step(2, "RIGHT" if turn < 8 else "LEFT")
                if g.u8(lead + 8) != before:
                    break
            g.step(20)
            continue
        near = leg < 2 and legs[leg][1](now[0] + 15 * (leg == 1), now[1] - 15 * (leg == 0))
        g.step(40 if near or leg == 2 and now[1] < 0x1130 else 240, "UP")
        if g.cheat:
            g.heal()
            g.w8(us(0x80144F57), 0xF0)                       # the water: without it the party's top health shrinks
    return g.play_on(30000)


def rakda(g):
    """The camp in the desert with everybody starving: Ryu's sword and the animal."""
    g.lead(7)
    return use(g, (24, 30), (1, 0), "TRIANGLE")


def doors(g, *cells):
    """Through these doors, one after another."""
    for cell in cells:
        door = next((e for e in g.exits() if cell in e["cells"]), None)
        for _ in range(20):                      # a beam or a trap may push the party back: on again
            if not door or g.leave(door):
                break
            g.play_on(600)
            if g.cheat:
                g.heal()
        else:
            door = None
        if not door:
            print(f"no way through the door {cell} from {g.spot()} in area {g.u16(us(0x80143F00))}")
            return False
    return True


def computer(g):
    """The old city: over the roofs to the computer that unlocks the station."""
    if g.u16(us(0x80143F00)) == 148:
        if g.spot()[0] > 100 and g.spot()[1] > 45:
            doors(g, (106, 64))
        doors(g, (41, 49))
    return doors(g, (20, 12), (101, 50), (62, 11), (21, 16)) and press(g, (104, 9), (-1, 0), 0)


def platform(g):
    """The old city: down from the roofs, the terminal in the station opens its door, then onto the platform."""
    x, y = g.spot()
    if x > 100 and y < 20:
        doors(g, (116, 9))
    if g.spot()[0] < 60 and (19, 28) not in g.reach():
        doors(g, (19, 44))
    if g.spot()[0] > 100:
        if (115, 54) not in g.reach() and (114, 54) not in g.reach() or g.go((107, 60)):
            press(g, (107, 60), (0, -1), 0)
        doors(g, (116, 54))
    g.go((19, 28))
    return g.play_on(12000)


def lifts(g):
    """The space station: down to the maintenance deck, over it, and up again to the workers' area."""
    if (35, 14) in g.reach():
        press(g, (35, 14), (0, -1), 1)
    if (18, 151) in g.reach():
        press(g, (18, 151), (-1, 0), 0)
    return doors(g, (8, 37))


def release(g):
    """The space station: the left one of the two terminals up the stairs opens the main entrance."""
    if (20, 4) not in g.reach():
        for way in (((152, 14),), ((69, 3), (152, 14)), ((10, 29), (69, 3), (152, 14))):
            if any((e["from"] and set(map(tuple, e["from"])) & g.reach()) for e in g.exits() if way[0] in e["cells"]):
                doors(g, *way)
                break
    return press(g, (20, 4), (-1, 0), 0)


def sparks(g):
    """The space station: straight over the sparking floor, which only hurts, and onto the lift behind it."""
    if (34, 144) not in g.reach():
        for way in (((28, 157),), ((30, 2),), ((13, 157), (30, 2)), ((14, 129), (30, 2))):
            if any(set(map(tuple, e["from"])) & g.reach() for e in g.exits() if way[0] in e["cells"]) and way[0] != (28, 157):
                doors(g, *way)
                break
    if not g.go((34, 144)):
        return False
    g.step(24, "LEFT", "UP")
    for _ in range(40):                          # may we really go in? The first answer is yes
        if g.u8(EVENT + 1) == 0x35:
            break
        g.tap("CROSS", 3, 30)
    for _ in range(60):
        if g.spot()[0] <= 19 or g.spot()[1] < 130:
            break
        g.heal()
        g.step(16, "LEFT", "UP")
    g.step(120)
    return g.play_on(3000)


def shell_lifts(g):
    """The space station: up by one lift behind the sparks and down by the other, to the hall's upper door."""
    if (26, 88) in g.reach():
        doors(g, (32, 106), (19, 7), (30, 66))
    if (13, 88) in g.reach():
        press(g, (13, 88), (0, -1), 0)
    return doors(g, (1, 143))


def sleep_gas(g):
    """The space station: look through the glass, then switch the gas off at the console."""
    if g.u16(us(0x80143F00)) != 197 and not doors(g, (2, 4)):
        return False
    if not g.go((5, 122)):                       # the talk at the glass stops the party once
        g.play_on(4000)
    return press(g, (4, 122), (0, -1), 0)


def shells(g):
    """The space station: take the card key in the chimera's hall and ride its lift to the chest with the shells."""
    if g.u16(us(0x80143F00)) != 197 and not doors(g, (1, 143)):
        return False
    press(g, (9, 114), (-1, 0), 0)               # the card key on the floor
    if not g.go((4, 116)):
        return False
    g.step(20, "UP", "RIGHT")                    # onto the lift
    g.step(300)
    g.play_on(3000)
    return doors(g, (5, 72)) and press(g, (36, 45), (0, -1), 0)


def shells_back(g):
    """The space station: all the way back from the chest to the deck with the coloured paths."""
    if (30, 42) in g.reach() or (36, 45) in g.reach():
        doors(g, (31, 40))
        press(g, (3, 60), (0, -1), 0)            # the console calls the lift and rides it
    if (13, 114) in g.reach():
        doors(g, (14, 113))
    if (10, 146) in g.reach() and g.go((10, 146)):
        g.step(20, "UP", "RIGHT")                # this one is down here: just step on it
        g.step(400)
        g.play_on(3000)
    if (16, 90) in g.reach():
        doors(g, (15, 95), (36, 78), (29, 7))
        press(g, (26, 88), (0, -1), 0)
    return doors(g, (28, 157), (44, 2))


def rei_and_momo(g):
    """The space station's safe room: Rei in at the book for the one who is neither Ryu nor Momo, and the HE shells for Momo."""
    if (98, 28) not in g.reach() and not doors(g, (10, 29), (69, 3), (147, 36)):
        return False
    for _ in range(3):
        party = set(g.read(us(0x80144F5A), 3))
        if 4 in party:
            break
        seat = 1 if g.u8(us(0x80144F5B)) != 5 else 2
        rei = (not party & {1, 8}) + (2 not in party)     # his row among those who rest: Nina, Garr, Rei, Momo, Peco
        move = ["DOWN"] * (rei - seat) or ["UP"] * (seat - rei)      # that list starts in the row of the seat
        g.go((98, 28))
        g.step(6, "RIGHT", "DOWN")
        g.step(2)
        for _ in range(6):                       # talk until the question stands there
            g.tap("CROSS", 3, 60)
            if g.state()["message"][:2] == [4, 3]:
                break
        for name in ("CROSS", *["DOWN"] * seat, "CROSS", "RIGHT", *move, "CROSS"):
            g.tap(name, 3, 240)
        for _ in range(6):
            if g.state()["free"]:
                break
            g.tap("TRIANGLE", 3, 90)
    if not {4, 5} <= set(g.read(us(0x80144F5A), 3)):
        return False
    if g.u8(us(0x80144CAA)) != 75:                   # the menu: Equip, Opti, the third one
        for name, wait in (("SQUARE", 120), ("RIGHT", 30), ("RIGHT", 30), ("CROSS", 60), ("RIGHT", 30), ("CROSS", 60),
                           *[("DOWN", 30)] * list(g.read(us(0x80144F5A), 3)).index(5), ("CROSS", 60)):
            g.tap(name, 3, wait)
        for _ in range(6):
            if g.state()["free"]:
                break
            g.tap("TRIANGLE", 3, 60)
    return g.u8(us(0x80144CAA)) == 75


def vines(g):
    """The space station's garden: Momo shoots the vines away with the HE shells."""
    if (109, 41) in g.reach():
        doors(g, (109, 42), (135, 37), (75, 11))
    if g.u16(us(0x80143F00)) == 168:
        doors(g, (6, 37))
    if (22, 8) in g.reach():
        doors(g, (1, 11), (24, 37))
    g.lead(5)
    return use(g, (6, 33), (-1, 0), "TRIANGLE")  # from a few steps away: close by the plant bites


def garden(g):
    """The space station's garden: Rei opens the locked door, then on through the house to the other half."""
    if (3, 33) in g.reach():
        doors(g, (1, 33))
    if (28, 74) in g.reach():
        g.lead(4)
        press(g, (28, 74), (0, -1), 0)
        doors(g, (28, 73))
    if (44, 14) in g.reach():
        doors(g, (44, 15))
    return doors(g, (1, 75))


def pray(g):
    """Ryu's dream: "Bow down and pray before me": close the words, then touch nothing until the light moves."""
    if not g.go((62, 50)):
        return False
    g.step(3, "RIGHT", "DOWN")
    g.step(2)
    for _ in range(300):                         # step 12 of the scene counts to 450 without a button
        step = g.u8(EVENT + 1)
        if step == 12:
            g.until(lambda: g.u8(EVENT + 1) != 12, 1200)
            return g.play_on(3000)
        if g.state()["message"][:2] in ([3, 0], [2, 0]) or not g.u8(EVENT):
            g.tap("CROSS", 2, 20)
        else:
            g.step(4)
    return False


def out_of_eden(g):
    """The space station: up from Eden, back through the garden and to the terminal by the green path."""
    if (37, 54) in g.reach() and g.go((37, 54)):
        g.step(12, "LEFT", "UP")                 # the lift goes by itself
        g.step(200)
        g.play_on(1500)
    if g.u16(us(0x80143F00)) == 172:
        doors(g, (33, 5), (12, 73), (58, 15), (62, 95), (8, 44), (31, 41), (24, 8))
    if (12, 29) in g.reach():                    # the right one of the terminals upstairs: the laser lock
        doors(g, (10, 29), (69, 3), (152, 14))
        press(g, (20, 7), (-1, 0), 0)
        doors(g, (25, 3), (135, 37), (75, 11))
    for cell in ((9, 24), (20, 24), (20, 37)):   # the terminal is below the balcony: round through the hall
        g.go(cell)
    return press(g, (17, 35), (-1, 0), 0)


def locks(g):
    """The rooms before Myria's sanctum: the short way through, to the ladder down."""
    if (48, 61) in g.reach() and g.u16(us(0x80143F00)) == 157:
        doors(g, (48, 60))
    if g.u16(us(0x80143F00)) == 158:
        doors(g, (2, 16))
    return doors(g, (34, 50), (12, 17), (36, 34), (4, 14), (25, 26), (69, 9))
