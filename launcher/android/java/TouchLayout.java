package org.breathoffire3.companion;

/**
 * Where the touch buttons sit and which finger presses what. No Android classes, so tests/TouchLayoutTest.java runs on
 * any JVM. Positions are button centres in dp, measured from the safe area's edges (cutouts and system bars excluded).
 */
final class TouchLayout {
    static final int PAD = 0, A = 1, B = 2, X = 3, Y = 4, L = 5, R = 6, START = 7, FAST = 8, SYSTEM = 9, COUNT = 10;
    /** What src/bof3_touch.cpp takes: one bit for each, not the PlayStation's own. */
    static final int B_A = 1, B_B = 2, B_X = 4, B_Y = 8, B_L = 16, B_R = 32, B_START = 64, B_SELECT = 128, UP = 256, RIGHT = 512, DOWN = 1024, LEFT = 2048;
    static final int UNKNOWN = 0, FIELD = 1, DIALOGUE = 2, MENU = 3, BATTLE = 4, PANEL = 5, STATES = 6, WORLD = 7, STATE_COUNT = 8;
    /** The Running option: hold the button to run, or always running with it held to walk. */
    static final int RUN_HOLD = 1, RUN_ALWAYS = 2;
    static final int LANDSCAPE = 0, PORTRAIT = 1, TABLET = 2;
    static final String[] FORM_KEYS = {"landscape", "portrait", "tablet"};
    static final String[] NAMES = {"Direction pad", "Confirm", "Cancel", "Menu", "Action", "Next leader", "Look around", "Start",
            "Fast forward", "System"};

    static final class Item {
        final int id;
        float w, h;            // dp at scale 1
        float x, y;            // dp from the anchored edges
        boolean right, bottom, centre;
        float scale = 1;
        boolean hidden;
        float cx, cy, hw, hh;  // px, after place()
        Item(int id) { this.id = id; }
        void set(float w, float h, float x, float y, boolean right, boolean bottom, boolean centre) {
            this.w = w; this.h = h; this.x = x; this.y = y; this.right = right; this.bottom = bottom; this.centre = centre;
            scale = 1; hidden = false;
        }
    }

    final Item[] items = new Item[COUNT];
    int form;
    boolean mirrored;
    float userScale = 1;
    /** The settings of the game are open and every line of them can be tapped: sideways the buttons would only lie on top of them. */
    boolean away;
    /** What square does in the menu that is open. In most menus it does nothing, and then it is not there. */
    static final int NOTHING = 0, TAKES_OFF = 1, KEEPS = 2;
    int square;
    private float density = 1, left, top, right, bottom;

    TouchLayout() { for (int i = 0; i < COUNT; i++) items[i] = new Item(i); }

    static int formFor(float widthDp, float heightDp) {
        if (heightDp > widthDp) return PORTRAIT;
        return Math.min(widthDp, heightDp) >= 600 ? TABLET : LANDSCAPE;
    }

    void defaults(int form) {
        this.form = form;
        if (form == PORTRAIT) {
            items[PAD].set(140, 140, 92, 176, false, true, false);
            items[A].set(78, 78, 60, 176, true, true, false);
            items[B].set(62, 62, 142, 138, true, true, false);
            items[Y].set(58, 58, 142, 214, true, true, false);
            items[X].set(58, 58, 60, 262, true, true, false);
            items[L].set(64, 42, 52, 330, false, true, false);
            items[START].set(58, 42, 124, 330, false, true, false);
            items[FAST].set(58, 42, 124, 330, true, true, false);
            items[R].set(64, 42, 52, 330, true, true, false);
            items[SYSTEM].set(64, 34, 0, 40, false, true, true);
            return;
        }
        final float lift = form == TABLET ? 12 : 0, k = form == TABLET ? 1.2f : 1;
        items[PAD].set(136 * k, 136 * k, 88 * k, 88 * k + lift, false, true, false);
        items[A].set(76 * k, 76 * k, 58 * k, 76 * k + lift, true, true, false);
        items[B].set(60 * k, 60 * k, 140 * k, 52 * k + lift, true, true, false);
        items[Y].set(56 * k, 56 * k, 132 * k, 126 * k + lift, true, true, false);
        items[X].set(56 * k, 56 * k, 58 * k, 154 * k + lift, true, true, false);
        items[L].set(64 * k, 40 * k, 48 * k, 34 * k, false, false, false);
        items[START].set(56 * k, 40 * k, 120 * k, 34 * k, false, false, false);
        items[R].set(64 * k, 40 * k, 48 * k, 34 * k, true, false, false);
        items[FAST].set(56 * k, 40 * k, 120 * k, 34 * k, true, false, false);
        items[SYSTEM].set(56 * k, 30 * k, 0, 22 * k, false, false, true);
    }

