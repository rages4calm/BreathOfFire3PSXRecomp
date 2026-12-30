package org.breathoffire3.companion;

import android.content.Intent;
import android.graphics.Color;
import android.os.Build;
import android.os.Bundle;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.RelativeLayout;
import org.libsdl.app.SDLActivity;

/**
 * The game. It runs in its own process (android:process=":game"), so every start is a clean one and a crash cannot take
 * the Companion down with it. The Companion passes the command line in "companion.arguments".
 */
public final class GameActivity extends SDLActivity {
    private static native void nativeLoaded();
    static native void nativeButtons(int buttons);
    static native int nativeState();
    static native void nativeFast(boolean on);
    static native void nativePause(boolean paused);
    static native void nativeBelow(boolean below);
    static native String nativeNoMenu();
    private static native void nativeAway(boolean away);
    private static native void nativeSaved(int longest);

    /** What the Companion gets back when the player chose "Restart the game": it starts the same game again. */
    static final int RESTART = 7;
    private static final int COMMAND_RESTART = 0x8001;      // the engine's own message (psxrecomp/docs/ANDROID.md)

    private TouchOverlay overlay;

    /** The American game is libmain.so, the others libjapan.so, libfrance.so, libgermany.so and libbritain.so; this process only ever loads one of them. */
    @Override protected String[] getLibraries() { final String name = getIntent().getStringExtra("companion.library"); return new String[] {"japan".equals(name) || "france".equals(name) || "germany".equals(name) || "britain".equals(name) ? name : "main"}; }

    @Override public void loadLibraries() { super.loadLibraries(); nativeLoaded(); }

    @Override protected String[] getArguments() {
        final String[] args = getIntent().getStringArrayExtra("companion.arguments");
        return args == null ? new String[0] : args;
    }

