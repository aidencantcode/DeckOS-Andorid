// DeckOS - in-game layer
// Quick Access inside DeckOS itself: Select opens it from the right, as the Menu button opens the Steam menu
// from the left. The controller shortcut of Settings > Overlay works there too. DeckOS's own activity hears
// the buttons (MainActivity), so neither the accessibility service nor a permission is needed.

package com.deckos.ingame;

import android.app.Activity;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.Map;


public final class FrontendKeys {
    private FrontendKeys() {}

    private static final long TAP_MS = 800; // Select held longer than this doesn't open anything

    // UI thread only
    private static final Map<Integer, KeyEvent> sHeld = new HashMap<>();
    private static boolean sSelectAlone = false; // Select went down and no other button since
    private static int sSwallowUp = 0;
    private static int sStickDevice = 0;
    private static boolean sReleasing = false;

    /// MainActivity.dispatchKeyEvent: true if the button was the shortcut's and DeckOS shouldn't get it
    public static boolean onKey(Activity activity, KeyEvent e) {
        if (sReleasing)
            return false;
        final int k = e.getKeyCode();
        if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) {
            if (sSwallowUp == k)
                sSwallowUp = 0; // its release went to the panel
            final int combo = Session.app() != null ? Session.shortcut() : 0;
            final int other = ShortcutService.otherButton(combo, k);
            sSelectAlone = k == KeyEvent.KEYCODE_BUTTON_SELECT && sHeld.isEmpty();
            if (other != 0 && sHeld.containsKey(other) && !LaunchCover.showing()) {
                sSwallowUp = k;
                Session.toggleQuickAccessInDeckOS();
                return true;
            }
            sHeld.put(k, new KeyEvent(e));
        }
        else if (e.getAction() == KeyEvent.ACTION_UP) {
            sHeld.remove(k);
            if (sSwallowUp == k) {
                sSwallowUp = 0;
                return true;
            }
            if (k == KeyEvent.KEYCODE_BUTTON_SELECT && sSelectAlone) {
                sSelectAlone = false;
                if (!e.isCanceled() && e.getEventTime() - e.getDownTime() < TAP_MS
                    && !QuickAccessOverlay.showing() && !LaunchCover.showing())
                    activity.getWindow().getDecorView().post(Session::toggleQuickAccessInDeckOS); // DeckOS hears the release first
            }
        }
        return false;
    }

    /// DeckOS is back in front: what was held when it left was let go elsewhere
    static void reset() {
        sHeld.clear();
        sSelectAlone = false;
        sSwallowUp = 0;
        sStickDevice = 0;
    }

    /// MainActivity.dispatchGenericMotionEvent: the stick or D-pad that moves
    public static void onMotion(MotionEvent e) {
        if (!sReleasing && e.isFromSource(InputDevice.SOURCE_JOYSTICK))
            sStickDevice = e.getDeviceId();
    }

    /// The panel takes the controller now, so DeckOS never hears the buttons still held being let go: a held
    /// D-pad would go on scrolling behind the panel. It hears it here.
    static void releaseAll(Activity activity) {
        sSelectAlone = false;
        sReleasing = true;
        try {
            for (KeyEvent down : new ArrayList<>(sHeld.values()))
                activity.dispatchKeyEvent(KeyEvent.changeAction(down, KeyEvent.ACTION_UP));
            sHeld.clear();
            if (sStickDevice != 0) {
                final long now = SystemClock.uptimeMillis();
                MotionEvent.PointerProperties p = new MotionEvent.PointerProperties();
                p.id = 0;
                MotionEvent centred = MotionEvent.obtain(now, now, MotionEvent.ACTION_MOVE, 1,
                    new MotionEvent.PointerProperties[] { p }, new MotionEvent.PointerCoords[] { new MotionEvent.PointerCoords() },
                    0, 0, 1f, 1f, sStickDevice, 0, InputDevice.SOURCE_JOYSTICK, 0);
                activity.dispatchGenericMotionEvent(centred);
                centred.recycle();
                sStickDevice = 0;
            }
        }
        finally {
            sReleasing = false;
        }
    }
}
