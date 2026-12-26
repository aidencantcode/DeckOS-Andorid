// DeckOS - in-game layer
// "Keep game running": the Quick Access panel in an overlay window instead of an activity. The game's
// activity is never paused (no app switch); the overlay window only takes the controller while it's
// open. Needs "Display over other apps" - or, opened by the controller shortcut, DeckOS's
// accessibility service, whose own overlay windows need no permission.
// Over DeckOS itself (showInDeckOS) it is a window of DeckOS's own activity: no permission either, and DeckOS
// is not paused behind it.

package com.deckos.ingame;

import android.accessibilityservice.AccessibilityService;
import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.graphics.PixelFormat;
import android.os.Build;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;


final class QuickAccessOverlay implements QuickAccessPanel.Host {
    private static QuickAccessOverlay sCurrent;

    private final Context ctx;
    private final WindowManager wm;
    private final boolean inDeckOS;
    private QuickAccessPanel panel;

    private QuickAccessOverlay(Context ctx, WindowManager wm, boolean inDeckOS) {
        this.ctx = ctx;
        this.wm = wm;
        this.inDeckOS = inDeckOS;
    }

    static boolean showing() { return sCurrent != null; }

    /// the panel is open over DeckOS itself, not over a game
    static boolean overDeckOS() { return sCurrent != null && sCurrent.inDeckOS; }

    static boolean showInDeckOS(Activity activity) {
        if (sCurrent != null)
            return true;
        FrontendKeys.releaseAll(activity);
        return new QuickAccessOverlay(activity.getApplicationContext(), activity.getWindowManager(), true)
            .add(WindowManager.LayoutParams.TYPE_APPLICATION);
    }

    /// DeckOS leaves the screen: its window goes with it, without the animation
    static void dropFromDeckOS() {
        if (overDeckOS())
            sCurrent.dismiss();
    }

    /// false if it can't be shown (no permission): the caller falls back to the activity
    static boolean show(Context ctx) {
        if (sCurrent != null)
            return true;
        boolean accessibility = ctx instanceof AccessibilityService;
        if (!accessibility && !Session.overlayAllowed())
            return false;
        int type = accessibility ? WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY
                 : Build.VERSION.SDK_INT >= 26 ? WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
                 : WindowManager.LayoutParams.TYPE_PHONE;
        Context c = accessibility ? ctx : ctx.getApplicationContext();
        return new QuickAccessOverlay(c, (WindowManager) c.getSystemService(Context.WINDOW_SERVICE), false).add(type);
    }

    private boolean add(int type) {
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
            WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.MATCH_PARENT, type,
            WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN | WindowManager.LayoutParams.FLAG_FULLSCREEN,
            PixelFormat.TRANSLUCENT);
        lp.gravity = Gravity.TOP | Gravity.START;
        if (Build.VERSION.SDK_INT >= 28)
            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        lp.setTitle("DeckOS Quick Access");
        panel = new QuickAccessPanel(ctx, this);
        if (inDeckOS) // DeckOS hides Android's bars, and the window with the focus decides about them
            panel.setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        try {
            wm.addView(panel, lp);
        }
        catch (Exception e) {
            Log.w(Session.TAG, "can't show the quick access overlay: " + e);
            return false;
        }
        sCurrent = this;
        panel.open();
        return true;
    }

    static void hide() {
        if (sCurrent != null)
            sCurrent.panel.close();
    }

    // --- QuickAccessPanel.Host --------------------------------------------------------------------

    @Override
    public void dismiss() {
        if (sCurrent == this)
            sCurrent = null;
        panel.pause();
        try {
            wm.removeView(panel);
        }
        catch (Exception ignored) {}
    }

    @Override
    public void launch(Intent intent) {
        dismiss();
        try {
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(intent);
        }
        catch (Exception e) {
            Log.w(Session.TAG, "can't open " + intent.getAction() + ": " + e);
        }
    }

    @Override
    public boolean pausesGame() { return false; }
}
