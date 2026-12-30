package io.github.wylew.nhl94;

import java.util.ArrayDeque;

/**
 * Turns one thumb on a touch surface into the console's buttons. No Android in here, so tools/ThumbTest.java can test it on a PC.
 *
 * In a match:  slide = skate (the center follows the thumb, so turning back is instant)
 *              tap = B: pass, or switch player
 *              flick and lift = C: shoot, or burst. It aims where you flick, and a faster flick winds up longer
 *              press a key down = C for as long as it's held, while the same thumb keeps steering. Only on a real keyboard
 * In menus:    slide = move a step at a time, tap or press = Start
 *
 * Distances are in millimeters, because thumbs are the same size on every screen. Times are in milliseconds.
 */
final class Thumb {
    static final int UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, A = 16, B = 32, C = 64, START = 128;
    /** Clockwise from up, like the game counts them. */
    static final int[] WAYS = { UP, UP | RIGHT, RIGHT, DOWN | RIGHT, DOWN, DOWN | LEFT, LEFT, UP | LEFT };

    static final float DEAD = 1.8f, REACH = 6.5f, STEADY = 8;           // center, how far the center lets you go, degrees of stickiness
    static final float TAP_MOVE = 2.2f; static final long TAP_TIME = 190;
    static final float FLICK_SLOW = 130, FLICK_FAST = 520, FLICK_MOVE = 4;      // mm a second, and mm
    static final long SHOT_SHORT = 50, SHOT_LONG = 340;                 // the game winds a shot up over about 20 frames
    static final long TAP_PRESS = 70, COAST = 300, MENU_PRESS = 60;
    static final float MENU_STEP = 7;

    private final float mm;             // pixels in one
    private final boolean gestures;     // false: only the skating, for when the other thumb has buttons
    private boolean menu, touching, clicked, keyDown;
    private float x0, y0, startX, startY, farthest;
    private long keyAt, downAt, wayUntil, bUntil, cUntil, menuNext;
    private int way = -1, menuNow;
    private final float[] px = new float[32], py = new float[32]; private final long[] pt = new long[32]; private int points;
    private final ArrayDeque<Integer> steps = new ArrayDeque<>();

    /** For drawing: what the last gesture was, and when. */
    String did = ""; long didAt;

    Thumb(float pixelsPerMm, boolean gestures) { mm = pixelsPerMm; this.gestures = gestures; }

    /** Call when the game goes from a match to a menu or back. */
    void setMenu(boolean on) {
        if (menu == on) return;
        menu = on; steps.clear(); menuNow = 0; bUntil = cUntil = wayUntil = 0; way = -1; clicked = true;    // what's under way counts for nothing
        if (touching && points > 0) { x0 = px[(points - 1) & 31]; y0 = py[(points - 1) & 31]; }
    }

    boolean touching() { return touching; }
    float centerX() { return x0; }
    float centerY() { return y0; }
    /** 0 to 7 clockwise from up, or -1. */
    int way() { return way; }

    void down(float x, float y, long t) {
        if (!touching) { touching = true; clicked = keyDown; points = 0; farthest = 0; downAt = t; x0 = startX = x; y0 = startY = y; }
        sample(x, y, t);
    }

    void move(float x, float y, long t) {
        if (!touching) { down(x, y, t); return; }
        sample(x, y, t);
        farthest = Math.max(farthest, dist(x - startX, y - startY));
        float dx = x - x0, dy = y - y0, d = dist(dx, dy);
        if (menu) {
            for (; d >= MENU_STEP; d -= MENU_STEP) {        // what's left over counts towards the next one
                steps.add(Math.abs(dx) > Math.abs(dy) ? (dx > 0 ? RIGHT : LEFT) : (dy > 0 ? DOWN : UP));
                x0 += dx * MENU_STEP / dist(dx, dy); y0 += dy * MENU_STEP / dist(dx, dy);
            }
            return;
        }
        if (d > REACH) { float k = REACH / d; x0 = x - dx * k; y0 = y - dy * k; }      // drag the center along
        if (d > DEAD) way = nearest(dx, dy, way);
    }

    void up(float x, float y, long t) {
        if (!touching) return;
        move(x, y, t); touching = false; wayUntil = t + COAST;
        if (!gestures || clicked || keyDown) return;
        if (t - downAt <= TAP_TIME && farthest < TAP_MOVE) { if (menu) steps.add(START); else bUntil = t + TAP_PRESS; note(menu ? "CHOOSE" : "PASS", t); return; }
        if (menu) return;
        // how fast the thumb was going as it left
        int last = points - 1, from = last;
        while (from > 0 && last - from < 31 && t - pt[(from - 1) & 31] <= 70) from--;
        float dx = px[last & 31] - px[from & 31], dy = py[last & 31] - py[from & 31], d = dist(dx, dy); long dt = Math.max(8, t - pt[from & 31]);
        float speed = d * 1000 / dt;
        if (d < FLICK_MOVE * 0.6f || farthest < FLICK_MOVE || speed < FLICK_SLOW) return;
        float power = Math.min(1, (speed - FLICK_SLOW) / (FLICK_FAST - FLICK_SLOW));
        cUntil = t + SHOT_SHORT + (long) (power * (SHOT_LONG - SHOT_SHORT));
        way = nearest(dx, dy, -1); wayUntil = cUntil + 80;              // keep aiming until the stick comes down
        note("SHOOT " + Math.round(power * 100) + "%", t);
    }

    void cancel() { touching = false; way = -1; wayUntil = 0; }

    /** A key on the keyboard went down or up, whichever letter it was. */
    void key(boolean down, long t) {
        if (down == keyDown) return;
        keyDown = down; clicked = true; if (down) keyAt = t;
        if (menu) { if (down) { steps.add(START); note("CHOOSE", t); } return; }
        if (down) note("SHOOT", t); else cUntil = Math.max(cUntil, keyAt + SHOT_SHORT);       // the game looks once a frame
    }

    /** What the thumb is doing now is more than a tap or a flick, whatever it looks like when it lifts. */
    void notATap() { clicked = true; }

    /** The buttons that are down at this moment. */
    int held(long t) {
        if (menu) {
            if (t >= menuNext) { if (menuNow != 0) { menuNow = 0; menuNext = t + MENU_PRESS; } else if (!steps.isEmpty()) { menuNow = steps.poll(); menuNext = t + MENU_PRESS; } }
            return menuNow;
        }
        if (!touching && t >= wayUntil) way = -1;
        return (way < 0 ? 0 : WAYS[way]) | (t < bUntil ? B : 0) | (keyDown || t < cUntil ? C : 0);
    }

    private void note(String s, long t) { did = s; didAt = t; }
    private void sample(float x, float y, long t) { px[points & 31] = x; py[points & 31] = y; pt[points & 31] = t; points++; }
    private float dist(float dx, float dy) { return (float) Math.sqrt(dx * dx + dy * dy) / mm; }

    /** The closest of eight directions. The one it already has reaches a little further, so it doesn't flicker on a border. */
    static int nearest(float dx, float dy, int now) {
        double angle = Math.toDegrees(Math.atan2(dx, -dy));
        if (now >= 0) { double off = Math.abs(((angle - now * 45) % 360 + 540) % 360 - 180); if (off < 22.5 + STEADY) return now; }
        return (int) Math.floorMod(Math.round(angle / 45), 8L);
    }
}
