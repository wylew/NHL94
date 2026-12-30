package io.github.wylew.nhl94;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

/**
 * What the app's icon opens; it never shows. When the app was first opened some other way, such as from the installer,
 * Android opens this again on top of a running match. SDL can only have one launcher screen at a time, so a second one
 * must never start: this just goes away again, back to the match.
 */
public class StartActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (isTaskRoot()) startActivity(new Intent(this, ScreenActivity.square(this) ? UprightLauncherActivity.class : LauncherActivity.class));
        finish();
    }
}
