// DeckOS - in-game layer
// Settings › General › Immersive mode: while DeckOS is in front there is nothing but DeckOS. Android's bars
// stay hidden, Recents doesn't open, no notification pops up and the notification shade can't be pulled
// down. Only Home leaves DeckOS, and everything is back the moment it does (games included: the mode is for
// DeckOS itself).
//
// Through PServer / root: `cmd statusbar send-disable-flag recents notification-alerts statusbar-expansion`,
// Android's own switches for the status bar (they need no change to any setting and a reboot clears them;
// checked in Android 14's StatusBarShellCommand, 2026-12-26). A small watcher runs beside it and turns
// them off again if DeckOS dies while it is on. Without PServer / root only the bars are hidden.

package com.deckos.ingame;

import android.app.Activity;
import android.content.Context;
import android.util.Log;
import android.view.View;

import java.io.File;


final class Immersive {
    private Immersive() {}

    private static final String KEY = "immersive_mode";
    private static boolean sOn = false;

    static boolean enabled() { return Session.app() != null && Session.prefs().getBoolean(KEY, false); }

    static void setEnabled(boolean on) {
        if (Session.app() == null) return;
        Session.prefs().edit().putBoolean(KEY, on).apply();
        if (Session.frontendInFront) apply(on);
    }

    static void onFrontendResumed(Activity activity) {
        if (!enabled()) return;
        apply(true);
        hideBars(activity);
    }

    static void onFrontendLeft() { apply(false); }

    static synchronized void apply(boolean on) {
        Context ctx = Session.app();
        if (ctx == null || on == sOn || !Privileged.available()) return;
        sOn = on;
        File flag = new File(Privileged.dir(ctx), "immersive.on");
        if (!on) {
            flag.delete();
            Privileged.run("cmd statusbar send-disable-flag none");
            return;
        }
        Privileged.outputFile(ctx, "immersive.on");
        String pkg = Privileged.quote(ctx.getPackageName());
        Privileged.runScript(ctx, "immersive.sh",
            "cmd statusbar collapse\n"
            + "cmd statusbar send-disable-flag recents notification-alerts statusbar-expansion\n"
            + "on() { [ -f immersive.on ] && [ -n \"$(pidof " + pkg + ")\" ]; }\n"
            + "while on; do sleep 3; done\n"
            // off here too: DeckOS is gone, or it was turned off before this script got to turn it on
            + "cmd statusbar send-disable-flag none\n"
            + "on && cmd statusbar send-disable-flag recents notification-alerts statusbar-expansion\n"); // on again meanwhile
        Log.i(Session.TAG, "immersive mode on");
    }

    static void hideBars(Activity activity) {
        if (activity == null) return;
        activity.getWindow().getDecorView().setSystemUiVisibility(
            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN
            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }
}