    /** Turns dp positions into pixels inside the safe area. */
    void place(float density, float left, float top, float right, float bottom) {
        this.density = density; this.left = left; this.top = top; this.right = right; this.bottom = bottom;
        final float heightDp = (bottom - top) / density, widthDp = (right - left) / density;
        final float fit = form == PORTRAIT ? Math.min(1, Math.min(heightDp / 700, widthDp / 340)) : Math.min(1, heightDp / 330);
        for (Item i : items) {
            final float s = density * fit;
            i.hw = i.w * i.scale * userScale * s / 2; i.hh = i.h * i.scale * userScale * s / 2;
            final boolean fromRight = i.right != mirrored;
            i.cx = i.centre ? (left + right) / 2 + (mirrored ? -i.x : i.x) * s : fromRight ? right - i.x * s : left + i.x * s;
            i.cy = i.bottom ? bottom - i.y * s : top + i.y * s;
            i.cx = clamp(i.cx, left + i.hw, right - i.hw); i.cy = clamp(i.cy, top + i.hh, bottom - i.hh);
        }
    }

    /** The editor's drag: a new centre in pixels, stored back as dp from the same edges, snapped to 4 dp. */
    void moveTo(Item i, float px, float py) {
        final float heightDp = (bottom - top) / density, widthDp = (right - left) / density;
        final float fit = form == PORTRAIT ? Math.min(1, Math.min(heightDp / 700, widthDp / 340)) : Math.min(1, heightDp / 330);
        final float s = density * fit;
        px = clamp(px, left + i.hw, right - i.hw); py = clamp(py, top + i.hh, bottom - i.hh);
        final boolean fromRight = i.right != mirrored;
        float x = i.centre ? (px - (left + right) / 2) / s * (mirrored ? -1 : 1) : fromRight ? (right - px) / s : (px - left) / s;
        float y = i.bottom ? (bottom - py) / s : (py - top) / s;
        i.x = Math.round(x / 4) * 4; i.y = Math.round(y / 4) * 4;
        place(density, left, top, right, bottom);
    }

    static float clamp(float v, float lo, float hi) { return hi < lo ? (lo + hi) / 2 : Math.max(lo, Math.min(hi, v)); }

    /** Buttons that do something right now. Unknown screens (title, movies, small games) keep every button. */
    static boolean shownIn(int id, int state) {
        switch (state) {
            case DIALOGUE: return id == PAD || id == A || id == B || id == FAST || id == SYSTEM;
            case MENU: return id != X && id != Y && id != START && id != FAST;     // X: see shows()
            case BATTLE: return id != X && id != Y;
            case PANEL: return id == PAD || id == A || id == B || id == L || id == R;      // L and R turn the pages
            case STATES: return id == PAD || id == A || id == B || id == L || id == R || id == X;      // X saves
            default: return true;
        }
    }

    boolean shows(int id, int state) { return !away && (shownIn(id, state) || id == X && square != NOTHING && (state == MENU || state == BATTLE)); }
    /** The same as label(), with the word for what square does right now. */
    String word(int id, int state, int run) {
        return id == X && square != NOTHING && (state == MENU || state == BATTLE) ? square == KEEPS ? "Save" : "Remove" : label(id, state, run);
    }

    static boolean walking(int state) { return state == FIELD || state == WORLD; }
    static boolean ownPanel(int state) { return state == PANEL || state == STATES; }

    /** The word on a button; empty for its icon alone. Where the screen is not known, a button shows the PlayStation's sign. */
    static String label(int id, int state, int run) {
        switch (id) {
            case A: return state == UNKNOWN ? "" : state == DIALOGUE ? "OK" : state == FIELD ? "Talk" : state == WORLD ? "Enter" : state == STATES ? "Load" : "Select";
            case B: return state == UNKNOWN ? "" : !walking(state) ? "Back" : run == RUN_ALWAYS ? "Walk" : "Run";
            case X: return walking(state) ? "Menu" : state == STATES ? "Save" : "";
            case Y: return state == FIELD ? "Action" : state == WORLD ? "About" : "";
            case L: return ownPanel(state) ? "Page" : walking(state) ? "" : "L1";
            case R: return ownPanel(state) ? "Page" : walking(state) ? "" : "R1";
            case START: return state == WORLD ? "Camp" : state == FIELD ? "" : state == BATTLE ? "SELECT" : "START";
            default: return "";
        }
    }

    /** The PlayStation's button behind it. The four signs are drawn: "cross", "circle", "square" and "triangle". */
    static String letters(int id, int state) {
        switch (id) {
            case A: return "cross"; case B: return walking(state) ? "circle" : "triangle"; case X: return "square"; case Y: return walking(state) ? "triangle" : "circle";
            case L: return "L1"; case R: return "R1"; case START: return state == BATTLE ? "SELECT" : "START"; default: return "";
        }
    }

