package io.github.wylew.nhl94;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayDeque;
import java.util.Locale;

/** Shows what a keyboard tells apps when its keys are touched and pressed, because every maker does it differently. */
public class KeyboardCheckActivity extends Activity {
    private static final int LINES = 400;
    private final ArrayDeque<String> log = new ArrayDeque<>();
    private final StringBuilder devices = new StringBuilder();
    private TextView summary, text;
    private long first, touches, moves, presses, other;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        int pad = (int) (14 * getResources().getDisplayMetrics().density);
        LinearLayout all = new LinearLayout(this); all.setOrientation(LinearLayout.VERTICAL); all.setPadding(pad, pad * 2, pad, pad); all.setFitsSystemWindows(true);
        summary = new TextView(this); summary.setTextSize(15); all.addView(summary);
        Button share = new Button(this); share.setText("Share this report"); share.setFocusable(false); all.addView(share);
        share.setOnClickListener(v -> startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, report()), null)));
        text = new TextView(this); text.setTextSize(11); text.setTypeface(Typeface.MONOSPACE);
        ScrollView scroll = new ScrollView(this); scroll.setFocusable(false); scroll.addView(text); all.addView(scroll);
        setContentView(all);
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id); if (d == null) continue;
            devices.append(String.format(Locale.ROOT, "%d %s, sources %x, keyboard type %d%s\n", id, d.getName(), d.getSources(), d.getKeyboardType(), d.isVirtual() ? ", virtual" : ""));
            for (InputDevice.MotionRange r : d.getMotionRanges()) devices.append(String.format(Locale.ROOT, "   %s %.0f to %.0f, %.2f a mm, source %x\n", MotionEvent.axisToString(r.getAxis()), r.getMin(), r.getMax(), r.getResolution(), r.getSource()));
        }
        show();
    }

    private String report() { return Build.MANUFACTURER + " " + Build.MODEL + ", Android " + Build.VERSION.RELEASE + "\n" + devices + "\n" + String.join("\n", log); }
    private void show() {
        summary.setText("Slide a thumb over the keyboard without pressing, then press some keys, then do both at once.\n\nTouches: " + touches + " (" + moves + " movements)     Key presses: " + presses + "     Other: " + other);
        text.setText(devices + "\n" + String.join("\n", log));
    }
    private void add(long when, String line) {
        if (first == 0) first = when;
        log.addFirst(String.format(Locale.ROOT, "%6d %s", when - first, line)); if (log.size() > LINES) log.removeLast();
        show();
    }
    private void motion(String how, MotionEvent e) {
        int a = e.getActionMasked(); if (a == MotionEvent.ACTION_DOWN) touches++; else if (a == MotionEvent.ACTION_MOVE) moves++; else if (a != MotionEvent.ACTION_UP) other++;
        StringBuilder s = new StringBuilder(how + " device " + e.getDeviceId() + " source " + Integer.toHexString(e.getSource()) + " " + MotionEvent.actionToString(e.getAction()));
        for (int i = 0; i < e.getPointerCount(); i++) s.append(String.format(Locale.ROOT, " (%.0f, %.0f)", e.getX(i), e.getY(i)));
        if (a == MotionEvent.ACTION_SCROLL) s.append(String.format(Locale.ROOT, " scroll %.2f %.2f", e.getAxisValue(MotionEvent.AXIS_HSCROLL), e.getAxisValue(MotionEvent.AXIS_VSCROLL)));
        if (e.getHistorySize() > 0) s.append(" +").append(e.getHistorySize());
        add(e.getEventTime(), s.toString());
    }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) { motion("motion", e); return true; }
    @Override public boolean dispatchTouchEvent(MotionEvent e) { if (!e.isFromSource(InputDevice.SOURCE_TOUCHSCREEN)) motion("touch", e); return super.dispatchTouchEvent(e); }
    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK) return super.dispatchKeyEvent(e);
        if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) presses++;
        add(e.getEventTime(), "key device " + e.getDeviceId() + " source " + Integer.toHexString(e.getSource()) + " " + KeyEvent.keyCodeToString(e.getKeyCode()) + (e.getAction() == KeyEvent.ACTION_DOWN ? " down" : " up") + (e.getRepeatCount() > 0 ? " repeat" : ""));
        return true;
    }
}
