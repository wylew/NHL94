package io.github.wylew.nhl94;

import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.net.Uri;
import android.os.Bundle;
import android.system.ErrnoException;
import android.system.Os;
import android.util.DisplayMetrics;
import android.widget.Toast;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** The first screen. launcher/launcher.c draws it and calls pickRom, play, touch and checkKeyboard. */
public class LauncherActivity extends ScreenActivity {
    private static final int PICK = 94;
    private static final long BIGGEST = 16 << 20;       // no supported ROM is near this

    @Override
    protected String[] getLibraries() { return new String[] { "SDL2", "launcher" }; }

    private int touch;

    @Override
    protected void onCreate(Bundle state) {
        DisplayMetrics screen = new DisplayMetrics(); getWindowManager().getDefaultDisplay().getRealMetrics(screen);
        float shape = (float) Math.max(screen.widthPixels, screen.heightPixels) / Math.min(screen.widthPixels, screen.heightPixels);
        touch = getPreferences(MODE_PRIVATE).getInt(TOUCH, shape < 1.35f ? ONE_THUMB : BUTTONS);     // a nearly square screen has a keyboard under it
        try { Os.setenv("NHL94_TOUCH", String.valueOf(touch), true); } catch (ErrnoException e) { throw new RuntimeException(e); }
        turn();
        super.onCreate(state);
        fit();
    }
    // Not plain portrait: SDL won't draw a picture that's wider than it's high if it's told that.
    private void turn() { setRequestedOrientation(touch == BUTTONS ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE : ActivityInfo.SCREEN_ORIENTATION_USER_PORTRAIT); }
    private void fit() { setThumbs(touch == BUTTONS ? null : new ThumbView(this, false, true, () -> false), 16 / 9f); }

    /** The setting was changed. */
    public void touch(String value) {
        runOnUiThread(() -> { touch = Integer.parseInt(value); getPreferences(MODE_PRIVATE).edit().putInt(TOUCH, touch).apply(); turn(); fit(); });
    }
    public void checkKeyboard(String unused) { runOnUiThread(() -> startActivity(new Intent(this, KeyboardCheckActivity.class))); }

    public void pickRom(String unused) {
        runOnUiThread(() -> {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
            try { startActivityForResult(intent, PICK); }
            catch (ActivityNotFoundException e) { Toast.makeText(this, "This device has no file picker.", Toast.LENGTH_LONG).show(); }
        });
    }

    public void play(String game) {
        runOnUiThread(() -> startActivity(new Intent(this, touch == BUTTONS ? GameActivity.class : UprightGameActivity.class).putExtra("game", game).putExtra(TOUCH, touch)));
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        new Thread(() -> {
            try { onNativeDropFile(copy(uri).getPath()); }      // launcher.c checks it, the same as a file dropped on its window
            catch (IOException | SecurityException e) { runOnUiThread(() -> Toast.makeText(this, "That file couldn't be read.", Toast.LENGTH_LONG).show()); }
        }).start();
    }

    /** Copies the picked file, or the first ROM inside a zip, to where the launcher can read it. */
    private File copy(Uri uri) throws IOException {
        File out = new File(getCacheDir(), "picked.bin");
        InputStream opened = getContentResolver().openInputStream(uri);
        if (opened == null) throw new IOException();
        try (BufferedInputStream in = new BufferedInputStream(opened)) {
            in.mark(4);
            boolean zip = in.read() == 'P' && in.read() == 'K';
            in.reset();
            if (!zip) { save(in, out); return out; }
            ZipInputStream files = new ZipInputStream(in);
            for (ZipEntry e; (e = files.getNextEntry()) != null; ) {
                String name = e.getName().toLowerCase(Locale.ROOT);
                if (!e.isDirectory() && (name.endsWith(".bin") || name.endsWith(".md") || name.endsWith(".gen"))) { save(files, out); return out; }
            }
        }
        out = new File(getCacheDir(), "picked.zip");        // the launcher explains, going by the name
        new FileOutputStream(out).close();
        return out;
    }

    private static void save(InputStream in, File file) throws IOException {
        try (OutputStream out = new FileOutputStream(file)) {
            byte[] block = new byte[65536];
            long total = 0;
            for (int n; (n = in.read(block)) > 0; ) {
                if ((total += n) > BIGGEST) break;          // not a ROM; what's kept won't match one
                out.write(block, 0, n);
            }
        }
    }
}
