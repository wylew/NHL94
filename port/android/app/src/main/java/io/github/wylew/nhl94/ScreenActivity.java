package io.github.wylew.nhl94;

import android.view.View;

import org.libsdl.app.SDLActivity;

/** What both screens share: always landscape, and the phone's own bars stay out of the way. */
abstract class ScreenActivity extends SDLActivity {
    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    /** SDL would turn the screen to suit its window. The manifest decides that here. */
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) { }
}
