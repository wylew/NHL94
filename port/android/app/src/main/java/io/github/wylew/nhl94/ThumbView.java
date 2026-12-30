package io.github.wylew.nhl94;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.SystemClock;
import android.view.Choreographer;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;

import org.libsdl.app.SDLActivity;

/**
 * The space under an upright picture, for playing with a thumb. Thumb.java makes sense of the movements.
 * A touch-sensitive keyboard does the same without covering the screen: its touches arrive in keyboardTouch, its keys in keyboardKey.
 */
@SuppressLint("ViewConstructor")
class ThumbView extends View implements Choreographer.FrameCallback {
    /** Says whether a match is being played, as opposed to any kind of menu. */
    interface Scene { boolean playing(); }

    private static final int MENU = 256, BACK = 512;
    private static final int[] KEYS = { KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_Z,
            KeyEvent.KEYCODE_X, KeyEvent.KEYCODE_C, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_GRAVE, KeyEvent.KEYCODE_ESCAPE };
    private static final float KEYBOARD_MM = 70;        // how wide a phone's keyboard is, if it doesn't say

    private final float dp = getResources().getDisplayMetrics().density, mm = getResources().getDisplayMetrics().xdpi / 25.4f;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Scene scene; private final boolean two, launcher;
    private final Thumb thumb;
    private final RectF[] bar; private final int[] barButtons; private final String[] barNames;
    private float top;                                  // where the thumb's space starts, under the bar
    private int thumbPointer = -1, screenHeld, keysHeld, sent, letters;     // letters: how many keys that shoot are down
    private int quick; private long quickUntil;         // the game looks once a frame, so a very quick press has to last a few
    private boolean playing, byKeyboard, running;

