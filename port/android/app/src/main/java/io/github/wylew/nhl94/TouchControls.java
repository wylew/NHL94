package io.github.wylew.nhl94;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;

import org.libsdl.app.SDLActivity;

/** Buttons over the game, for playing without a controller. They press the same keys as a keyboard. */
@SuppressLint("ViewConstructor")
class TouchControls extends View {
    private static final int UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, A = 16, B = 32, C = 64, START = 128, MENU = 256;
    private static final int[] KEYS = { KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT,
            KeyEvent.KEYCODE_Z, KeyEvent.KEYCODE_X, KeyEvent.KEYCODE_C, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_GRAVE };

    private final float dp = getResources().getDisplayMetrics().density;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF start = new RectF(), menu = new RectF();
    private float padX, padY, padR, buttonR, row, ax, ay, bx, by, cx, cy;
    private int held, padPointer = -1;
    private boolean shown = true;

    private static final long SHORTEST = 50;
    private final long[] since = new long[KEYS.length];
    private final Runnable[] letGo = new Runnable[KEYS.length];

    TouchControls(Context context) {
        super(context); setFocusable(false);
        for (int i = 0; i < KEYS.length; i++) { int key = KEYS[i]; letGo[i] = () -> SDLActivity.onNativeKeyUp(key); }
    }

    void setShown(boolean show) {
        if (show == shown) return;
        shown = show;
        if (!show) { padPointer = -1; press(0); }
        invalidate();
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        float unit = Math.min(dp, h / 360f);        // the same reach on every phone, but never too big for the screen
        padR = 72 * unit; buttonR = 35 * unit; row = 34 * unit;
        padX = padR + 30 * unit; padY = h - padR - 26 * unit;
        cx = w - buttonR - 26 * unit; cy = h - buttonR - 96 * unit;
        bx = cx - 76 * unit; by = cy + 36 * unit;
        ax = bx - 78 * unit; ay = by + 22 * unit;
        float top = 12 * unit;
        menu.set(30 * unit, top, 106 * unit, top + row);        // in the corners, clear of the game's menu
        start.set(w - 106 * unit, top, w - 30 * unit, top + row);
    }

    private static boolean near(float x, float y, float cx, float cy, float r) { return (x - cx) * (x - cx) + (y - cy) * (y - cy) < r * r; }

    private int buttonsAt(float x, float y) {
        float reach = buttonR * 1.25f, slop = 10 * dp;
        if (x > menu.left - slop && x < menu.right + slop && y < menu.bottom + slop) return MENU;
        if (x > start.left - slop && x < start.right + slop && y < start.bottom + slop) return START;
        return (near(x, y, ax, ay, reach) ? A : 0) | (near(x, y, bx, by, reach) ? B : 0) | (near(x, y, cx, cy, reach) ? C : 0);
    }

    /** Eight directions around the middle of the pad, wherever the thumb slides to. */
    private int directionAt(float x, float y) {
        float dx = x - padX, dy = y - padY;
        if (near(x, y, padX, padY, padR * 0.22f)) return 0;
        double slice = Math.toDegrees(Math.atan2(dy, dx));
        return (Math.abs(slice) < 67.5 ? RIGHT : 0) | (Math.abs(slice) > 112.5 ? LEFT : 0) | (slice > 22.5 && slice < 157.5 ? DOWN : 0) | (slice < -22.5 && slice > -157.5 ? UP : 0);
    }

