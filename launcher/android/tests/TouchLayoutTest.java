package org.breathoffire3.companion;

/** java -ea, no framework: every size a phone or tablet can be, plus the pad's directions and the saved format. */
public final class TouchLayoutTest {
    static int checks;
    static void check(boolean ok, String what) { checks++; if (!ok) throw new AssertionError(what); }
    public static void main(String[] a) {
        final int[][] sizes = {{640, 320}, {800, 360}, {915, 412}, {960, 432}, {1280, 800}, {1024, 768}, {320, 568}, {360, 800}, {412, 915}, {600, 960}};
        for (int[] z : sizes) for (int flip = 0; flip < 2; flip++) for (float size : new float[] {0.8f, 1, 1.3f}) {
            final TouchLayout t = new TouchLayout(); final int form = TouchLayout.formFor(z[0], z[1]); final String at = z[0] + "x" + z[1] + " size " + size;
            t.defaults(form); t.mirrored = flip == 1; t.userScale = size; t.place(1, 12, 2, z[0] - 12, z[1] - 10);
            for (TouchLayout.Item i : t.items) {
                check(i.cx - i.hw >= 11.9f && i.cx + i.hw <= z[0] - 11.9f && i.cy - i.hh >= 1.9f && i.cy + i.hh <= z[1] - 9.9f, at + ": " + TouchLayout.NAMES[i.id] + " leaves the screen");
                if (i.id != TouchLayout.PAD) check(t.hit(i.cx, i.cy, TouchLayout.UNKNOWN) == i, at + ": the middle of " + TouchLayout.NAMES[i.id] + " is another button");
                if (size > 1) continue;
                for (TouchLayout.Item j : t.items) if (j.id > i.id)
                    check(Math.abs(i.cx - j.cx) >= i.hw + j.hw - 0.5f || Math.abs(i.cy - j.cy) >= i.hh + j.hh - 0.5f, at + ": " + TouchLayout.NAMES[i.id] + " overlaps " + TouchLayout.NAMES[j.id]);
            }
            final TouchLayout.Item p = t.items[TouchLayout.PAD];
            for (int k = 0; k < 4; k++) check(t.onPad(p.cx + (k == 0 ? 1 : k == 1 ? -1 : 0) * p.hw * 0.7f, p.cy + (k == 2 ? 1 : k == 3 ? -1 : 0) * p.hh * 0.7f), at + ": an arrow of the pad can be tapped");
            check(!t.onPad(p.cx + p.hw * 1.1f, p.cy) && t.inPadZone(p.cx + p.hw * 1.1f, p.cy, 0, TouchLayout.FIELD), at + ": beside the pad it comes to the thumb");
            if (form != TouchLayout.PORTRAIT) for (int s : new int[] {TouchLayout.PANEL, TouchLayout.STATES})
                check(!t.inPadZone(z[0] * 0.3f, z[1] * 0.35f, 0, s) && t.inPadZone(p.cx, p.cy, 0, s), at + ": a line of the settings can be tapped at the left");
            t.away = true;
            for (TouchLayout.Item i : t.items) check(!t.shows(i.id, TouchLayout.PANEL) && t.hit(i.cx, i.cy, TouchLayout.PANEL) == null && !t.inPadZone(i.cx, i.cy, 0, TouchLayout.PANEL), at + ": the settings have the screen to themselves");
            t.away = false;
            final String saved = t.encode(); final TouchLayout u = new TouchLayout(); u.defaults(form); check(u.decode(saved) && u.encode().equals(saved), "round trip");
            final TouchLayout.Item b = t.items[TouchLayout.B]; final float bx = b.cx - 30, by = b.cy - 20; t.moveTo(b, bx, by);
            check(Math.abs(b.cx - bx) <= 2.6f && Math.abs(b.cy - by) <= 2.6f, at + ": a dragged button lands where it was dropped");
        }
        final TouchLayout t = new TouchLayout(); t.defaults(0);
        for (String bad : new String[] {null, "", "1", "2;0,0,1,0", "1;a,b,c,d", t.encode().replace("1.0", "NaN")}) check(!t.decode(bad), "accepted a broken layout: " + bad);
        check(TouchLayout.direction(50, 5, 10, 0, false) == TouchLayout.RIGHT && TouchLayout.direction(-50, 5, 10, 0, false) == TouchLayout.LEFT, "left and right");
        check(TouchLayout.direction(5, 50, 10, 0, false) == TouchLayout.DOWN && TouchLayout.direction(5, -50, 10, 0, false) == TouchLayout.UP, "up and down");
        check(TouchLayout.direction(3, 3, 10, TouchLayout.UP, false) == 0, "dead zone");
        check(TouchLayout.direction(50, 55, 10, TouchLayout.RIGHT, false) == TouchLayout.RIGHT && TouchLayout.direction(50, 80, 10, TouchLayout.RIGHT, false) == TouchLayout.DOWN, "resistance at the border");
        check(TouchLayout.direction(50, 48, 10, 0, true) == (TouchLayout.RIGHT | TouchLayout.DOWN) && TouchLayout.direction(-50, -48, 10, 0, true) == (TouchLayout.LEFT | TouchLayout.UP), "walking goes diagonally");
        check(TouchLayout.direction(50, 25, 10, TouchLayout.RIGHT, true) == TouchLayout.RIGHT && TouchLayout.direction(50, 35, 10, TouchLayout.RIGHT, true) == (TouchLayout.RIGHT | TouchLayout.DOWN), "resistance between eight");
        check(Integer.bitCount(TouchLayout.direction(50, 48, 10, TouchLayout.RIGHT | TouchLayout.DOWN, false)) == 1, "a menu takes one direction even after walking diagonally");
        for (int id = 0; id < TouchLayout.COUNT; id++) {
            check(TouchLayout.shownIn(id, TouchLayout.UNKNOWN) && TouchLayout.shownIn(id, TouchLayout.FIELD), "every button where the screen is not known, and on the field");
            for (int s = 0; s <= TouchLayout.WORLD; s++) for (int run = 0; run < 3; run++)
                check(!TouchLayout.isFace(id) || !TouchLayout.shownIn(id, s) || !TouchLayout.label(id, s, run).isEmpty() || !TouchLayout.letters(id, s).isEmpty(), "a face button without word or sign");
        }
        for (int s = 0; s <= TouchLayout.WORLD; s++) check(TouchLayout.shownIn(TouchLayout.PAD, s) && TouchLayout.shownIn(TouchLayout.A, s) && TouchLayout.shownIn(TouchLayout.B, s), "pad, A and B on every screen");
        check(TouchLayout.shownIn(TouchLayout.X, TouchLayout.STATES) && !TouchLayout.shownIn(TouchLayout.X, TouchLayout.PANEL) && !TouchLayout.shownIn(TouchLayout.SYSTEM, TouchLayout.PANEL) && !TouchLayout.shownIn(TouchLayout.Y, TouchLayout.BATTLE), "buttons per screen");
        for (int s : new int[] {TouchLayout.MENU, TouchLayout.BATTLE}) {
            t.place(1, 0, 0, 800, 360); t.square = TouchLayout.NOTHING;
            final TouchLayout.Item x = t.items[TouchLayout.X];
            check(!t.shows(TouchLayout.X, s) && t.hit(x.cx, x.cy, s) != x, "square is away where it does nothing");
            t.square = TouchLayout.TAKES_OFF; check(t.shows(TouchLayout.X, s) && t.hit(x.cx, x.cy, s) == x && t.word(TouchLayout.X, s, 1).equals("Remove"), "square takes off");
            t.square = TouchLayout.KEEPS; check(t.shows(TouchLayout.X, s) && t.word(TouchLayout.X, s, 1).equals("Save"), "square keeps a splice");
            check(!t.shows(TouchLayout.X, TouchLayout.DIALOGUE) && t.word(TouchLayout.X, TouchLayout.FIELD, 1).equals("Menu"), "elsewhere square stays what it is");
        }
        check(TouchLayout.shownIn(TouchLayout.L, TouchLayout.STATES) && TouchLayout.label(TouchLayout.R, TouchLayout.STATES, 1).equals("Page") && TouchLayout.label(TouchLayout.X, TouchLayout.STATES, 1).equals("Save"), "the saves are a page of the settings, with a button to save");
        check(TouchLayout.label(TouchLayout.B, TouchLayout.FIELD, TouchLayout.RUN_HOLD).equals("Run") && TouchLayout.label(TouchLayout.B, TouchLayout.WORLD, TouchLayout.RUN_ALWAYS).equals("Walk"), "B says what the Running option makes it do");
        check(TouchLayout.bits(TouchLayout.START, TouchLayout.BATTLE) == TouchLayout.B_SELECT && TouchLayout.bits(TouchLayout.START, TouchLayout.UNKNOWN) == TouchLayout.B_START, "Select in a battle, Start everywhere else");
        System.out.println("TouchLayout: " + checks + " checks passed");
    }
}