    ThumbView(Context context, boolean two, boolean launcher, Scene scene) {
        super(context); setFocusable(false); this.two = two; this.scene = scene; this.launcher = launcher; thumb = new Thumb(mm, !two); thumb.setMenu(true);
        barButtons = launcher ? new int[] { BACK } : new int[] { MENU, Thumb.A, Thumb.START }; barNames = launcher ? new String[] { "BACK" } : new String[] { "MENU", "A", "START" };
        bar = new RectF[barButtons.length]; for (int i = 0; i < bar.length; i++) bar[i] = new RectF();
    }

    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); running = true; Choreographer.getInstance().postFrameCallback(this); }
    @Override protected void onDetachedFromWindow() { running = false; letGo(); super.onDetachedFromWindow(); }
    @Override public void onWindowFocusChanged(boolean focused) { super.onWindowFocusChanged(focused); if (!focused) letGo(); }
    private void letGo() { thumb.cancel(); thumb.key(false, 0); thumbPointer = -1; screenHeld = keysHeld = letters = quick = 0; send(0); }

    @Override
    protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        float high = Math.min(34 * dp, h * 0.24f), gap = 8 * dp, wide = 84 * dp;
        for (int i = 0; i < bar.length; i++) { float x = bar.length == 1 ? gap * 2 : gap * 2 + (w - gap * 4 - wide) * i / (bar.length - 1); bar[i].set(x, gap, x + wide, gap + high); }
        top = high + gap * 2;
    }

    /** Once a frame: what should be down now? */
    @Override
    public void doFrame(long nanos) {
        if (!running) return;
        boolean now = scene.playing();
        if (now != playing) { playing = now; thumb.setMenu(!now); invalidate(); }
        long t = SystemClock.uptimeMillis();
        send(thumb.held(t) | screenHeld | keysHeld | (t < quickUntil ? quick : 0));
        if (thumb.touching() || t - thumb.didAt < 1200) invalidate();
        Choreographer.getInstance().postFrameCallback(this);
    }
    private void atLeast(int buttons) { long t = SystemClock.uptimeMillis(); quick = buttons | (t < quickUntil ? quick : 0); quickUntil = t + 60; }
    private void send(int now) {
        int changed = now ^ sent; sent = now; if (changed == 0) return;
        for (int i = 0; i < KEYS.length; i++) if ((changed >> i & 1) != 0) { if ((now >> i & 1) != 0) SDLActivity.onNativeKeyDown(KEYS[i]); else SDLActivity.onNativeKeyUp(KEYS[i]); }
        invalidate();
    }

    // ---- the screen ----
    private int zone(float x, float y) {        // what a finger does there, or 0 where it's the thumb that steers
        for (int i = 0; i < bar.length; i++) if (y < top && x > bar[i].left - 6 * dp && x < bar[i].right + 6 * dp) return barButtons[i];
        if (!two || x < getWidth() / 2f) return 0;
        return !playing ? Thumb.START : y < top + (getHeight() - top) / 2 ? Thumb.C : Thumb.B;
    }

    @SuppressLint("ClickableViewAccessibility")
    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked(), index = e.getActionIndex(); long t = e.getEventTime(); byKeyboard = false;
        if (action == MotionEvent.ACTION_CANCEL) { thumb.cancel(); thumbPointer = -1; screenHeld = 0; return true; }
        boolean lifting = action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP, landing = action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN;
        if (landing && thumbPointer < 0 && e.getY(index) >= top && zone(e.getX(index), e.getY(index)) == 0) { thumbPointer = e.getPointerId(index); thumb.down(e.getX(index), e.getY(index), t); }
        else if (landing) atLeast(zone(e.getX(index), e.getY(index)));
        int held = 0;
        for (int i = 0; i < e.getPointerCount(); i++) {
            if (e.getPointerId(i) == thumbPointer) {
                for (int h = 0; h < e.getHistorySize(); h++) thumb.move(e.getHistoricalX(i, h), e.getHistoricalY(i, h), e.getHistoricalEventTime(h));
                if (lifting && i == index) { thumb.up(e.getX(i), e.getY(i), t); thumbPointer = -1; } else if (!landing || i != index) thumb.move(e.getX(i), e.getY(i), t);
            } else if (!(lifting && i == index)) held |= zone(e.getX(i), e.getY(i));
        }
        screenHeld = held; return true;
    }

    // ---- a touch-sensitive keyboard ----
    /** A thumb sliding over the keys, without pressing them. Returns false for anything else. */
    boolean keyboardTouch(MotionEvent e) {
        if (!e.isFromSource(InputDevice.SOURCE_TOUCHPAD)) return false;
        int action = e.getActionMasked(), index = e.getActionIndex(); long t = e.getEventTime(); byKeyboard = true;
        if (action == MotionEvent.ACTION_CANCEL) { thumb.cancel(); thumbPointer = -1; return true; }
        InputDevice.MotionRange x = range(e, MotionEvent.AXIS_X), y = range(e, MotionEvent.AXIS_Y);
        float left = x == null ? 0 : x.getMin(), wide = x == null || x.getRange() <= 0 ? 1080 : x.getRange();
        float sx = mm * (x != null && x.getResolution() > 0 ? 1 / x.getResolution() : KEYBOARD_MM / wide), sy = y != null && y.getResolution() > 0 ? mm / y.getResolution() : sx;
        boolean lifting = action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP;
        if ((action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) && thumbPointer < 0 && (!two || e.getX(index) - left < wide / 2)) {
            thumbPointer = e.getPointerId(index); thumb.down(e.getX(index) * sx, e.getY(index) * sy, t); return true;
        }
        int i = thumbPointer < 0 ? -1 : e.findPointerIndex(thumbPointer);
        if (i < 0) return true;
        for (int h = 0; h < e.getHistorySize(); h++) thumb.move(e.getHistoricalX(i, h) * sx, e.getHistoricalY(i, h) * sy, e.getHistoricalEventTime(h));
        if (lifting && i == index) { thumb.up(e.getX(i) * sx, e.getY(i) * sy, t); thumbPointer = -1; } else thumb.move(e.getX(i) * sx, e.getY(i) * sy, t);
        return true;
    }
    private static InputDevice.MotionRange range(MotionEvent e, int axis) { return e.getDevice() == null ? null : e.getDevice().getMotionRange(axis, e.getSource()); }

    /** A key pressed all the way. Which letter it is doesn't matter, so it can be whichever is under the thumb. */
    boolean keyboardKey(KeyEvent e) {
        int code = e.getKeyCode(); boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        int button = code == KeyEvent.KEYCODE_SPACE ? Thumb.B : code == KeyEvent.KEYCODE_ENTER ? Thumb.START : 0;
        if (button == 0 && !e.isPrintingKey() && code != KeyEvent.KEYCODE_DEL) return false;
        if (e.getRepeatCount() > 0) return true;
        if (button != 0) { keysHeld = down ? keysHeld | button : keysHeld & ~button; if (down) atLeast(button); if (thumb.touching()) thumb.notATap(); return true; }
        letters = Math.max(0, letters + (down ? 1 : -1)); thumb.key(letters > 0, e.getEventTime());
        return true;
    }

    // ---- looks ----
    @Override
    protected void onDraw(Canvas canvas) {
        int w = getWidth(), h = getHeight(); canvas.drawColor(0xFF0D1222);
        for (int i = 0; i < bar.length; i++) {
            RectF r = bar[i]; boolean on = (sent & barButtons[i]) != 0; float c = r.height() / 2;
            fill(on ? 0xFFF8C448 : 0xFF1E2740); canvas.drawRoundRect(r, c, c, paint); words(canvas, barNames[i], r.centerX(), r.centerY() + r.height() * 0.15f, r.height() * 0.42f, on ? 0xFF0D1222 : 0xFFF0F6FF);
        }
        if (h - top > 45 * mm) keys(canvas, w, h);
        if (two) {
            float half = top + (h - top) / 2, x = w / 2f, big = Math.min(26 * dp, (h - top) / 6);
            if (!playing) panel(canvas, x, top, w, h, "CHOOSE", big, Thumb.START); else { panel(canvas, x, top, w, half, "SHOOT", big, Thumb.C); panel(canvas, x, half, w, h, "PASS", big, Thumb.B); }
        }
        float room = two ? w / 2f : w, midY = top + (h - top) / 2; long ago = SystemClock.uptimeMillis() - thumb.didAt;
        if (thumb.touching() || thumb.way() >= 0) {
            float cx = byKeyboard ? room / 2 : thumb.centerX(), cy = byKeyboard ? midY : thumb.centerY(), r = Thumb.REACH * mm;
            line(0x90F0F6FF); canvas.drawCircle(cx, cy, r, paint);
            if (thumb.way() >= 0 && playing) { double a = Math.toRadians(thumb.way() * 45); fill(0xFFF8C448); canvas.drawCircle(cx + (float) Math.sin(a) * r, cy - (float) Math.cos(a) * r, r * 0.28f, paint); }
        } else if (ago > 900) {
            float size = 13 * dp; String[] hint = two ? new String[] { playing ? "Slide to skate" : "Slide to move" } : playing ? new String[] { "Slide to skate", "Tap to pass or switch", "Flick to shoot or burst" } : new String[] { "Slide to move", "Tap to choose" };
            for (int i = 0; i < hint.length; i++) words(canvas, hint[i], room / 2, midY + (i - (hint.length - 1) / 2f) * size * 1.7f + size * 0.35f, size, 0xB0F0F6FF);
        }
        if (ago < 900 && !thumb.did.isEmpty()) words(canvas, thumb.did, room / 2, top + 20 * dp, 18 * dp, 0xFFF8C448);
    }
    /** Stands in for a phone's keyboard, to get a feel for the reach. */
    private void keys(Canvas canvas, int w, int h) {
        float key = w / 10f, y = top + (h - top - key * 3) / 2; line(0x28F0F6FF);
        for (int r = 0; r < 3; r++) for (int i = 0, n = new int[] { 10, 9, 7 }[r]; i < n; i++) { float x = (w - n * key) / 2 + i * key, in = key * 0.07f; canvas.drawRoundRect(x + in, y + r * key + in, x + key - in, y + (r + 1) * key - in, key * 0.2f, key * 0.2f, paint); }
    }
    private void panel(Canvas canvas, float l, float t, float r, float b, String s, float size, int button) {
        boolean on = (sent & button) != 0; float in = 5 * dp; fill(on ? 0xFFF8C448 : 0xFF1E2740); canvas.drawRoundRect(l + in, t + in, r - in, b - in, 14 * dp, 14 * dp, paint);
        words(canvas, s, (l + r) / 2, (t + b) / 2 + size * 0.35f, size, on ? 0xFF0D1222 : 0xFFF0F6FF);
    }
    private void fill(int color) { paint.setStyle(Paint.Style.FILL); paint.setColor(color); }
    private void line(int color) { paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(1.5f * dp); paint.setColor(color); }
    private void words(Canvas canvas, String s, float x, float y, float size, int color) { fill(color); paint.setTextAlign(Paint.Align.CENTER); paint.setTypeface(Typeface.DEFAULT_BOLD); paint.setTextSize(size); canvas.drawText(s, x, y, paint); }
}
