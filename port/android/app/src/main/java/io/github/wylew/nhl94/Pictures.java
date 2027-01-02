package io.github.wylew.nhl94;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.ConnectivityManager;
import android.net.Uri;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Iterator;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

/**
 * Gets the players' photos and the logos for this phone's own copy of the game: by itself the first time, and when asked to. Photos come from the league's
 * statistics service, or from Wikipedia. launcher/faces.cpp finds each face and makes them all the same size. tools/get_pictures.py
 * does the same on a computer.
 */
final class Pictures {
    interface Progress { void tell(String news); }

    private static final int SIZE = 240, NONE = 0, GOOD = 2;      // launcher/faces.h
    private static final int BIGGEST = 32 << 20, ENOUGH = 1400;
    private static final String[] LOGOS = { "BOS:1.png", "DET:10.png", "HAM:11.png", "MIN:2.jpg", "MTL:3.png", "NY:4.png", "OTT:5.png", "SJ:13.png",
        "SEA:8.png", "TOR:6.png", "VAN:9.png", "VGS:12.png" };
    private static volatile boolean running, stop;

    private String assets = "https://assets.leaguestat.com/pwhl",
        media = "https://lscluster.hockeytech.com/feed/index.php?feed=modulekit&key=446521baf8c38984&client_code=pwhl&fmt=json&view=player&category=media&player_id=",
        wikipedia = "https://en.wikipedia.org/w/api.php?action=query&format=json&redirects=1&prop=pageimages%7Cextracts&piprop=original&exintro=1&explaintext=1&titles=",
        badge = "https://res.cloudinary.com/pwhl-low/image/upload/c_fit,h_600,w_600/f_png/PWHL_Logo_Lockup_White_z8mr75";
    private final AtomicInteger answers = new AtomicInteger();

    private Pictures() { }

    /** Her head and shoulders in out, or NONE. The launcher's own library has it. */
    static native int fit(int[] pixels, int w, int h, int[] out);

    static void stop() { stop = true; }

    /** Starts getting them, unless that's going on already. Progress is told from another thread. */
    static void start(Context context, boolean byItself, Progress progress) {
        synchronized (Pictures.class) { if (running) return; running = true; stop = false; }
        Context app = context.getApplicationContext();
        new Thread(() -> {
            try { new Pictures().run(app, byItself, progress); }
            catch (IOException | InterruptedException | RuntimeException e) { progress.tell("pictures-0-missing-0.got"); }
            finally { running = false; }
        }, "Pictures").start();
    }

    private void run(Context context, boolean byItself, Progress progress) throws IOException, InterruptedException {
        File roster = new File(context.getExternalFilesDir(null), "data/pwhl/roster"), photos = new File(roster, "photos"), logos = new File(roster, "logos");
        if (!photos.isDirectory() && !photos.mkdirs() || !logos.isDirectory() && !logos.mkdirs()) throw new IOException();
        File test = new File(context.getExternalFilesDir(null), "pictures_test.txt");       // android/try_it.sh's stand-in, on the computer running the emulator
        if (test.exists()) { assets = "http://10.0.2.2:8125"; media = assets + "/media/"; wikipedia = assets + "/wiki/"; badge = assets + "/badge"; }

        List<String[]> players = new ArrayList<>();        // id, team, number, name
        try (BufferedReader in = new BufferedReader(new InputStreamReader(context.getAssets().open("pwhl/roster_source.csv"), StandardCharsets.UTF_8))) {
            in.readLine();
            for (String line; (line = in.readLine()) != null; ) if (line.split(",").length > 3) players.add(line.split(","));
        }
        AtomicInteger done = new AtomicInteger(), found = new AtomicInteger();
        progress.tell("pictures-0-of-" + players.size() + ".getting");
        ExecutorService first = Executors.newFixedThreadPool(4);       // the logos: the launcher waits for them before it starts the game
        List<String[]> wanted = new ArrayList<>();
        wanted.add(new String[] { "PWHL", badge });
        for (String logo : LOGOS) wanted.add(new String[] { logo.split(":")[0], assets + "/logos/" + logo.split(":")[1] });
        for (String[] l : wanted) first.execute(() -> {
            if (stop || new File(logos, l[0] + ".png").exists() || new File(logos, l[0] + ".jpg").exists()) return;
            for (int i = 0; i < 2 && !stop; i++) {
                byte[] data = fetch(l[1]);
                if (data != null && decode(data) != null) { write(new File(logos, l[0] + (data[0] == (byte) 0x89 ? ".png" : ".jpg")), data); break; }
            }
        });
        first.shutdown();
        first.awaitTermination(10, TimeUnit.MINUTES);
        if (stop) { progress.tell("pictures-stopped.got"); return; }
        progress.tell("pictures-logos-tried.getting");
        if (byItself && new File(roster, "pictures.done").exists()) { progress.tell("pictures-only-logos.got"); return; }       // the photos came before
        ConnectivityManager network = context.getSystemService(ConnectivityManager.class);
        if (byItself && network != null && network.getActiveNetwork() != null && network.isActiveNetworkMetered()) { progress.tell("pictures-waiting.got"); return; }      // the photos are too much for someone's data plan

        ExecutorService pool = Executors.newFixedThreadPool(4);
        for (String[] p : players) pool.execute(() -> {
            if (stop) return;
            try { if (one(p, photos)) found.incrementAndGet(); }
            catch (RuntimeException | OutOfMemoryError e) { android.util.Log.w("NHL94", "No picture for " + p[3], e); }
            progress.tell("pictures-" + done.incrementAndGet() + "-of-" + players.size() + ".getting");
        });
        pool.shutdown();
        pool.awaitTermination(1, TimeUnit.HOURS);
        if (!stop && answers.get() * 10 >= players.size() * 9) write(new File(roster, "pictures.done"), new byte[] { '1' });       // if not, the launcher tries again next time
        if (stop) progress.tell("pictures-stopped.got");
        else progress.tell("pictures-" + found.get() + "-missing-" + (answers.get() == 0 ? 0 : players.size() - found.get()) + ".got");
    }

