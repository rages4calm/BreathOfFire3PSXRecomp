package org.breathoffire3.companion;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import java.io.File;

/**
 * Tells the engine where the player's files are (src/bof3_options.cpp) before it is loaded. .NET loads the engine's library as soon as
 * the game's process starts, long before GameActivity runs, and the game's own settings are read while it loads. Android starts the
 * providers of a process in the order of initOrder, so this one, with the highest number, comes before .NET's.
 *
 * Controllers are read the way Android offers them. The engine switches on SDL's own USB driver, which SDL leaves off on Android: it asks
 * for a permission, takes the controller away from Android, and asks for Bluetooth on Android 12 and newer. What is set here wins.
 */
public final class FolderFirst extends ContentProvider {
    @Override public boolean onCreate() {
        set("BOF3_DATA_DIR", new File(getContext().getFilesDir(), "game").getAbsolutePath());     // the same folder as in MainActivity.cs
        set("SDL_JOYSTICK_HIDAPI", "0");
        set("SDL_JOYSTICK_HIDAPI_STEAM", "0");
        return true;
    }
    private static void set(String name, String value) {
        try { android.system.Os.setenv(name, value, true); }
        catch (android.system.ErrnoException e) { android.util.Log.e("bof3", name + " could not be set", e); }
    }
    @Override public Cursor query(Uri u, String[] p, String s, String[] a, String o) { return null; }
    @Override public String getType(Uri u) { return null; }
    @Override public Uri insert(Uri u, ContentValues v) { return null; }
    @Override public int delete(Uri u, String s, String[] a) { return 0; }
    @Override public int update(Uri u, ContentValues v, String s, String[] a) { return 0; }
}
