package io.github.wylew.nhl94;

import android.os.Bundle;

/** A game on a phone held upright. In the manifest it starts the same way up as the launcher behind it. */
public class UprightGameActivity extends GameActivity {
    @Override boolean upright() { return true; }

    @Override
    protected void onCreate(Bundle state) { turn(true); super.onCreate(state); }
}
