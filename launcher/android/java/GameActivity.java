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
    static native void nativeButtons(int buttons);
    static native int nativeState();
    static native void nativeFast(boolean on);
    static native void nativePause(boolean paused);
    static native void nativeBelow(boolean below);
    static native String nativeNoMenu();

    /** What the Companion gets back when the player chose "Restart the game": it starts the same game again. */
    static final int RESTART = 7;
    private static final int COMMAND_RESTART = 0x8001;      // the engine's own message (psxrecomp/docs/ANDROID.md)

    private TouchOverlay overlay;

    @Override protected String[] getLibraries() { return new String[] {"main"}; }

    @Override protected String[] getArguments() {
        final String[] args = getIntent().getStringArrayExtra("companion.arguments");
        return args == null ? new String[0] : args;
    }

    /** The manifest and the player's own rotation lock decide, not the window size SDL asked for. */
    @Override public void setOrientationBis(int w, int h, boolean resizable, String hint) { }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);                                              // the engine is loaded already: FolderFirst.java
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
    }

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
        if (overlay != null && overlay.closePanel()) return;
        tapKey(KeyEvent.KEYCODE_ESCAPE);
    }

    /** One press of a key of the keyboard: the port's own menus have them (Esc settings, F7 save states, F8 rewind). */
    void tapKey(int key) {
        SDLActivity.onNativeKeyDown(key);
        mLayout.postDelayed(() -> SDLActivity.onNativeKeyUp(key), 60);
    }

    /** SDL makes its window with the bars of Android showing. Asked for this way it also hides them again after a swipe. */
    void fillScreen() { SDLActivity.setWindowStyle(true); }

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
        super.onDestroy();                                                  // waits for the game to end
        if (isFinishing()) android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override public void onBackPressed() { back(); }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        final InputDevice d = e.getDevice();
        final boolean pad = KeyEvent.isGamepadButton(e.getKeyCode()) ||
                d != null && (d.supportsSource(InputDevice.SOURCE_GAMEPAD) || d.supportsSource(InputDevice.SOURCE_JOYSTICK));
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK && !pad && !mBrokenLibraries) {
            if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) back();
            return true;
        }
        if (pad && e.getAction() == KeyEvent.ACTION_DOWN && overlay != null) overlay.controllerUsed();
        return super.dispatchKeyEvent(e);
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) { immersive(); return; }
        if (overlay != null) overlay.releaseAll();
    }

    @Override protected void onPause() { if (overlay != null) overlay.releaseAll(); super.onPause(); }

    @Override protected void onNewIntent(Intent intent) { super.onNewIntent(intent); }

    @SuppressWarnings("deprecation")
    private void immersive() {
        if (Build.VERSION.SDK_INT >= 30) {
            getWindow().setDecorFitsSystemWindows(false);
            final android.view.WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                c.hide(android.view.WindowInsets.Type.systemBars());
                c.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        }
    }
}
