package io.github.wylew.nhl94;

import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.RelativeLayout;

import org.libsdl.app.SDLActivity;

/** What both screens share: the phone's own bars stay out of the way, and the picture can move up to leave room for thumbs. */
abstract class ScreenActivity extends SDLActivity {
    /** Touch controls: buttons over a sideways picture, or an upright picture with room for a thumb or two under it. */
    static final int BUTTONS = 0, ONE_THUMB = 1, TWO_THUMBS = 2;
    static final String TOUCH = "touch";

    private ThumbView thumbs;

    /** Puts the picture at the top, as wide as the screen, and the thumbs' space under it. Null puts the picture everywhere again. */
    void setThumbs(ThumbView view, float shape) {
        if (mLayout == null) return;
        if (thumbs != null) mLayout.removeView(thumbs);
        thumbs = view;
        RelativeLayout.LayoutParams picture = new RelativeLayout.LayoutParams(-1, -1);
        if (view != null) {
            android.util.DisplayMetrics screen = new android.util.DisplayMetrics(); getWindowManager().getDefaultDisplay().getRealMetrics(screen);
            picture.height = (int) (Math.min(screen.widthPixels, screen.heightPixels) / shape);
            RelativeLayout.LayoutParams rest = new RelativeLayout.LayoutParams(-1, -1); rest.topMargin = picture.height; mLayout.addView(view, rest);
        }
        mSurface.setLayoutParams(picture);
    }

    /** A touch-sensitive keyboard's keys and touches are for the thumbs. Everything else goes to SDL as usual. */
    @Override public boolean dispatchKeyEvent(KeyEvent e) { return thumbs != null && thumbs.keyboardKey(e) || super.dispatchKeyEvent(e); }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) { return thumbs != null && thumbs.keyboardTouch(e) || super.dispatchGenericMotionEvent(e); }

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