    @SuppressLint("ClickableViewAccessibility")
    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked(), lifted = action == MotionEvent.ACTION_POINTER_UP || action == MotionEvent.ACTION_UP ? e.getActionIndex() : -1;
        if (!shown) { if (action == MotionEvent.ACTION_DOWN) setShown(true); return true; }      // the first touch only brings the buttons back
        if (action == MotionEvent.ACTION_CANCEL) { padPointer = -1; press(0); return true; }
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            int i = e.getActionIndex();
            if (padPointer < 0 && near(e.getX(i), e.getY(i), padX, padY, padR * 1.5f)) padPointer = e.getPointerId(i);
        }
        int now = 0;
        for (int i = 0; i < e.getPointerCount(); i++) {
            if (i == lifted) { if (e.getPointerId(i) == padPointer) padPointer = -1; continue; }
            now |= e.getPointerId(i) == padPointer ? directionAt(e.getX(i), e.getY(i)) : buttonsAt(e.getX(i), e.getY(i));
        }
        press(now);
        return true;
    }

    /** The game looks at its keys once a frame, so even the quickest tap has to last a few. */
    private void key(int i, boolean down) {
        removeCallbacks(letGo[i]);
        long now = SystemClock.uptimeMillis();
        if (down) { SDLActivity.onNativeKeyDown(KEYS[i]); since[i] = now; }
        else if (now - since[i] >= SHORTEST) letGo[i].run();
        else postDelayed(letGo[i], SHORTEST - (now - since[i]));
    }

    private void press(int now) {
        int changed = now ^ held;
        if (changed == 0) return;
        for (int i = 0; i < KEYS.length; i++) if ((changed >> i & 1) != 0) key(i, (now >> i & 1) != 0);
        held = now;
        invalidate();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (!shown) return;
        fill(false); canvas.drawCircle(padX, padY, padR, paint);
        ring(); canvas.drawCircle(padX, padY, padR, paint);
        for (int i = 0; i < 4; i++) {       // right, down, left, up
            canvas.save(); canvas.rotate(i * 90, padX, padY);
            Path arrow = new Path(); float tip = padX + padR * 0.84f, back = padX + padR * 0.56f, half = padR * 0.19f;
            arrow.moveTo(tip, padY); arrow.lineTo(back, padY - half); arrow.lineTo(back, padY + half); arrow.close();
            fill((held & new int[] { RIGHT, DOWN, LEFT, UP }[i]) != 0); if ((held & new int[] { RIGHT, DOWN, LEFT, UP }[i]) == 0) paint.setColor(0xA0F0F6FF);
            canvas.drawPath(arrow, paint); canvas.restore();
        }
        round(canvas, ax, ay, "A", "", (held & A) != 0);
        round(canvas, bx, by, "B", "PASS", (held & B) != 0);
        round(canvas, cx, cy, "C", "SHOOT", (held & C) != 0);
        bar(canvas, menu, "MENU", (held & MENU) != 0);
        bar(canvas, start, "START", (held & START) != 0);
    }

    private void fill(boolean on) { paint.setStyle(Paint.Style.FILL); paint.setColor(on ? 0xD0F8C448 : 0x660D1222); }
    private void ring() { paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(1.5f * dp); paint.setColor(0x80F0F6FF); }
    private void words(Canvas canvas, String s, float x, float y, float size, boolean on) {
        paint.setStyle(Paint.Style.FILL); paint.setColor(on ? 0xFF0D1222 : 0xE0F0F6FF); paint.setTextAlign(Paint.Align.CENTER);
        paint.setTypeface(Typeface.DEFAULT_BOLD); paint.setTextSize(size); canvas.drawText(s, x, y, paint);
    }
    private void round(Canvas canvas, float x, float y, String letter, String job, boolean on) {
        fill(on); canvas.drawCircle(x, y, buttonR, paint); ring(); canvas.drawCircle(x, y, buttonR, paint);
        words(canvas, letter, x, y + buttonR * (job.isEmpty() ? 0.26f : 0.12f), buttonR * 0.74f, on);
        if (!job.isEmpty()) words(canvas, job, x, y + buttonR * 0.54f, buttonR * 0.3f, on);
    }
    private void bar(Canvas canvas, RectF r, String s, boolean on) {
        float c = r.height() / 2; fill(on); canvas.drawRoundRect(r, c, c, paint); ring(); canvas.drawRoundRect(r, c, c, paint);
        words(canvas, s, r.centerX(), r.centerY() + r.height() * 0.15f, r.height() * 0.42f, on);
    }
}
