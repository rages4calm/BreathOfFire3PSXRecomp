package org.breathoffire3.companion;

import android.annotation.SuppressLint;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.Build;
import android.os.SystemClock;
import android.util.SparseArray;
import android.view.HapticFeedbackConstants;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import org.libsdl.app.SDLActivity;

/**
 * Breath of Fire III's touch controls: one view, drawn with vectors in the colours of the logo (its water in a
 * gold rim, its red for the main button and for whatever is pressed). All art here is original.
 *
 * Every finger is tracked on its own. Face buttons can be slid between. The direction pad appears under the thumb. A tap
 * on the picture itself goes to the game as a click: its hand goes there and confirms, the page of a text turns,
 * and on a map the party walks towards a finger that stays down (src/bof3_mouse.cpp). Labels and the buttons shown follow
 * what the player is doing (src/bof3_touch.cpp).
 */
@SuppressLint("ViewConstructor")
final class TouchOverlay extends View {
    private static final int NAVY = 0xFF0F2B3A, EDGE = 0xFF041018, EMBER = 0xFF9C2A1A, EMBER_LIT = 0xFFE8432A, BLUE = 0xFF175A70, STEEL = 0xFFD9B565,
            STEEL_DARK = 0xFF7D5F2C, LIT = 0xFFFFE2A6, WHITE = 0xFFF3F6F4, SILVER = 0xFFA5BFC9, GLOW = 0xFF5FD3EA;
    private static final int LIGHT = 1, FULL = 2;
    private static final int LABEL_BOTH = 0, LABEL_ICON = 1, LABEL_SIGNS = 2;

