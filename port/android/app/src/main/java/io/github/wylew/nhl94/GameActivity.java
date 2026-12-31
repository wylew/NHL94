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
    private File folder, rom;
    private TouchControls touch;

    @Override
    protected String[] getLibraries() { return new String[] { "SDL2", "nhl94" }; }

    @Override
    protected String[] getArguments() { return new String[] { rom.getPath(), "--no-launcher" }; }

    @Override
    protected void onCreate(Bundle state) {
        String asked = getIntent().getStringExtra("game"), game = "nhl26".equals(asked) || "pwhl".equals(asked) ? asked : "nhl94";
        boolean pwhl = game.equals("pwhl");                             // the original cartridge, given other teams as it starts
        folder = new File(getExternalFilesDir(null), "data/" + game);
        folder.mkdirs();
        rom = new File(pwhl ? new File(folder.getParentFile(), "nhl94") : folder, "rom.bin");
        try {
            Os.setenv("GENESIS_USER_DIR", folder.getPath(), true);      // saves and settings
            if (pwhl) Os.setenv("NHL94_LEAGUE", "pwhl", true); else Os.unsetenv("NHL94_LEAGUE");
            Os.setenv("NHL94_LAUNCHER", "1", true);                     // the menu says "Quit to launcher"
        } catch (ErrnoException e) { throw new RuntimeException(e); }
        super.onCreate(state);
        if (mLayout == null) return;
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
