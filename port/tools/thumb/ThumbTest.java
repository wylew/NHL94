package io.github.wylew.nhl94;

import java.util.Random;

/** Tests Thumb with made-up thumb movements, or writes one out as an input script for the player.
 *  javac -d /tmp/thumb android/app/src/main/java/io/github/wylew/nhl94/Thumb.java tools/thumb/ThumbTest.java
 *  java -cp /tmp/thumb io.github.wylew.nhl94.ThumbTest [script name] */
public class ThumbTest {
    static final float MM = 16;         // pixels, about what a 415 ppi screen has
    static int bad, checks;
    final Thumb thumb; final StringBuilder script = new StringBuilder(); long t; int now, seen, last, wait; float x = 500, y = 500; final Random shake = new Random(4);
    ThumbTest(boolean gestures) { thumb = new Thumb(MM, gestures); }

    static void check(boolean ok, String what) { checks++; if (!ok) { bad++; System.out.println("FAILED: " + what); } }
    /** Runs the clock, reading the buttons every frame like the app does. Returns every button seen. */
    int run(long ms) { int all = 0; for (long end = t + ms; t < end; ) { t += 4; if (t % 16 == 0) { now = thumb.held(t); frame(); all |= now; } } return all; }
    void frame() {
        if (now != last) {
            if (wait > 0) script.append("WAIT ").append(wait).append('\n');
            wait = 0;
            String[] n = { "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "C", "START" };
            for (int i = 0; i < 8; i++) if (((now ^ last) >> i & 1) != 0) script.append((now >> i & 1) != 0 ? "HOLD " : "RELEASE ").append(n[i]).append('\n');
            last = now;
        }
        wait++;
    }
    int slide(float mmX, float mmY, long ms) {      // with the shake of a real thumb
        float fx = x, fy = y; int all = 0; long n = Math.max(1, ms / 8);
        for (long i = 1; i <= n; i++) { x = fx + mmX * MM * i / n; y = fy + mmY * MM * i / n; all |= run(8); thumb.move(x + (shake.nextFloat() - .5f) * 3, y + (shake.nextFloat() - .5f) * 3, t); }
        return all;
    }
    void touch() { thumb.down(x, y, t); }
    void lift() { thumb.up(x, y, t); }
    int tap() { touch(); int all = run(70); lift(); return all | run(120); }
    /** How long C stays down from here, in frames. */
    int shotFrames() { int n = 0; for (int i = 0; i < 60; i++) { run(16); if ((now & Thumb.C) != 0) n++; } return n; }

    static void tests() {
        float s = .7071f; float[][] to = { { 0, -1 }, { s, -s }, { 1, 0 }, { s, s }, { 0, 1 }, { -s, s }, { -1, 0 }, { -s, -s } };
        for (int d = 0; d < 8; d++) {
            ThumbTest h = new ThumbTest(true); h.run(100); h.touch(); int all = h.slide(to[d][0] * 5, to[d][1] * 5, 150); h.run(200);
            check(h.now == Thumb.WAYS[d], "slide " + d + " skates that way, got " + h.now); check((all & (Thumb.B | Thumb.C)) == 0, "sliding presses nothing else");
            h.slide(-to[d][0] * 11, -to[d][1] * 11, 250); h.run(32); check(h.now == Thumb.WAYS[(d + 4) % 8], "turning back from " + d + ", got " + h.now);
            h.run(400); check(h.now == Thumb.WAYS[(d + 4) % 8], "keeps skating while the thumb rests");
            h.lift(); h.run(200); check(h.now == Thumb.WAYS[(d + 4) % 8], "coasts just after lifting"); int c = h.run(400); check((c & Thumb.C) == 0, "a still lift is no shot"); check(h.now == 0, "then lets go");
            h = new ThumbTest(true); h.run(100); h.touch(); h.slide(to[d][0] * 14, to[d][1] * 14, 45); h.lift(); h.run(32);
            check(h.now == (Thumb.C | Thumb.WAYS[d]), "flick " + d + " shoots there, got " + h.now);
        }
        ThumbTest h = new ThumbTest(true); h.run(100); check(h.tap() == Thumb.B, "a tap passes"); check(h.now == 0, "and lets go");
        h.touch(); h.slide(6, 0, 200); h.run(300); h.lift(); h.run(60); int all = h.tap(); check((all & (Thumb.B | Thumb.RIGHT)) == (Thumb.B | Thumb.RIGHT) && (all & Thumb.C) == 0, "tapping mid-stride passes the way he's skating, got " + all);
        h = new ThumbTest(true); h.run(100); h.touch(); h.slide(9, 0, 60); h.lift(); int soft = h.shotFrames(); h.touch(); h.slide(26, 0, 45); h.lift(); int hard = h.shotFrames();
        check(soft >= 3 && soft < hard, "faster flicks wind up longer: " + soft + " then " + hard); check(hard >= 20 && hard <= 23, "a full one is about 21 frames, got " + hard);
        h = new ThumbTest(true); h.run(100); h.touch(); h.slide(0, -6, 200); h.thumb.key(true, h.t); h.run(300); check(h.now == (Thumb.UP | Thumb.C), "pressing a key shoots while skating, got " + h.now);
        h.slide(8, 6, 120); h.run(40); check((h.now & Thumb.C) != 0 && (h.now & Thumb.RIGHT) != 0, "and can aim meanwhile, got " + h.now);
        h.thumb.key(false, h.t); h.run(60); check((h.now & Thumb.C) == 0, "until it's let go"); h.slide(14, 0, 45); h.lift(); check((h.run(200) & (Thumb.B | Thumb.C)) == 0, "lifting after a press isn't another shot");
        h = new ThumbTest(true); h.thumb.setMenu(true); h.run(100); h.touch(); all = 0; int steps;
        h.slide(0, 23, 300); for (int i = 0; i < 40; i++) { h.run(16); all |= h.now; }
        h.lift(); check((all & ~Thumb.DOWN) == 0, "menus: only down"); h.script.setLength(0);
        h = new ThumbTest(true); h.thumb.setMenu(true); h.run(100); h.touch(); h.slide(0, 23, 300); h.run(900); h.lift(); h.run(300); steps = h.script.toString().split("HOLD DOWN", -1).length - 1; check(steps == 3, "menus: 23 mm is 3 steps, got " + steps);
        { Thumb few = new Thumb(MM, true); few.setMenu(true); few.down(0, 0, 0); few.move(0, -13 * MM, 50); few.move(0, -24 * MM, 100); int n = 0, was = 0;
          for (long k = 100; k < 1500; k += 16) { int b = few.held(k); if (b == Thumb.UP && was == 0) n++; was = b; } check(n == 3, "menus: the same steps from a phone that reports few points, got " + n); }
        check(h.tap() == Thumb.START, "menus: a tap chooses"); h.thumb.key(true, h.t); check(h.run(200) == Thumb.START, "menus: so does a key"); h.thumb.key(false, h.t); check(h.run(200) == 0, "once");
        h = new ThumbTest(false); h.run(100); check(h.tap() == 0, "two thumbs: the skating side has no taps"); h.touch(); h.slide(20, 0, 45); h.lift(); check((h.run(200) & Thumb.C) == 0, "or flicks");
        // a minute of ordinary steering: turns every so often, no lifting. Nothing but the D-pad may come out, and no flicker: on a border it may settle once.
        h = new ThumbTest(true); Random r = new Random(9); h.touch(); all = 0; int changes = 0;
        for (int i = 0; i < 120; i++) { double a = r.nextDouble() * 6.283; all |= h.slide((float) Math.cos(a) * 9, (float) Math.sin(a) * 9, 180); all |= h.slide(0, 0, 64); int c = h.now; int here = 0; for (int k = 0; k < 60; k++) { all |= h.slide(0, 0, 16); if (h.now != c) { here++; c = h.now; } } if (here > 1) changes += here; }
        check((all & 0xF0) == 0, "a minute of steering shoots or passes by itself: " + all); check(changes == 0, "direction flickers while the thumb rests: " + changes);
        System.out.println(checks - bad + " of " + checks + " checks passed");
    }

    public static void main(String[] args) {
        if (args.length == 0) { tests(); System.exit(bad == 0 ? 0 : 1); }
        ThumbTest h = new ThumbTest(true); h.run(400);
        switch (args[0]) {
            case "none": h.run(1600); break;
            case "tap": h.tap(); break;
            case "soft": h.touch(); h.slide(0, 9, 60); h.lift(); break;
            case "hard": h.touch(); h.slide(0, 26, 45); h.lift(); break;
            case "press": h.touch(); h.slide(0, 6, 150); h.thumb.key(true, h.t); h.run(300); h.thumb.key(false, h.t); break;
            case "skate": h.touch(); h.slide(6, 0, 150); h.run(900); break;
            case "menu": h.thumb.setMenu(true); h.run(100); h.touch(); h.slide(0, 15, 250); h.lift(); h.run(400); h.tap(); break;
        }
        h.run(1600); System.out.print(h.script);
    }
}