    private final GameActivity game;
    private final SharedPreferences prefs;
    private final TouchLayout layout = new TouchLayout();
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), stroke = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF();
    private final float dp;

    private static final class Finger { int id; TouchLayout.Item item; boolean pad, picture, row; float x, y, startX, startY; int device; }
    private final SparseArray<Finger> fingers = new SparseArray<>();
    private final float[] press = new float[TouchLayout.COUNT];      // 0 idle .. 1 pressed, for drawing only
    private final float[] shown = new float[TouchLayout.COUNT];      // 0 gone .. 1 there
    private final boolean[] held = new boolean[TouchLayout.COUNT];
    private int sent, padDir, state, run;      // state and run: what the game last said (nativeState)
    private boolean ready, running, controller, turbo, turboHeld;
    private float padCx, padCy, knobX, knobY, padFade, runGlow, presence = 1;
    private long lastTouch, lastDraw;
    private final long born = SystemClock.uptimeMillis();
    private final android.graphics.drawable.Drawable icon;

    // player's settings
    private boolean floating, fade, contrast, alwaysRun, tapMenus;
    private int haptics, labels;
    private float opacity;

    private boolean panel, options, editing, confirmQuit, canRewind, still;       // still: the game really stands still for the panel
    private long panelAt;
    private TouchLayout.Item selected;
    private float grabX, grabY, pinchStart, pinchScale;
    private int insetL, insetT, insetR, insetB;
    private float deckTop;
    private final java.util.ArrayList<Row> rows = new java.util.ArrayList<>();
    private static final class Row { final RectF r = new RectF(); String title, value; Runnable action, up; boolean strong, pressed; }

    TouchOverlay(GameActivity game) {
        super(game);
        this.game = game;
        dp = getResources().getDisplayMetrics().density;
        prefs = game.getSharedPreferences("touch", Context.MODE_PRIVATE);
        text.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        text.setTextAlign(Paint.Align.CENTER);
        stroke.setStyle(Paint.Style.STROKE); stroke.setStrokeJoin(Paint.Join.ROUND); stroke.setStrokeCap(Paint.Cap.ROUND);
        java.util.Arrays.fill(shown, 1);
        lastTouch = SystemClock.uptimeMillis();
        readPrefs();
        final int id = getResources().getIdentifier("icon_foreground", "mipmap", game.getPackageName());
        icon = id == 0 ? null : game.getDrawable(id);
        setContentDescription("Touch controls");
        setOnApplyWindowInsetsListener((v, insets) -> { readInsets(insets); arrange(); return insets; });
        post(poll);
    }

    private void readPrefs() {
        floating = prefs.getBoolean("floating", true); fade = prefs.getBoolean("fade", true);
        contrast = prefs.getBoolean("contrast", false); alwaysRun = prefs.getBoolean("always_run", false);
        tapMenus = prefs.getBoolean("tap", true);
        haptics = prefs.getInt("haptics", LIGHT); labels = prefs.getInt("labels", LABEL_BOTH);
        opacity = prefs.getFloat("opacity", 0.8f); layout.userScale = prefs.getFloat("size", 1); layout.mirrored = prefs.getBoolean("mirror", false);
    }

    @SuppressWarnings("deprecation")
    private void readInsets(WindowInsets w) {
        insetL = insetT = insetR = insetB = 0;
        if (Build.VERSION.SDK_INT >= 28 && w.getDisplayCutout() != null) {
            insetL = w.getDisplayCutout().getSafeInsetLeft(); insetT = w.getDisplayCutout().getSafeInsetTop();
            insetR = w.getDisplayCutout().getSafeInsetRight(); insetB = w.getDisplayCutout().getSafeInsetBottom();
        }
    }

    // ------------------------------------------------------------------------------------------------ layout

    @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) { super.onSizeChanged(w, h, oldW, oldH); releaseAll(); arrange(); }

    private void arrange() {
        final int w = getWidth(), h = getHeight();
        if (w == 0 || h == 0) return;
        final int form = TouchLayout.formFor(w / dp, h / dp);
        layout.defaults(form);
        layout.decode(prefs.getString("layout." + TouchLayout.FORM_KEYS[form], null));
        placeItems();
        if (form == TouchLayout.PORTRAIT) {
            final int pictureH = Math.round(Math.min(w * 0.75f, h * 0.52f));
            deckTop = insetT + pictureH;
            game.setPicture(insetT, pictureH);
        } else { deckTop = 0; game.setPicture(0, 0); }
        final TouchLayout.Item pad = layout.items[TouchLayout.PAD];
        padCx = pad.cx; padCy = pad.cy;
        if (panel) buildPanel();
        invalidate();
    }

    private void placeItems() {
        final float side = layout.form == TouchLayout.PORTRAIT ? 4 * dp : 12 * dp;
        layout.place(dp, Math.max(insetL, side), insetT + 2 * dp, getWidth() - Math.max(insetR, side), getHeight() - Math.max(insetB, 10 * dp));
    }

    // ------------------------------------------------------------------------------------------------ input

    @Override public boolean performClick() { return super.performClick(); }

    @SuppressLint("ClickableViewAccessibility")
    @Override public boolean onTouchEvent(MotionEvent e) {
        final int action = e.getActionMasked(), index = e.getActionIndex();
        lastTouch = SystemClock.uptimeMillis();
        if (starting(lastTouch)) return true;                               // nobody sees the buttons yet
        if (controller && action == MotionEvent.ACTION_DOWN) { controller = false; padGraceUntil = lastTouch + 1500; game.bars(); }
        if (editing) { edit(e); return true; }
        switch (action) {
            case MotionEvent.ACTION_DOWN: case MotionEvent.ACTION_POINTER_DOWN: down(e, index); break;
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) {
                    final Finger f = fingers.get(e.getPointerId(i));
                    if (f != null) move(f, e.getX(i), e.getY(i), e.getPressure(i));
                }
                break;
            case MotionEvent.ACTION_UP: case MotionEvent.ACTION_POINTER_UP: up(e.getPointerId(index), e.getX(index), e.getY(index), false); break;
            case MotionEvent.ACTION_CANCEL: releaseAll(); break;
            default: break;
        }
        send();
        final boolean lifted = action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP || action == MotionEvent.ACTION_CANCEL;
        if (changed() || lifted || panel || presence < 1) invalidate();
        return true;
    }

    /** Whether anything looks different now. A finger that walks over the picture or rests on a button changes nothing here, and a
     *  phone reports it more than a hundred times a second. */
    private boolean changed() {
        int buttons = turbo ? 1 << 30 : 0;
        for (int i = 0; i < TouchLayout.COUNT; i++) if (held[i]) buttons |= 1 << i;
        return put(0, buttons) | put(1, padDir) | put(2, Math.round(knobX)) | put(3, Math.round(knobY)) | put(4, Math.round(padCx)) | put(5, Math.round(padCy)) | put(6, running ? 1 : 0);
    }
    private final int[] look = new int[7];
    private boolean put(int i, int now) { if (look[i] == now) return false; look[i] = now; return true; }

    private void down(MotionEvent e, int index) {
        final Finger f = new Finger();
        f.id = e.getPointerId(index); f.x = f.startX = e.getX(index); f.y = f.startY = e.getY(index); f.device = e.getDeviceId();
        fingers.put(f.id, f);
        if (panel) {
            f.row = true;
            for (Row r : rows) if (r.r.contains(f.x, f.y)) { r.pressed = true; tick(HapticFeedbackConstants.VIRTUAL_KEY, LIGHT); }
            return;
        }
        final TouchLayout.Item hit = layout.hit(f.x, f.y, state);
        if (hit != null) { f.item = hit; pressed(hit, true); return; }
        final TouchLayout.Item pad = layout.items[TouchLayout.PAD];
        if (!padHeld() && layout.inPadZone(f.x, f.y, deckTop, state)) {
            f.pad = true;
            final float room = Math.max(pad.hw * 0.72f, 64 * dp);
            if (floating && !layout.onPad(f.x, f.y)) { padCx = layout.padX(f.x, room); padCy = layout.padY(f.y, room); } else { padCx = pad.cx; padCy = pad.cy; }
            steer(f);
            return;
        }
        f.picture = true;
        pointer(f, MotionEvent.ACTION_DOWN, e.getPressure(index));
    }

    private void move(Finger f, float x, float y, float pressure) {
        f.x = x; f.y = y;
        if (f.row) { for (Row r : rows) r.pressed = r.pressed && r.r.contains(x, y); return; }
        if (f.pad) { steer(f); return; }
        if (f.picture) { pointer(f, MotionEvent.ACTION_MOVE, pressure); return; }
        if (f.item == null || !TouchLayout.isFace(f.item.id)) return;
        final TouchLayout.Item now = layout.hit(x, y, state);         // slide from one face button to the next
        if (now != null && now != f.item && TouchLayout.isFace(now.id)) { pressed(f.item, false); f.item = now; pressed(now, true); }
    }

    private void up(int id, float x, float y, boolean cancelled) {
        final Finger f = fingers.get(id);
        if (f == null) return;
        fingers.remove(id);
        if (f.row) {
            Row chosen = null;
            for (Row r : rows) { if (r.pressed && r.r.contains(x, y)) chosen = r; r.pressed = false; }
            if (chosen != null && !cancelled) chosen.action.run();
            else if (!cancelled && chosen == null && !panelRect.contains(x, y) && !panelRect.contains(f.startX, f.startY)) closePanel();
            return;
        }
        if (f.pad) { padDir = 0; running = false; knobX = knobY = 0; }
        else if (f.picture) pointer(f, MotionEvent.ACTION_UP, 0);
        else if (f.item != null) pressed(f.item, false);
    }

    /** A finger on the picture reaches SDL as an ordinary touch, in the picture's own coordinates. */
    private void pointer(Finger f, int action, float pressure) {
        if (!tapMenus && !TouchLayout.ownPanel(state)) return;
        final View s = game.picture();
        if (s == null || s.getWidth() == 0 || s.getHeight() == 0) return;
        SDLActivity.onNativeTouch(f.device, f.id, action, (f.x - s.getLeft()) / s.getWidth(), (f.y - s.getTop()) / s.getHeight(), Math.min(1, pressure));
    }

    private boolean padHeld() { for (int i = 0; i < fingers.size(); i++) if (fingers.valueAt(i).pad) return true; return false; }

    private void steer(Finger f) {
        final TouchLayout.Item pad = layout.items[TouchLayout.PAD];
        final float dx = f.x - padCx, dy = f.y - padCy, d = (float) Math.hypot(dx, dy), max = pad.hw * 0.42f;
        final int dir = TouchLayout.direction(dx, dy, 10 * dp, padDir, TouchLayout.walking(state) || state == TouchLayout.UNKNOWN);
        if (dir != padDir) { padDir = dir; if (dir != 0) tick(HapticFeedbackConstants.CLOCK_TICK, FULL); }
        final float k = d > max ? max / d : 1;
        knobX = dx * k; knobY = dy * k;
        // Only where B runs: with Always it would walk.
        final boolean now = TouchLayout.walking(state) && run == TouchLayout.RUN_HOLD && dir != 0 && (alwaysRun || d > pad.hw * (running ? 0.80f : 0.92f));
        if (now != running) { running = now; if (now && !alwaysRun) tick(HapticFeedbackConstants.CLOCK_TICK, LIGHT); }
    }

    private void pressed(TouchLayout.Item i, boolean down) {
        held[i.id] = down;
        if (down && logged < 40) { logged++; android.util.Log.i("psxrecomp", "touch: " + TouchLayout.NAMES[i.id] + ", ready " + ready + ", state " + state + ", controller " + controller); }
        if (down && i.id == TouchLayout.START) startBits = TouchLayout.bits(i.id, state);
        if (down) { press[i.id] = 1; tick(HapticFeedbackConstants.VIRTUAL_KEY, LIGHT); }
        if (i.id == TouchLayout.FAST) {
            // tap = keep it on, hold = only while held
            if (down) { if (!turbo) { turbo = true; GameActivity.nativeFast(true); turboHeld = true; } else turboHeld = false; turboDown = SystemClock.uptimeMillis(); }
            else if (!turboHeld || SystemClock.uptimeMillis() - turboDown > 350) stopTurbo();
        }
        if (i.id == TouchLayout.SYSTEM && !down) openPanel();
    }
    private int logged;             // the first presses, for the problem report
    private long turboDown, padGraceUntil;
    private void stopTurbo() { if (turbo) { turbo = false; GameActivity.nativeFast(false); } }

    /** A tap that is over before the game looks again is kept for it over there (src/bof3_touch.cpp). */
    private void send() {
        int b = padDir;
        for (int i = 0; i < TouchLayout.COUNT; i++) if (held[i]) b |= i == TouchLayout.START ? startBits : TouchLayout.bits(i, state);
        if (running) b |= TouchLayout.B_B;
        if (panel || editing) b = 0;
        if (startUntil > SystemClock.uptimeMillis()) b |= TouchLayout.B_START;
        if (selectUntil > SystemClock.uptimeMillis()) b |= TouchLayout.B_SELECT;
        final int own = ready && TouchLayout.ownPanel(state) ? b : 0;       // the port's own menus take keys, the game its buttons
        keys(own, SystemClock.uptimeMillis());
        if (own != 0) b = 0;
        if (b != sent && ready) { sent = b; GameActivity.nativeButtons(b); }
    }
    private long startUntil, selectUntil;

    /** The in-game menu, the save states and the rewind take the keys a keyboard has for them. A held direction repeats. */
    private int keysDown;
    private long repeatAt;
    private void keys(int b, long now) {
        final int[] bits = {TouchLayout.UP, TouchLayout.DOWN, TouchLayout.LEFT, TouchLayout.RIGHT, TouchLayout.B_A, TouchLayout.B_B, TouchLayout.B_X, TouchLayout.B_L, TouchLayout.B_R};
        final int[] codes = {KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT,
                KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_S, KeyEvent.KEYCODE_PAGE_UP, KeyEvent.KEYCODE_PAGE_DOWN};
        for (int k = 0; k < bits.length; k++) {
            if ((b & bits[k]) != 0 && (keysDown & bits[k]) == 0) { SDLActivity.onNativeKeyDown(codes[k]); if (k < 4) repeatAt = now + 400; }
            else if ((b & bits[k]) == 0 && (keysDown & bits[k]) != 0) SDLActivity.onNativeKeyUp(codes[k]);
            else if (k < 4 && (b & bits[k]) != 0 && now >= repeatAt) { SDLActivity.onNativeKeyDown(codes[k]); repeatAt = now + 90; }
        }
        keysDown = b;
    }
    private int startBits;          // Start or Select, as it was when the finger went down

    void releaseAll() {
        for (int i = 0; i < fingers.size(); i++) if (fingers.valueAt(i).picture) pointer(fingers.valueAt(i), MotionEvent.ACTION_UP, 0);
        fingers.clear(); java.util.Arrays.fill(held, false); padDir = 0; running = false; knobX = knobY = 0; startUntil = selectUntil = 0;
        for (Row r : rows) r.pressed = false;
        if (ready) stopTurbo();
        send(); invalidate();
    }

    void controllerUsed() { if (!controller && SystemClock.uptimeMillis() > padGraceUntil && !panel && !editing) { controller = true; releaseAll(); game.bars(); } }
    boolean byController() { return controller; }

    private void tick(int kind, int level) { if (haptics >= level) performHapticFeedback(kind); }

    private final Runnable poll = new Runnable() {
        @Override public void run() {
            int s = 0;
            try { s = GameActivity.nativeState(); } catch (UnsatisfiedLinkError ignored) { }
            final boolean now = (s & 0x200) != 0;
            if (now && !ready) { ready = true; sent = -1; send(); invalidate(); }
            canRewind = (s & 0x1000) != 0;
            final boolean waits = (s & 0x4000) != 0;
            if (waits != still) { still = waits; invalidate(); }
            if ((s & 0x100) == 0) { if (controller) { controller = false; game.bars(); invalidate(); } }
            final int next = s & 0xFF, mode = s >> 10 & 3, square = s >> 15 & 3;
            final boolean away = (s & 0x2000) != 0 && layout.form != TouchLayout.PORTRAIT;
            if (away != layout.away) { layout.away = away; releaseAll(); }
            if (mode != run) { run = mode; if (run != TouchLayout.RUN_HOLD) running = false; invalidate(); }
            if (next != state || square != layout.square) {
                layout.square = square;
                final boolean other = TouchLayout.ownPanel(next) != TouchLayout.ownPanel(state);     // the press that closed the menu is not one for the game
                state = next;
                for (int i = 0; i < fingers.size(); i++) {      // a button that just went away lets go
                    final Finger f = fingers.valueAt(i);
                    if (f.item != null && (other || !layout.shows(f.item.id, state))) { pressed2(f.item); f.item = null; }
                }
                if (!TouchLayout.walking(state)) running = false;
                invalidate();
            }
            send();
            postDelayed(this, 33);
        }
    };
    private void pressed2(TouchLayout.Item i) { held[i.id] = false; if (i.id == TouchLayout.FAST) stopTurbo(); }

    // ------------------------------------------------------------------------------------------------ system panel

    private final RectF panelRect = new RectF();

    boolean closePanel() {
        if (editing) { finishEditing(); return true; }
        if (options) { options = false; buildPanel(); invalidate(); return true; }
        if (!panel) return false;
        panel = confirmQuit = false; rows.clear(); GameActivity.nativePause(false); invalidate();
        return true;
    }

    private void openPanel() {
        releaseAll(); panel = true; options = confirmQuit = false; GameActivity.nativePause(true); buildPanel(); invalidate();
        panelAt = SystemClock.uptimeMillis(); postInvalidateDelayed(501);
    }

    /** Leaves the panel first, so the key reaches a running game. */
    void command(int key) {
        closePanel();
        final String why = GameActivity.nativeNoMenu();
        if (why.isEmpty()) { game.tapKey(key); return; }
        say(why.equals("starting") ? "The game is still starting. Try again in a moment."
                : "The settings menu could not start: " + why + "\nPlease send us this: Companion, Tools, Problem report.");
    }
    private void say(String words) { android.widget.Toast.makeText(getContext(), words, android.widget.Toast.LENGTH_LONG).show(); }
    /** The engine only takes this one once the game goes on again; while it stands still the key would be lost. */
    private void rewind() {
        if (!canRewind) { say("Rewind is off. Switch it on in Settings, on the Game page, then start the game again."); return; }
        closePanel(); postDelayed(() -> game.tapKey(KeyEvent.KEYCODE_F8), 200);
    }

    private void row(String title, String value, Runnable action) { row(title, value, action, false); }
    private void row(String title, String value, Runnable action, boolean strong) {
        final Row r = new Row(); r.title = title; r.value = value; r.action = action; r.strong = strong; rows.add(r);
    }

    private static String pick(int i, String... names) { return names[Math.max(0, Math.min(names.length - 1, i))]; }
    private void flip(String key, boolean value) { prefs.edit().putBoolean(key, value).apply(); readPrefs(); arrange(); }

    private void buildPanel() {
        rows.clear();
        if (!options) {
            row("Resume", null, this::closePanel, true);
            row("Settings", null, () -> command(KeyEvent.KEYCODE_ESCAPE));
            row("Save states", null, () -> command(KeyEvent.KEYCODE_F7));
            row("Rewind", null, this::rewind);
            row("Start button", null, () -> { closePanel(); startUntil = SystemClock.uptimeMillis() + 120; send(); });
            row("Select button", null, () -> { closePanel(); selectUntil = SystemClock.uptimeMillis() + 120; send(); });
            row("Touch controls", null, () -> { options = true; buildPanel(); invalidate(); });
            row("Move buttons", null, this::startEditing);
            row(confirmQuit ? "Tap again to quit" : "Quit game", null, () -> {
                if (confirmQuit) { closePanel(); game.quit(); } else { confirmQuit = true; buildPanel(); invalidate(); }
            });
        } else {
            row("Back", null, this::closePanel, true);
            row("Size", Math.round(layout.userScale * 100) + "%", () -> { prefs.edit().putFloat("size", next(layout.userScale, 0.8f, 0.9f, 1, 1.1f, 1.2f, 1.3f)).apply(); readPrefs(); arrange(); });
            row("Visibility", Math.round(opacity * 100) + "%", () -> { prefs.edit().putFloat("opacity", next(opacity, 0.4f, 0.6f, 0.8f, 1)).apply(); readPrefs(); arrange(); });
            row("Fade when idle", fade ? "On" : "Off", () -> flip("fade", !fade));
            row("Vibration", pick(haptics, "Off", "Light", "Full"), () -> { prefs.edit().putInt("haptics", (haptics + 1) % 3).apply(); readPrefs(); tick(HapticFeedbackConstants.VIRTUAL_KEY, LIGHT); arrange(); });
            row("Labels", pick(labels, "Words", "Icons only", "PlayStation"), () -> { prefs.edit().putInt("labels", (labels + 1) % 3).apply(); readPrefs(); arrange(); });
            row("Direction pad", floating ? "Follows thumb" : "Stays put", () -> flip("floating", !floating));
            // The game's own Running option decides what the button does; only when it is held is there something to choose here.
            if (run != TouchLayout.RUN_ALWAYS) row("Run", alwaysRun ? "Always" : "Push further", () -> flip("always_run", !alwaysRun));
            else row("Run", "Always", () -> { });
            row("Tap the picture", tapMenus ? "On" : "Off", () -> flip("tap", !tapMenus));
            row("Left-handed", layout.mirrored ? "On" : "Off", () -> flip("mirror", !layout.mirrored));
            row("High contrast", contrast ? "On" : "Off", () -> flip("contrast", !contrast));
        }
        final boolean tall = layout.form == TouchLayout.PORTRAIT;
        final int cols = tall ? 1 : 2, lines = (rows.size() + cols - 1) / cols;
        final float gap = 8 * dp, pad = 14 * dp, title = 34 * dp;
        final float w = Math.min(getWidth() - 32 * dp, (tall ? 340 : 560) * dp);
        final float rh = Math.max(40 * dp, Math.min(52 * dp, (getHeight() - insetT - insetB - 24 * dp - title - 2 * pad - gap * (lines - 1)) / lines));
        final float h = title + 2 * pad + lines * rh + (lines - 1) * gap;
        panelRect.set((getWidth() - w) / 2, (getHeight() - h) / 2, (getWidth() + w) / 2, (getHeight() + h) / 2);
        final float cw = (w - 2 * pad - gap * (cols - 1)) / cols;
        for (int i = 0; i < rows.size(); i++) {
            final float x = panelRect.left + pad + (i % cols) * (cw + gap), y = panelRect.top + title + pad + (i / cols) * (rh + gap);
            rows.get(i).r.set(x, y, x + cw, y + rh);
        }
    }

    private static float next(float now, float... steps) { for (float s : steps) if (s > now + 0.01f) return s; return steps[0]; }

    // ------------------------------------------------------------------------------------------------ layout editor

    private final RectF barDone = new RectF(), barReset = new RectF(), barHide = new RectF(), barLess = new RectF(), barMore = new RectF();

    private void startEditing() { panel = false; rows.clear(); editing = true; selected = layout.items[TouchLayout.A]; invalidate(); }

    private void finishEditing() {
        prefs.edit().putString("layout." + TouchLayout.FORM_KEYS[layout.form], layout.encode()).apply();
        editing = false; selected = null; GameActivity.nativePause(false); arrange();
    }

    private void edit(MotionEvent e) {
        final float x = e.getX(), y = e.getY();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: {
                grabX = Float.NaN;
                if (barDone.contains(x, y)) { finishEditing(); return; }
                if (barReset.contains(x, y)) { layout.defaults(layout.form); prefs.edit().remove("layout." + TouchLayout.FORM_KEYS[layout.form]).apply(); placeItems(); invalidate(); return; }
                if (selected != null) {
                    if (barHide.contains(x, y)) { if (TouchLayout.canHide(selected.id)) selected.hidden = !selected.hidden; invalidate(); return; }
                    if (barLess.contains(x, y)) { resize(selected.scale - 0.1f); return; }
                    if (barMore.contains(x, y)) { resize(selected.scale + 0.1f); return; }
                }
                TouchLayout.Item best = null; float bestD = Float.MAX_VALUE;
                for (TouchLayout.Item i : layout.items) {
                    final float dx = Math.abs(x - i.cx), dy = Math.abs(y - i.cy);
                    if (dx > i.hw + 10 * dp || dy > i.hh + 10 * dp) continue;
                    final float d = dx * dx + dy * dy; if (d < bestD) { bestD = d; best = i; }
                }
                if (best != null) { selected = best; grabX = x - best.cx; grabY = y - best.cy; tick(HapticFeedbackConstants.VIRTUAL_KEY, LIGHT); }
                break;
            }
            case MotionEvent.ACTION_POINTER_DOWN:
                if (e.getPointerCount() == 2 && selected != null) { pinchStart = spread(e); pinchScale = selected.scale; }
                break;
            case MotionEvent.ACTION_MOVE:
                if (e.getPointerCount() >= 2 && selected != null && pinchStart > 0) resize(pinchScale * spread(e) / pinchStart);
                else if (selected != null && !Float.isNaN(grabX)) layout.moveTo(selected, x - grabX, y - grabY);
                break;
            case MotionEvent.ACTION_POINTER_UP: grabX = Float.NaN; pinchStart = 0; break;
            default: break;
        }
        invalidate();
    }
    private static float spread(MotionEvent e) { return (float) Math.hypot(e.getX(0) - e.getX(1), e.getY(0) - e.getY(1)); }
    private void resize(float s) { selected.scale = TouchLayout.clamp(s, 0.7f, 1.6f); placeItems(); invalidate(); }

    // ------------------------------------------------------------------------------------------------ drawing

    private static float toward(float v, float target, float step) { return v < target ? Math.min(target, v + step) : Math.max(target, v - step); }
    private static int alpha(int color, float a) { return (color & 0xFFFFFF) | (Math.round(((color >>> 24) * TouchLayout.clamp(a, 0, 1))) << 24); }

    /** Until the game has a window, which takes a moment. After ten seconds something is wrong, and the buttons are there to leave with. */
    private boolean starting(long now) { return !ready && now - born <= 10000; }
    private boolean starting(Canvas c, long now) {
        if (!starting(now)) return false;
        final float x = getWidth() / 2f, y = getHeight() / 2f, half = 54 * dp;
        c.drawColor(0xFF081A24);
        if (icon != null) { icon.setBounds((int) (x - half), (int) (y - half), (int) (x + half), (int) (y + half)); icon.draw(c); }
        text.setTextSize(16 * dp); text.setColor(WHITE);
        c.drawText("Starting", x, y + half + 28 * dp, text);
        postInvalidateDelayed(10001 - (now - born));
        return true;
    }

    @Override protected void onDraw(Canvas c) {
        final long now = SystemClock.uptimeMillis();
        if (starting(c, now)) return;
        final float ms = Math.min(50, now - lastDraw); lastDraw = now;
        boolean busy = false;
        final boolean portrait = layout.form == TouchLayout.PORTRAIT;
        if (portrait) drawDeck(c);
        final boolean idle = fade && !portrait && fingers.size() == 0 && now - lastTouch > 4000 && !editing && !panel
                && state != TouchLayout.UNKNOWN;        // START must be easy to see
        final float target = controller && !editing ? 0 : idle ? 0.3f : 1;
        final float was = presence;
        presence = toward(presence, target, ms / (target > presence ? 80 : controller ? 200 : 400));
        busy |= was != presence;
        if (!idle && fade && !portrait && fingers.size() == 0 && target == 1 && now - lastTouch <= 4000) postInvalidateDelayed(4001 - (now - lastTouch));
        final float base = presence * (portrait || contrast || editing ? 1 : opacity);
        if (presence > 0.01f) {
            for (TouchLayout.Item i : layout.items) {
                final float want = editing ? 1 : i.hidden || !layout.shows(i.id, state) ? 0 : 1, before = shown[i.id];
                shown[i.id] = toward(shown[i.id], want, ms / 140); busy |= before != shown[i.id];
                final boolean lit = held[i.id] || i.id == TouchLayout.FAST && turbo;
                final float pb = press[i.id];
                press[i.id] = lit ? 1 : toward(press[i.id], 0, ms / 120); busy |= pb != press[i.id];
                if (shown[i.id] <= 0.01f) continue;
                final float a = base * shown[i.id] * (editing && i.hidden ? 0.35f : 1);
                if (i.id == TouchLayout.PAD) busy |= drawPad(c, i, a, ms); else drawButton(c, i, a, press[i.id]);
            }
        }
        if (editing) drawEditor(c);
        if (panel) drawPanel(c);
        if (busy) postInvalidateOnAnimation();
    }

    /** The portrait deck: dark water with a gold rim. */
    private void drawDeck(Canvas c) {
        fill.setColor(0xFF050F16); c.drawRect(0, deckTop, getWidth(), getHeight(), fill);
        rect.set(5 * dp, deckTop + 6 * dp, getWidth() - 5 * dp, getHeight() - 5 * dp);
        fill.setColor(NAVY); c.drawRoundRect(rect, 14 * dp, 14 * dp, fill);
        stroke.setPathEffect(null); stroke.setColor(0xFF4A3A1C); stroke.setStrokeWidth(3.5f * dp); c.drawRoundRect(rect, 14 * dp, 14 * dp, stroke);
        stroke.setColor(0xFFE3C274); stroke.setStrokeWidth(1.2f * dp); c.drawRoundRect(rect, 14 * dp, 14 * dp, stroke);
    }

    /** One tile: dark edge, gold rim with a darker line inside it, flat colour, icon and word. */
    private void drawTile(Canvas c, float cx, float cy, float hw, float hh, int color, float a, float p) {
        final float r = Math.min(11 * dp, hh * 0.42f), frame = Math.max(2.4f * dp, Math.min(hw, hh) * 0.095f);
        if (p > 0) {   // a ring that shows around the finger
            stroke.setPathEffect(null); stroke.setStrokeWidth(3 * dp); stroke.setColor(alpha(LIT, a * p * 0.75f));
            rect.set(cx - hw - 6 * dp, cy - hh - 6 * dp, cx + hw + 6 * dp, cy + hh + 6 * dp); c.drawRoundRect(rect, r + 6 * dp, r + 6 * dp, stroke);
        }
        rect.set(cx - hw - dp, cy - hh - dp, cx + hw + dp, cy + hh + dp);
        fill.setColor(alpha(EDGE, a)); c.drawRoundRect(rect, r + dp, r + dp, fill);
        rect.set(cx - hw + frame / 2, cy - hh + frame / 2, cx + hw - frame / 2, cy + hh - frame / 2);
        fill.setColor(alpha(mix(contrast ? NAVY : color, EMBER_LIT, p), a)); c.drawRoundRect(rect, r, r, fill);
        stroke.setPathEffect(null); stroke.setStrokeWidth(frame); stroke.setColor(alpha(contrast ? WHITE : mix(STEEL, LIT, p), a)); c.drawRoundRect(rect, r, r, stroke);
        if (!contrast) {
            stroke.setStrokeWidth(frame * 0.4f); stroke.setColor(alpha(STEEL_DARK, a * (1 - 0.55f * p)));
            rect.inset(frame * 0.3f, frame * 0.3f); c.drawRoundRect(rect, r * 0.85f, r * 0.85f, stroke); rect.inset(-frame * 0.3f, -frame * 0.3f);
        }
        stroke.setStrokeWidth(dp); stroke.setColor(alpha(EDGE, a * 0.8f));
        rect.inset(frame / 2 + dp * 0.4f, frame / 2 + dp * 0.4f); c.drawRoundRect(rect, r * 0.7f, r * 0.7f, stroke);
    }

    private static int mix(int a, int b, float t) {
        return Color.rgb(Math.round(Color.red(a) + (Color.red(b) - Color.red(a)) * t), Math.round(Color.green(a) + (Color.green(b) - Color.green(a)) * t),
                Math.round(Color.blue(a) + (Color.blue(b) - Color.blue(a)) * t));
    }

    private void drawButton(Canvas c, TouchLayout.Item i, float a, float p) {
        final float k = 1 - 0.06f * p, hw = i.hw * k, hh = i.hh * k;
        drawTile(c, i.cx, i.cy, hw, hh, i.id == TouchLayout.A || i.id == TouchLayout.START && state == TouchLayout.UNKNOWN ? EMBER : i.id == TouchLayout.SYSTEM ? NAVY : BLUE, a, p);
        final String letters = TouchLayout.letters(i.id, state), use = layout.word(i.id, state, run);
        // No icon for these: the letter itself, and L and R where they do not change the leader.
        final boolean plain = use.equals(letters);
        if (TouchLayout.isFace(i.id) && (labels == LABEL_SIGNS || use.isEmpty())) { drawSign(c, letters, i.cx, i.cy, Math.min(hw, hh) * 0.46f, a); return; }
        if (!letters.isEmpty() && (labels == LABEL_SIGNS || plain)) {
            final String say = labels == LABEL_SIGNS ? letters : use;
            text.setTextSize(Math.min(hh * 0.9f, hw * (say.length() > 1 ? 0.42f : 0.9f))); text.setColor(alpha(WHITE, a));
            final float wide = text.measureText(say);
            if (wide > hw * 1.6f) text.setTextSize(text.getTextSize() * hw * 1.6f / wide);
            c.drawText(say, i.cx, i.cy - (text.ascent() + text.descent()) / 2, text); return;
        }
        final String word = labels == LABEL_BOTH ? use : "";
        final float s = Math.min(hw, hh) * (word.isEmpty() ? 0.5f : 0.36f), iy = word.isEmpty() ? i.cy : i.cy - hh * 0.2f;
        stroke.setPathEffect(null);
        drawIcon(c, i.id, i.cx + dp, iy + dp, s, alpha(EDGE, a * 0.7f));
        drawIcon(c, i.id, i.cx, iy, s, alpha(WHITE, a));
        if (!word.isEmpty()) {
            text.setTextSize(Math.max(10.5f * dp, hh * 0.31f)); final float wide = text.measureText(word);
            if (wide > hw * 1.56f) text.setTextSize(text.getTextSize() * hw * 1.56f / wide);
            text.setColor(alpha(EDGE, a * 0.7f)); c.drawText(word, i.cx + dp, i.cy + hh * 0.6f + dp, text);
            text.setColor(alpha(WHITE, a)); c.drawText(word, i.cx, i.cy + hh * 0.6f, text);
        }
    }

    /** The lines of the icons and signs around (0, 0), one unit to each side. They are made once: Android keeps the drawing of a path it has
     *  seen before, and a path made anew for every picture has to be worked out anew by the processor. */
    private static final int SPEECH = 0, CHECK = 1, BOOTS = 2, BACK = 3, SPARK = 4, ORDER = 5, CHEVRON_L = 6, CHEVRON_R = 7, EYE = 8, MAP = 9, SPEED = 10,
            CROSS = 11, CIRCLE = 12, TRIANGLE = 13, ARROW = 14, WEDGE = 15;
    private final Path[] shapes = new Path[16];
    private Path shape(int which) {
        if (shapes[which] != null) return shapes[which];
        final Path p = shapes[which] = new Path();
        switch (which) {
            case SPEECH: p.moveTo(-0.45f, 0.45f); p.lineTo(-0.5f, 1); p.lineTo(0.1f, 0.45f); break;
            case CHECK: p.moveTo(-0.9f, 0); p.lineTo(-0.25f, 0.65f); p.lineTo(0.95f, -0.65f); break;
            case BOOTS: for (int k = 0; k < 2; k++) { final float o = (k - 0.5f) * 0.9f; p.moveTo(o - 0.35f, -0.7f); p.lineTo(o + 0.35f, 0); p.lineTo(o - 0.35f, 0.7f); } break;
            case BACK:
                p.moveTo(-0.4f, -0.95f); p.lineTo(-0.95f, -0.4f); p.lineTo(-0.4f, 0.15f);
                p.moveTo(-0.9f, -0.4f); p.lineTo(0.35f, -0.4f); p.cubicTo(1.15f, -0.4f, 1.15f, 0.75f, 0.35f, 0.75f); p.lineTo(-0.3f, 0.75f); break;
            case SPARK:
                p.moveTo(0, -1); p.quadTo(0.14f, -0.14f, 1, 0); p.quadTo(0.14f, 0.14f, 0, 1); p.quadTo(-0.14f, 0.14f, -1, 0); p.quadTo(-0.14f, -0.14f, 0, -1); p.close(); break;
            case ORDER: p.moveTo(0.45f, -0.6f); p.lineTo(1.1f, 0); p.lineTo(0.45f, 0.6f); break;
            case CHEVRON_L: p.moveTo(0.3f, -0.7f); p.lineTo(-0.4f, 0); p.lineTo(0.3f, 0.7f); break;
            case CHEVRON_R: p.moveTo(-0.3f, -0.7f); p.lineTo(0.4f, 0); p.lineTo(-0.3f, 0.7f); break;
            case EYE: p.moveTo(-1.15f, 0); p.quadTo(0, -1.25f, 1.15f, 0); p.quadTo(0, 1.25f, -1.15f, 0); p.close(); break;
            case MAP:
                p.moveTo(-1, -0.55f); p.lineTo(-0.33f, -0.85f); p.lineTo(0.33f, -0.55f); p.lineTo(1, -0.85f); p.lineTo(1, 0.55f); p.lineTo(0.33f, 0.85f); p.lineTo(-0.33f, 0.55f); p.lineTo(-1, 0.85f); p.close();
                p.moveTo(-0.33f, -0.85f); p.lineTo(-0.33f, 0.55f); p.moveTo(0.33f, -0.55f); p.lineTo(0.33f, 0.85f); break;
            case SPEED: for (int k = 0; k < 2; k++) { final float o = k * 0.95f; p.moveTo(-0.95f + o, -0.75f); p.lineTo(o, 0); p.lineTo(-0.95f + o, 0.75f); p.close(); } break;
            case CROSS: p.moveTo(-0.8f, -0.8f); p.lineTo(0.8f, 0.8f); p.moveTo(0.8f, -0.8f); p.lineTo(-0.8f, 0.8f); break;
            case CIRCLE: p.addCircle(0, 0, 0.9f, Path.Direction.CW); break;
            case TRIANGLE: p.moveTo(0, -0.9f); p.lineTo(0.95f, 0.72f); p.lineTo(-0.95f, 0.72f); p.close(); break;
            case ARROW: p.moveTo(0, -0.8f); p.lineTo(0.17f, -0.6045f); p.lineTo(-0.17f, -0.6045f); p.close(); break;
            default: p.moveTo(0, 0); p.arcTo(new RectF(-1, -1, 1, 1), -132, 84); p.close(); break;
        }
        return p;
    }
    private void draw(Canvas c, int which, float x, float y, float s, Paint how) {
        final float line = how.getStrokeWidth();
        c.save(); c.translate(x, y); c.scale(s, s); how.setStrokeWidth(line / s);
        c.drawPath(shape(which), how);
        how.setStrokeWidth(line); c.restore();
    }

    /** Original line icons, drawn around (x, y) with half-size s. */
    private void drawIcon(Canvas c, int id, float x, float y, float s, int color) {
        stroke.setColor(color); stroke.setStrokeWidth(Math.max(1.8f * dp, s * 0.2f)); fill.setColor(color);
        final boolean walking = TouchLayout.walking(state);
        switch (id) {
            case TouchLayout.A:
                if (!walking) { draw(c, CHECK, x, y, s, stroke); break; }
                rect.set(x - s, y - s * 0.85f, x + s, y + s * 0.45f); c.drawRoundRect(rect, s * 0.35f, s * 0.35f, stroke); draw(c, SPEECH, x, y, s, stroke); break;
            case TouchLayout.B: draw(c, walking ? BOOTS : BACK, x, y, s, stroke); break;
            case TouchLayout.X:
                if (layout.square == TouchLayout.TAKES_OFF && !walking) { c.drawLine(x - s * 0.8f, y, x + s * 0.8f, y, stroke); break; }
                if (layout.square == TouchLayout.KEEPS && !walking) { draw(c, CHECK, x, y, s, stroke); break; }
                for (int k = -1; k <= 1; k++) { c.drawLine(x - s * 0.3f, y + k * s * 0.65f, x + s * 0.95f, y + k * s * 0.65f, stroke); c.drawCircle(x - s * 0.85f, y + k * s * 0.65f, s * 0.15f, fill); }
                break;
            case TouchLayout.Y: draw(c, SPARK, x, y, s, fill); break;
            case TouchLayout.L:                                         // party order
                if (!walking) { draw(c, CHEVRON_L, x, y, s, stroke); break; }
                c.drawCircle(x - s * 0.95f, y, s * 0.27f, fill); c.drawCircle(x - s * 0.2f, y, s * 0.27f, fill); draw(c, ORDER, x, y, s, stroke); break;
            case TouchLayout.R:                                         // an eye: look around
                if (!walking) { draw(c, CHEVRON_R, x, y, s, stroke); break; }
                draw(c, EYE, x, y, s, stroke); c.drawCircle(x, y, s * 0.3f, fill); break;
            case TouchLayout.START: draw(c, MAP, x, y, s, stroke); break;
            case TouchLayout.FAST: draw(c, SPEED, x, y, s, fill); break;
            default: for (int k = -1; k <= 1; k++) c.drawCircle(x + k * s * 1.05f, y, s * 0.26f, fill); break;
        }
    }

    /** The signs of the PlayStation's buttons, as plain shapes. */
    private void drawSign(Canvas c, String sign, float x, float y, float s, float a) {
        stroke.setPathEffect(null); stroke.setStrokeWidth(Math.max(2.2f * dp, s * 0.2f));
        for (int k = 1; k >= 0; k--) {                                      // its shadow first
            final float px = x + k * dp, py = y + k * dp, half = s * 0.8f;
            stroke.setColor(k == 1 ? alpha(EDGE, a * 0.7f) : alpha(WHITE, a));
            if (sign.equals("square")) c.drawRect(px - half, py - half, px + half, py + half, stroke);        // as a path, Android left it out
            else draw(c, sign.equals("cross") ? CROSS : sign.equals("circle") ? CIRCLE : TRIANGLE, px, py, s, stroke);
        }
    }

    private static final int[] ARROWS = {TouchLayout.UP, TouchLayout.RIGHT, TouchLayout.DOWN, TouchLayout.LEFT};
    private boolean drawPad(Canvas c, TouchLayout.Item i, float a, float ms) {
        final boolean on = padHeld();
        final float pf = padFade, rg = runGlow;
        padFade = toward(padFade, on ? 1 : 0, ms / 120); runGlow = toward(runGlow, running ? 1 : 0, ms / 120);
        if (!on && padFade == 0) { padCx = i.cx; padCy = i.cy; }
        if (editing) { padCx = i.cx; padCy = i.cy; }
        final float x = padCx, y = padCy, r = i.hw;
        fill.setColor(alpha(NAVY, a * (contrast ? 1 : 0.72f))); c.drawCircle(x, y, r, fill);
        stroke.setPathEffect(null); stroke.setStrokeWidth(5 * dp); stroke.setColor(alpha(EDGE, a)); c.drawCircle(x, y, r - 1.5f * dp, stroke);
        stroke.setStrokeWidth(3 * dp); stroke.setColor(alpha(contrast ? WHITE : mix(SILVER, LIT, runGlow), a)); c.drawCircle(x, y, r - 1.5f * dp, stroke);
        if (runGlow > 0) { stroke.setStrokeWidth(4 * dp); stroke.setColor(alpha(LIT, a * runGlow * 0.5f)); c.drawCircle(x, y, r + 5 * dp, stroke); }
        for (int k = 0; k < 4; k++) {
            final boolean lit = padDir == ARROWS[k];
            c.save(); c.rotate(90 * k, x, y);
            if (lit) { fill.setColor(alpha(GLOW, a * 0.55f)); draw(c, WEDGE, x, y, r - 5 * dp, fill); }
            fill.setColor(alpha(lit ? WHITE : SILVER, a)); draw(c, ARROW, x, y, r, fill);
            c.restore();
        }
        final float kx = x + knobX, ky = y + knobY, kr = r * 0.36f;
        fill.setColor(alpha(EDGE, a)); c.drawCircle(kx, ky, kr + 1.5f * dp, fill);
        fill.setColor(alpha(contrast ? WHITE : mix(BLUE, 0xFF2A8FAE, padFade), a)); c.drawCircle(kx, ky, kr, fill);
        stroke.setStrokeWidth(2.4f * dp); stroke.setColor(alpha(mix(STEEL, LIT, padFade), a)); c.drawCircle(kx, ky, kr - dp, stroke);
        return pf != padFade || rg != runGlow;
    }

    /** A window: dark water, gold rim. */
    private void window(Canvas c, RectF r, float radius) {
        fill.setColor(EDGE); c.drawRoundRect(r.left - 2 * dp, r.top - 2 * dp, r.right + 2 * dp, r.bottom + 2 * dp, radius + 2 * dp, radius + 2 * dp, fill);
        fill.setColor(NAVY); c.drawRoundRect(r, radius, radius, fill);
        stroke.setPathEffect(null); stroke.setStrokeWidth(3.4f * dp); stroke.setColor(0xFF6B5226); c.drawRoundRect(r, radius, radius, stroke);
        stroke.setStrokeWidth(1.3f * dp); stroke.setColor(0xFFF0D594); c.drawRoundRect(r, radius, radius, stroke);
    }

    private void drawPanel(Canvas c) {
        fill.setColor(0xA8050B12); c.drawRect(0, 0, getWidth(), getHeight(), fill);
        window(c, panelRect, 14 * dp);
        text.setTextAlign(Paint.Align.LEFT); text.setTextSize(17 * dp); text.setColor(LIT);
        c.drawText(options ? "Touch controls" : still || SystemClock.uptimeMillis() - panelAt < 500 ? "Paused" : "Menu", panelRect.left + 18 * dp, panelRect.top + 31 * dp, text);
        for (Row r : rows) {
            fill.setColor(r.pressed ? EMBER_LIT : r.strong ? EMBER : BLUE); c.drawRoundRect(r.r, 9 * dp, 9 * dp, fill);
            stroke.setStrokeWidth(1.8f * dp); stroke.setColor(r.pressed ? LIT : STEEL); c.drawRoundRect(r.r, 9 * dp, 9 * dp, stroke);
            text.setTextSize(15 * dp); text.setColor(WHITE); text.setTextAlign(Paint.Align.LEFT);
            final float ty = r.r.centerY() - (text.ascent() + text.descent()) / 2;
            c.drawText(r.title, r.r.left + 14 * dp, ty, text);
            if (r.value != null) { text.setTextAlign(Paint.Align.RIGHT); text.setColor(LIT); c.drawText(r.value, r.r.right - 14 * dp, ty, text); }
        }
        text.setTextAlign(Paint.Align.CENTER);
    }

    private void bar(Canvas c, RectF r, String label, int color) {
        fill.setColor(color); c.drawRoundRect(r, 9 * dp, 9 * dp, fill); stroke.setPathEffect(null); stroke.setStrokeWidth(1.8f * dp); stroke.setColor(STEEL); c.drawRoundRect(r, 9 * dp, 9 * dp, stroke);
        text.setTextSize(14 * dp); text.setColor(WHITE); c.drawText(label, r.centerX(), r.centerY() - (text.ascent() + text.descent()) / 2, text);
    }

    private void drawEditor(Canvas c) {
        if (selected != null) {
            stroke.setPathEffect(null); stroke.setStrokeWidth(2.5f * dp); stroke.setColor(WHITE);
            rect.set(selected.cx - selected.hw - 7 * dp, selected.cy - selected.hh - 7 * dp, selected.cx + selected.hw + 7 * dp, selected.cy + selected.hh + 7 * dp);
            c.drawRoundRect(rect, 14 * dp, 14 * dp, stroke);
        }
        final float w = Math.min(getWidth() - 24 * dp, 400 * dp), h = 98 * dp, x = (getWidth() - w) / 2;
        final float y = layout.form == TouchLayout.PORTRAIT ? insetT + 24 * dp : getHeight() * 0.42f - h / 2;
        final RectF box = new RectF(x, y, x + w, y + h);
        window(c, box, 12 * dp);
        text.setTextSize(13.5f * dp); text.setColor(WHITE);
        c.drawText(selected == null ? "Drag a button to move it" : TouchLayout.NAMES[selected.id] + "  " + Math.round(selected.scale * 100) + "%   drag to move, pinch to resize", getWidth() / 2f, y + 26 * dp, text);
        final float bw = (w - 24 * dp - 4 * 6 * dp) / 5, by = y + 42 * dp; float bx = x + 12 * dp;
        for (RectF r : new RectF[] {barLess, barMore, barHide, barReset, barDone}) { r.set(bx, by, bx + bw, by + 44 * dp); bx += bw + 6 * dp; }
        bar(c, barLess, "Smaller", BLUE); bar(c, barMore, "Bigger", BLUE);
        bar(c, barHide, selected != null && selected.hidden ? "Show" : "Hide", selected != null && TouchLayout.canHide(selected.id) ? BLUE : 0xFF2A3540);
        bar(c, barReset, "Reset", BLUE); bar(c, barDone, "Done", EMBER);
    }
}