    /** The manifest and the player's own rotation lock decide, not the window size SDL asked for. */
    @Override public void setOrientationBis(int w, int h, boolean resizable, String hint) { }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);                                              // loads the engine
        if (mBrokenLibraries) return;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (Build.VERSION.SDK_INT >= 28)
            getWindow().getAttributes().layoutInDisplayCutoutMode = Build.VERSION.SDK_INT >= 30
                    ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
                    : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        mLayout.setBackgroundColor(Color.rgb(8, 17, 25));
        overlay = new TouchOverlay(this);
        addContentView(overlay, new ViewGroup.LayoutParams(-1, -1));
        if (Build.VERSION.SDK_INT >= 33)
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::back);
        immersive();
        if (Build.VERSION.SDK_INT >= 35) getWindow().setFrameRateBoostOnTouchEnabled(false);
        mSurface.getHolder().addCallback(new android.view.SurfaceHolder.Callback() {
            @Override public void surfaceCreated(android.view.SurfaceHolder h) { sixty(h.getSurface()); }
            @Override public void surfaceChanged(android.view.SurfaceHolder h, int format, int w, int height) { final android.view.Display d = screen(); if (d != null) rate = d.getRefreshRate(); }     // SDL has just read it too
            @Override public void surfaceDestroyed(android.view.SurfaceHolder h) { }
        });
        getSystemService(android.hardware.display.DisplayManager.class).registerDisplayListener(screens, null);
    }

    @SuppressWarnings("deprecation") private android.view.Display screen() { return Build.VERSION.SDK_INT >= 30 ? getDisplay() : getWindowManager().getDefaultDisplay(); }

    /** The game makes just under 60 pictures a second. A screen that shows 90 or 144 shows them unevenly, and every faster one warms the phone for nothing. */
    private void sixty(android.view.Surface surface) {
        final android.view.Display d = screen();
        // A television or a screen on a cable goes black for a second or two when its rate changes: only where nobody sees it.
        final boolean outside = d == null || d.getDisplayId() != android.view.Display.DEFAULT_DISPLAY || getPackageManager().hasSystemFeature(android.content.pm.PackageManager.FEATURE_LEANBACK);
        if (Build.VERSION.SDK_INT >= 31) surface.setFrameRate(60, android.view.Surface.FRAME_RATE_COMPATIBILITY_DEFAULT,
                outside ? android.view.Surface.CHANGE_FRAME_RATE_ONLY_IF_SEAMLESS : android.view.Surface.CHANGE_FRAME_RATE_ALWAYS);
        else if (Build.VERSION.SDK_INT >= 30) surface.setFrameRate(60, android.view.Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
        if (outside) return;
        final android.view.Display.Mode now = d.getMode();
        android.view.Display.Mode best = null;
        for (android.view.Display.Mode m : d.getSupportedModes())
            if (m.getPhysicalWidth() == now.getPhysicalWidth() && m.getPhysicalHeight() == now.getPhysicalHeight() && Math.abs(m.getRefreshRate() - 60) < 1
                    && (best == null || Math.abs(m.getRefreshRate() - 60) < Math.abs(best.getRefreshRate() - 60))) best = m;
        final WindowManager.LayoutParams p = getWindow().getAttributes();
        if (best == null || p.preferredDisplayModeId == best.getModeId()) return;
        p.preferredDisplayModeId = best.getModeId();
        getWindow().setAttributes(p);
    }

    /** SDL only looks at the screen's rate when the size of its surface changes; the engine keeps time by it. */
    private float rate;
    private final android.hardware.display.DisplayManager.DisplayListener screens = new android.hardware.display.DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int id) { }
        @Override public void onDisplayRemoved(int id) { }
        @Override public void onDisplayChanged(int id) {
            final android.view.Display d = screen();
            if (d == null || d.getDisplayId() != id || rate == 0 || Math.abs(d.getRefreshRate() - rate) < 0.05f || mSurface == null || mSurface.getWidth() == 0) return;
            rate = d.getRefreshRate();
            final android.util.DisplayMetrics size = new android.util.DisplayMetrics();
            realSize(d, size);
            SDLActivity.nativeSetScreenResolution(mSurface.getWidth(), mSurface.getHeight(), size.widthPixels, size.heightPixels, size.densityDpi / 160f, rate);
            SDLActivity.onNativeResize();
        }
    };
    @SuppressWarnings("deprecation") private static void realSize(android.view.Display d, android.util.DisplayMetrics into) { d.getRealMetrics(into); }

    /** In portrait the picture takes the top and the controls get the rest; in landscape it fills the screen. */
    void setPicture(int top, int height) {
        nativeBelow(height > 0);
        final View surface = mSurface;
        if (surface == null) return;
        final int h = height <= 0 ? -1 : height, t = height <= 0 ? 0 : top;
        final ViewGroup.LayoutParams now = surface.getLayoutParams();
        if (now instanceof RelativeLayout.LayoutParams && now.height == h && ((RelativeLayout.LayoutParams) now).topMargin == t) return;
        final RelativeLayout.LayoutParams p = new RelativeLayout.LayoutParams(-1, h);
        p.topMargin = t;
        surface.post(() -> surface.setLayoutParams(p));      // called while the overlay is being laid out
    }

    View picture() { return mSurface; }

    /** Back opens the settings menu, and closes whatever is open; it never throws the player out of the game. */
    private void back() {
        if (mBrokenLibraries) { finish(); return; }
        if (overlay == null) tapKey(KeyEvent.KEYCODE_ESCAPE);
        else if (!overlay.closePanel()) overlay.command(KeyEvent.KEYCODE_ESCAPE);
    }

    /** One press of a key of the keyboard: the port's own menus have them (Esc settings, F7 save states, F8 rewind). */
    void tapKey(int key) {
        SDLActivity.onNativeKeyDown(key);
        mLayout.postDelayed(() -> SDLActivity.onNativeKeyUp(key), 60);
    }

    /** SDL makes its window with the bars of Android showing, and then waits half a second for a change of size that never comes.
     *  This window has the whole screen from its first moment. */
    @Override protected boolean sendCommand(int command, Object data) {
        if (command != COMMAND_CHANGE_WINDOW_STYLE) return super.sendCommand(command, data);
        runOnUiThread(() -> {
            mFullscreenModeActive = true;                                   // SDL hides the bars again after a swipe
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
            getWindow().clearFlags(WindowManager.LayoutParams.FLAG_FORCE_NOT_FULLSCREEN);
            immersive();
        });
        return true;
    }

    /** The game closes as when its window is closed: everything is saved first. */
    void quit() { SDLActivity.nativeSendQuit(); }

    /** Everything is saved; the engine cannot begin a second time in one process, so the process goes and the Companion makes a new one. */
    @Override protected boolean onUnhandledMessage(int command, Object param) {
        if (command != COMMAND_RESTART) return super.onUnhandledMessage(command, param);
        setResult(RESTART);
        finish();
        return true;
    }

    private android.speech.tts.TextToSpeech voice;
    private boolean voiceReady;
    private String waiting;
    private float waitingRate, waitingVolume;

    /** Reading aloud with the phone's own voice (src/bof3_voice.cpp). An empty text stops it. */
    public void speak(String text, float rate, float volume) {
        runOnUiThread(() -> {
            if (text.isEmpty()) { waiting = null; if (voiceReady) voice.stop(); return; }
            if (voice == null) voice = new android.speech.tts.TextToSpeech(getApplicationContext(), status -> runOnUiThread(() -> {
                voiceReady = voice != null && status == android.speech.tts.TextToSpeech.SUCCESS;
                if (!voiceReady) return;
                voice.setLanguage(java.util.Locale.ENGLISH);                // the game's words, whatever the phone speaks
                if (waiting != null) say(waiting, waitingRate, waitingVolume);
                waiting = null;
            }));
            if (voiceReady) say(text, rate, volume); else { waiting = text; waitingRate = rate; waitingVolume = volume; }
        });
    }

    private void say(String text, float rate, float volume) {
        final Bundle how = new Bundle();
        how.putFloat(android.speech.tts.TextToSpeech.Engine.KEY_PARAM_VOLUME, volume);
        voice.setSpeechRate(rate);
        voice.speak(text, android.speech.tts.TextToSpeech.QUEUE_FLUSH, how, "bof3");
    }

    /** The process ends with the game: the engine keeps too much to begin again in the same one. */
    @Override protected void onDestroy() {
        if (voice != null) voice.shutdown();
        getSystemService(android.hardware.display.DisplayManager.class).unregisterDisplayListener(screens);
        super.onDestroy();                                                  // waits for the game to end
        if (isFinishing()) android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override public void onBackPressed() { back(); }

    /** A back button the controller sends but does not list among its buttons: SDL drops it, so it goes to the game as a key. */
    private static boolean unlisted(InputDevice d, int key) {
        return d != null && (key == KeyEvent.KEYCODE_BUTTON_C || key == KeyEvent.KEYCODE_BUTTON_Z || key >= KeyEvent.KEYCODE_BUTTON_1 && key <= KeyEvent.KEYCODE_BUTTON_16) && !d.hasKeys(key)[0];
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        final InputDevice d = e.getDevice();
        final boolean pad = KeyEvent.isGamepadButton(e.getKeyCode()) ||
                d != null && (d.supportsSource(InputDevice.SOURCE_GAMEPAD) || d.supportsSource(InputDevice.SOURCE_JOYSTICK));
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK && !pad && !mBrokenLibraries) {
            if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) back();
            return true;
        }
        if (pad && e.getAction() == KeyEvent.ACTION_DOWN && overlay != null) overlay.controllerUsed();
        if (unlisted(d, e.getKeyCode()) && !mBrokenLibraries) {
            if (e.getAction() == KeyEvent.ACTION_DOWN) onNativeKeyDown(e.getKeyCode());
            else if (e.getAction() == KeyEvent.ACTION_UP) onNativeKeyUp(e.getKeyCode());
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) { immersive(); return; }
        if (overlay != null) overlay.releaseAll();
    }

    /** The auto save (src/bof3_auto.cpp) begins here, while the game still runs. SDL stops the game in onStop, so that waits for the file. */
    @Override protected void onPause() { if (overlay != null) { overlay.releaseAll(); nativeAway(true); } super.onPause(); }
    @Override protected void onStop() { if (overlay != null) nativeSaved(1500); super.onStop(); }
    @Override protected void onResume() { if (overlay != null) nativeAway(false); super.onResume(); }

    @Override protected void onNewIntent(Intent intent) { super.onNewIntent(intent); }

    @SuppressWarnings("deprecation")
    /** With the bars hidden, the first swipe from the edge brings them back and only the second one is "back": right for thumbs on the
     *  touch buttons, one too many for somebody with a controller. For them the first swipe opens the settings. */
    void bars() {
        if (Build.VERSION.SDK_INT < 30) return;
        final android.view.WindowInsetsController c = getWindow().getInsetsController();
        if (c != null) c.setSystemBarsBehavior(Build.VERSION.SDK_INT >= 31 && overlay != null && overlay.byController() ? android.view.WindowInsetsController.BEHAVIOR_DEFAULT
                : android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }

    private void immersive() {
        if (Build.VERSION.SDK_INT >= 30) {
            getWindow().setDecorFitsSystemWindows(false);
            final android.view.WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                c.hide(android.view.WindowInsets.Type.systemBars());
                bars();
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        }
    }
}