    /** Her pictures, best first, until there's a good one: the league's choice, its others from new to old, the small one, Wikipedia's. */
    private boolean one(String[] p, File photos) {
        int[] best = null;
        List<String> places = league(p[0]);
        places.add(assets + "/240x240/" + p[0] + ".jpg");
        for (int i = 0, asked = 0; !stop; i++) {
            if (i == places.size()) { if (asked++ > 0) break; places.addAll(wikipedia(p[3])); if (i == places.size()) break; }
            byte[] data = fetch(places.get(i));
            Bitmap picture = data == null ? null : decode(data);
            if (picture == null) continue;
            int w = picture.getWidth(), h = picture.getHeight();
            int[] pixels = new int[w * h], out = new int[SIZE * SIZE];
            picture.getPixels(pixels, 0, w, 0, 0, w, h);
            picture.recycle();
            int how = fit(pixels, w, h, out);
            if (how != NONE && (best == null || how == GOOD)) best = out;
            if (how == GOOD) break;
        }
        if (best == null || stop) return false;
        ByteArrayOutputStream jpg = new ByteArrayOutputStream();
        Bitmap.createBitmap(best, SIZE, SIZE, Bitmap.Config.ARGB_8888).compress(Bitmap.CompressFormat.JPEG, 95, jpg);
        File file = new File(photos, p[1] + "-" + p[2] + ".jpg");
        if (!write(file, jpg.toByteArray())) return false;
        new File(photos, p[1] + "-" + p[2] + ".png").delete();       // the game would use it first
        return true;
    }

    private List<String> league(String id) {
        List<String> places = new ArrayList<>();
        try {
            byte[] data = fetch(media + id);
            JSONObject kit = data == null ? null : new JSONObject(new String(data, StandardCharsets.UTF_8)).optJSONObject("SiteKit");
            if (kit == null) return places;
            answers.incrementAndGet();
            JSONArray all = kit.optJSONArray("Player");
            List<JSONObject> media = new ArrayList<>();
            for (int i = 0; all != null && i < all.length(); i++) {
                JSONObject m = all.optJSONObject(i);
                if (m != null && !m.optString("url").isEmpty() && !m.optString("deleted").equals("1") && !m.optString("title").toLowerCase(java.util.Locale.ROOT).contains("placeholder")) media.add(m);
            }
            Collections.sort(media, (a, b) -> {
                int first = b.optString("is_primary").compareTo(a.optString("is_primary"));
                return first != 0 ? first : Integer.compare(b.optInt("id"), a.optInt("id"));
            });
            for (JSONObject m : media) places.add(m.optString("url"));
        } catch (JSONException e) { /* then there are only the other places */ }
        return places;
    }

    private List<String> wikipedia(String name) {
        List<String> places = new ArrayList<>();
        for (String title : new String[] { name, name + " (ice hockey)" }) try {
            byte[] data = fetch(wikipedia + Uri.encode(title));
            JSONObject query = data == null ? null : new JSONObject(new String(data, StandardCharsets.UTF_8)).optJSONObject("query"), pages = query == null ? null : query.optJSONObject("pages");
            if (pages == null) continue;
            for (Iterator<String> i = pages.keys(); i.hasNext(); ) {
                JSONObject page = pages.optJSONObject(i.next()), original = page == null ? null : page.optJSONObject("original");
                if (original != null && page.optString("extract").contains("ice hockey")) places.add(original.optString("source"));       // not someone else of that name
            }
        } catch (JSONException e) { /* the next title, then */ }
        return places;
    }

    private static Bitmap decode(byte[] data) {
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inJustDecodeBounds = true;
        BitmapFactory.decodeByteArray(data, 0, data.length, o);
        if (o.outWidth < 1 || o.outHeight < 1) return null;
        for (o.inSampleSize = 1; Math.max(o.outWidth, o.outHeight) / (o.inSampleSize * 2) >= ENOUGH; ) o.inSampleSize *= 2;
        o.inJustDecodeBounds = false;
        o.inPreferredConfig = Bitmap.Config.ARGB_8888;
        return BitmapFactory.decodeByteArray(data, 0, data.length, o);
    }

    private static byte[] fetch(String address) {
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(address).openConnection();
            c.setConnectTimeout(15000);
            c.setReadTimeout(30000);
            c.setRequestProperty("User-Agent", "NHL94/1 (https://github.com/wylew/NHL94)");
            if (c.getResponseCode() != 200) return null;
            try (InputStream in = c.getInputStream()) {
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                byte[] block = new byte[65536];
                for (int n; (n = in.read(block)) > 0; ) { if (stop || out.size() + n > BIGGEST) return null; out.write(block, 0, n); }
                return out.toByteArray();
            }
        } catch (IOException | ClassCastException e) { return null; }
        finally { if (c != null) c.disconnect(); }
    }

    /** Whole or not at all, in case the game is reading them. */
    private static boolean write(File file, byte[] data) {
        File part = new File(file.getPath() + ".part");
        try (OutputStream out = new FileOutputStream(part)) { out.write(data); } catch (IOException e) { return false; }
        return part.renameTo(file);
    }
}