    /** In a battle, Select puts the windows away for a look; Start does nothing there. */
    static int bits(int id, int state) {
        switch (id) {
            case A: return B_A; case B: return B_B; case X: return B_X; case Y: return B_Y;
            case L: return B_L; case R: return B_R; case START: return state == BATTLE ? B_SELECT : B_START; default: return 0;
        }
    }

    static boolean isFace(int id) { return id == A || id == B || id == X || id == Y; }

    /** The button under a finger: up to 12 dp outside the drawing, never smaller than 48 dp, nearest centre on a tie. */
    Item hit(float px, float py, int state) {
        Item best = null; float bestD = Float.MAX_VALUE;
        final float reach = 12 * density, min = 24 * density;
        for (Item i : items) {
            if (i.id == PAD || i.hidden || !shows(i.id, state)) continue;
            final float dx = Math.abs(px - i.cx), dy = Math.abs(py - i.cy);
            if (dx > Math.max(min, i.hw + reach) || dy > Math.max(min, i.hh + reach)) continue;
            final float nx = dx / i.hw, ny = dy / i.hh, d = nx * nx + ny * ny;
            if (d < bestD) { bestD = d; best = i; }
        }
        return best;
    }

    /** Where a new thumb starts the floating pad: its own side, below the top quarter. In portrait, only the deck. */
    boolean inPadZone(float px, float py, float deckTop, int state) {
        if (away) return false;
        final Item p = items[PAD];
        if (Math.abs(px - p.cx) <= p.hw * 1.15f && Math.abs(py - p.cy) <= p.hh * 1.15f) return true;
        if (form != PORTRAIT && ownPanel(state)) return false;       // the settings lie there, and their lines can be tapped
        final float w = right - left, h = bottom - top;
        final boolean onRight = p.right != mirrored;
        final float side = onRight ? right - px : px - left;
        if (form == PORTRAIT) return side >= 0 && side < w * 0.5f && py > Math.max(deckTop, p.cy - p.hh * 1.8f);
        return side >= -left && side < w * 0.36f && py > top + h * 0.28f;
    }

    /** On the pad as it is drawn: there it stays where it is, so that its arrows can be tapped. Beside it, it comes to the thumb. */
    boolean onPad(float px, float py) { final Item p = items[PAD]; return Math.hypot(px - p.cx, py - p.cy) <= p.hw * 1.05f; }

    /** A floating centre that always leaves the thumb room to push in every direction. */
    float padX(float px, float room) { return clamp(px, left + room, right - room); }
    float padY(float py, float room) { return clamp(py, top + room, bottom - room); }

    /** Four directions for menus, eight for walking: these maps are seen from a corner. 8 degrees of resistance at the borders. */
    static int direction(float dx, float dy, float dead, int current, boolean eight) {
        if (dx * dx + dy * dy < dead * dead) return 0;
        final double angle = Math.toDegrees(Math.atan2(dy, dx));   // 0 right, 90 down
        final int[] dirs = {RIGHT, RIGHT | DOWN, DOWN, DOWN | LEFT, LEFT, LEFT | UP, UP, UP | RIGHT};
        final int step = eight ? 1 : 2;
        int best = 0; double bestGap = 999, currentGap = 999;
        for (int k = 0; k < 8; k += step) {
            double gap = Math.abs(angle - k * 45) % 360; if (gap > 180) gap = 360 - gap;
            if (dirs[k] == current) currentGap = gap;
            if (gap < bestGap) { bestGap = gap; best = dirs[k]; }
        }
        return current != 0 && currentGap <= (eight ? 22.5 : 45) + 8 ? current : best;
    }

    String encode() {
        final StringBuilder s = new StringBuilder("1");
        for (Item i : items) s.append(';').append(i.x).append(',').append(i.y).append(',').append(i.scale).append(',').append(i.hidden ? 1 : 0);
        return s.toString();
    }

    /** False, with the defaults kept, for anything that is not a complete saved layout. */
    boolean decode(String text) {
        if (text == null) return false;
        final String[] parts = text.split(";");
        if (parts.length != COUNT + 1 || !parts[0].equals("1")) return false;
        final float[][] v = new float[COUNT][4];
        try {
            for (int k = 0; k < COUNT; k++) {
                final String[] f = parts[k + 1].split(",");
                if (f.length != 4) return false;
                for (int j = 0; j < 4; j++) { v[k][j] = Float.parseFloat(f[j]); if (Float.isNaN(v[k][j]) || Math.abs(v[k][j]) > 4000) return false; }
            }
        } catch (NumberFormatException e) { return false; }
        for (int k = 0; k < COUNT; k++) {
            items[k].x = v[k][0]; items[k].y = v[k][1]; items[k].scale = clamp(v[k][2], 0.7f, 1.6f);
            items[k].hidden = v[k][3] != 0 && canHide(k);
        }
        return true;
    }

    static boolean canHide(int id) { return id != PAD && id != A && id != SYSTEM; }
}
