package io.github.wylew.nhl94;

/** A game on a phone held upright. The manifest turns the screen, which has to be settled before SDL starts. */
public class UprightGameActivity extends GameActivity {
    @Override boolean upright() { return true; }
}
