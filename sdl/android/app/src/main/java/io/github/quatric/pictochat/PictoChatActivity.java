package io.github.quatric.pictochat;

import org.libsdl.app.SDLActivity;

public class PictoChatActivity extends SDLActivity {
    /* SDL is linked into libmain.so, so there is no libSDL2.so to load */
    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }
}
