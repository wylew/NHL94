package io.github.wylew.nhl94;

import android.app.Activity;
import android.content.pm.ActivityInfo;
import android.os.Build;
import android.os.Bundle;
import android.util.DisplayMetrics;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.RelativeLayout;

import org.libsdl.app.SDLActivity;

/** What both screens share: the phone's own bars stay out of the way, and the picture can move up to leave room for thumbs. */
abstract class ScreenActivity extends SDLActivity {
    /** Touch controls: buttons over a sideways picture, or an upright picture with room for a thumb or two under it. */
    static final int BUTTONS = 0, ONE_THUMB = 1, TWO_THUMBS = 2;
    static final String TOUCH = "touch";

    private ThumbView thumbs;

    private static DisplayMetrics screen(Activity a) { DisplayMetrics m = new DisplayMetrics(); a.getWindowManager().getDefaultDisplay().getRealMetrics(m); return m; }
    /** A nearly square screen has a keyboard under it. */
    static boolean square(Activity a) { DisplayMetrics m = screen(a); return Math.max(m.widthPixels, m.heightPixels) < 1.35f * Math.min(m.widthPixels, m.heightPixels); }
    /** Upright, or for buttons sideways. SDL won't draw a wide picture if it's told plain portrait, and Android puts black bars
     *  beside an app that asks for any kind of portrait on a square screen, so there it's only told not to turn. */
    void turn(boolean upright) {
        setRequestedOrientation(!upright ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE : square(this) ? ActivityInfo.SCREEN_ORIENTATION_NOSENSOR : ActivityInfo.SCREEN_ORIENTATION_USER_PORTRAIT);
    }

    /** Puts the picture at the top, as wide as the screen, and the thumbs' space under it. Null puts the picture everywhere again. */
    void setThumbs(ThumbView view, float shape) {
        if (mLayout == null) return;
        if (thumbs != null) mLayout.removeView(thumbs);
        thumbs = view;
        RelativeLayout.LayoutParams picture = new RelativeLayout.LayoutParams(-1, -1);
        if (view != null) {
            DisplayMetrics screen = screen(this);
            picture.height = (int) (Math.min(screen.widthPixels, screen.heightPixels) / shape);
            RelativeLayout.LayoutParams rest = new RelativeLayout.LayoutParams(-1, -1); rest.topMargin = picture.height; mLayout.addView(view, rest);
        }
        mSurface.setLayoutParams(picture); mLayout.requestApplyInsets();
    }

    /** A touch-sensitive keyboard's keys and touches are for the thumbs. Everything else goes to SDL as usual. */
    @Override public boolean dispatchKeyEvent(KeyEvent e) { return thumbs != null && thumbs.keyboardKey(e) || super.dispatchKeyEvent(e); }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) { return thumbs != null && thumbs.keyboardTouch(e) || super.dispatchGenericMotionEvent(e); }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) hideBars();
    }
    /** Before the first picture as well, so that it has the right size from the start. */
    @Override
    protected void onCreate(Bundle state) {
        hideBars(); super.onCreate(state); hideBars();
        // Upright, the picture starts below the camera.
        if (mLayout != null && Build.VERSION.SDK_INT >= 28) mLayout.setOnApplyWindowInsetsListener((v, insets) -> {
            v.setPadding(0, thumbs != null && insets.getDisplayCutout() != null ? insets.getDisplayCutout().getSafeInsetTop() : 0, 0, 0); return insets;
        });
    }
    private void hideBars() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        if (Build.VERSION.SDK_INT >= 30 && getWindow().getDecorView().getWindowInsetsController() != null) {        // those flags don't hide them a second time
            getWindow().getDecorView().getWindowInsetsController().setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            getWindow().getDecorView().getWindowInsetsController().hide(WindowInsets.Type.systemBars());
        }
    }

    /** SDL would turn the screen to suit its window. The manifest decides that here. */
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) { }
}
