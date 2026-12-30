package io.github.wylew.nhl94;

import android.os.Bundle;
import android.os.Process;
import android.system.ErrnoException;
import android.system.Os;
import android.view.InputDevice;
import android.view.InputEvent;
import android.view.KeyEvent;
import android.view.MotionEvent;

import java.io.File;

/** A game. Runs in its own process, so it always starts fresh. */
public class GameActivity extends ScreenActivity {
    private File folder;
    private TouchControls touch;

    /** Whether a match is being played, as opposed to any kind of menu. In game/nhl94_video.c. */
    static native boolean playing();
    boolean upright() { return false; }

    @Override
    protected String[] getLibraries() { return new String[] { "SDL2", "nhl94" }; }

    @Override
    protected String[] getArguments() { return new String[] { new File(folder, "rom.bin").getPath(), "--no-launcher" }; }

    @Override
    protected void onCreate(Bundle state) {
        String game = "nhl26".equals(getIntent().getStringExtra("game")) ? "nhl26" : "nhl94";
        folder = new File(getExternalFilesDir(null), "data/" + game);
        try {
            Os.setenv("GENESIS_USER_DIR", folder.getPath(), true);      // saves and settings
            if (upright()) Os.setenv("NHL94_UPRIGHT", "1", true);         // keeps its own widescreen choice
            Os.setenv("NHL94_LAUNCHER", "1", true);                     // the menu says "Quit to launcher"
        } catch (ErrnoException e) { throw new RuntimeException(e); }
        super.onCreate(state);
        if (mLayout == null) return;
        if (upright()) { setThumbs(new ThumbView(this, getIntent().getIntExtra(TOUCH, ONE_THUMB) == TWO_THUMBS, false, GameActivity::playing), 4 / 3f); return; }
        touch = new TouchControls(this);
        mLayout.addView(touch, new android.widget.RelativeLayout.LayoutParams(-1, -1));
        touch.setShown(!controllerConnected());
    }

    private static boolean controllerConnected() {
        for (int id : InputDevice.getDeviceIds()) { InputDevice d = InputDevice.getDevice(id); if (d != null && !d.isVirtual() && isController(d.getSources())) return true; }
        return false;
    }
    private static boolean isController(int sources) {
        return (sources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD || (sources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }
    private void noticeController(InputEvent e) { if (touch != null && isController(e.getSource())) touch.setShown(false); }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        // Back opens and closes the menu. Many controllers send Back for B as well, but those events come from the controller.
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK && !isController(e.getSource())) {
            if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) menu();
            return true;
        }
        noticeController(e);
        return super.dispatchKeyEvent(e);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) { noticeController(e); return super.dispatchGenericMotionEvent(e); }

    @Override
    public void onBackPressed() { menu(); }

    /** Presses the key that opens the settings menu, long enough for the game to see it. */
    private void menu() {
        onNativeKeyDown(KeyEvent.KEYCODE_GRAVE);
        mLayout.postDelayed(() -> onNativeKeyUp(KeyEvent.KEYCODE_GRAVE), 60);
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        Process.killProcess(Process.myPid());
    }
}
