package io.github.wylew.nhl94;

import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.widget.Toast;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Locale;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** The first screen. launcher/launcher.c draws it and calls pickRom, saveRom and play. */
public class LauncherActivity extends ScreenActivity {
    private static final int PICK = 94, SAVE = 95;
    private static final long BIGGEST = 16 << 20;       // no supported ROM is near this

    @Override
    protected String[] getLibraries() { return new String[] { "SDL2", "launcher" }; }

    public void pickRom(String unused) {
        runOnUiThread(() -> {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
            try { startActivityForResult(intent, PICK); }
            catch (ActivityNotFoundException e) { Toast.makeText(this, "This device has no file picker.", Toast.LENGTH_LONG).show(); }
        });
    }

    /** Asks where to put the ROM that the launcher has just made. */
    public void saveRom(String name) {
        runOnUiThread(() -> {
            Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("application/octet-stream").putExtra(Intent.EXTRA_TITLE, name);
            try { startActivityForResult(intent, SAVE); }
            catch (ActivityNotFoundException e) { made().delete(); Toast.makeText(this, "This device has no file picker.", Toast.LENGTH_LONG).show(); }
        });
    }

    private File made() { return new File(getExternalFilesDir(null), "data/pwhl/save.bin"); }

    private boolean moveTo(Uri uri) {
        try (InputStream in = new FileInputStream(made()); OutputStream out = getContentResolver().openOutputStream(uri, "wt")) {
            if (out == null) return false;
            byte[] block = new byte[65536];
            for (int n; (n = in.read(block)) > 0; ) out.write(block, 0, n);
        } catch (IOException | RuntimeException e) {        // storage apps throw all kinds of things
            try { DocumentsContract.deleteDocument(getContentResolver(), uri); } catch (Exception gone) { /* half a file stays, and the launcher says it failed */ }
            return false;
        }
        return true;
    }

    /** Progress goes to the launcher the way a picked file does, as a name without a file. */
    public void getPictures(String asked) {
        String folder = getCacheDir() + "/";
        Pictures.start(this, asked.isEmpty(), news -> {
            try { onNativeDropFile(folder + news); } catch (UnsatisfiedLinkError e) { /* the launcher has gone; the pictures still come */ }
        });
    }

    public void stopPictures(String unused) { Pictures.stop(); }

    public void play(String game) {
        runOnUiThread(() -> startActivity(new Intent(this, GameActivity.class).putExtra("game", game)));
    }

    /**
     * When Android restarts this screen, for example because the phone's colors changed, SDL ends launcher.c and then closes the screen.
     * To Android the old and new screens are the same one, so that would close the app.
     */
    @Override
    public void finish() { if (!isChangingConfigurations()) super.finish(); }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == SAVE) {
            Uri to = result == RESULT_OK && data != null ? data.getData() : null;
            new Thread(() -> {
                boolean saved = to != null && moveTo(to);
                made().delete();
                if (to != null) onNativeDropFile(new File(getCacheDir(), saved ? "rom.saved" : "rom.unsaved").getPath());      // the launcher says so, going by the name
            }).start();
            return;
        }
        if (request != PICK || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        new Thread(() -> {
            try { onNativeDropFile(copy(uri).getPath()); }      // launcher.c checks it, the same as a file dropped on its window
            catch (IOException | SecurityException e) { runOnUiThread(() -> Toast.makeText(this, "That file couldn't be read.", Toast.LENGTH_LONG).show()); }
        }).start();
    }

    // SEA.png and SEA-ice.png are logos, SEA-25.jpg is the photo of number 25, title.png is the title painting. port/leagues/README.md
    private static final Pattern LOGO = Pattern.compile("[A-Z]{2,4}(-ice)?\\.(png|jpg)"), PHOTO = Pattern.compile("[A-Z]{2,3}-[0-9]{1,2}\\.(png|jpg)");

    /** Copies the picked file, or the first ROM inside a zip, to where the launcher can read it. PWHL pictures in a zip go straight in place. */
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
            int pictures = 0;
            for (ZipEntry e; (e = files.getNextEntry()) != null; ) {
                String name = e.getName().toLowerCase(Locale.ROOT);
                if (!e.isDirectory() && (name.endsWith(".bin") || name.endsWith(".md") || name.endsWith(".gen"))) { save(files, out); return out; }
                name = e.getName().substring(e.getName().lastIndexOf('/') + 1);      // only ever the file's own name, so it can't leave the folder
                boolean photo = PHOTO.matcher(name).matches(), title = name.equals("title.png");
                if (e.isDirectory() || !photo && !title && !LOGO.matcher(name).matches() || pictures == 2000) continue;
                File folder = new File(getExternalFilesDir(null), "data/pwhl/roster/" + (title ? "" : photo ? "photos" : "logos"));
                if (!folder.isDirectory() && !folder.mkdirs()) throw new IOException();
                save(files, new File(folder, name));
                pictures++;
            }
            if (pictures > 0) return new File(getCacheDir(), "pictures-" + pictures + ".added");      // the launcher says so, going by the name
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
