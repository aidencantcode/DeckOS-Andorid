// DeckOS - in-game layer
// The controller shortcut that opens Quick Access over any game (Settings > Overlay, or the menu's
// Overlay tab: Select+Start, Select+R1 or L3+R3, in either order). An accessibility service is the only
// way for an app to see controller buttons while another app is in front. It only filters key events: it
// reads no screen content and keeps nothing. The first button of the combo still reaches the game; only
// the second one (which completes the combo) is swallowed. In DeckOS itself the shortcut opens the menu as
// well (FrontendKeys hears it there when this service is off). It also hears
// which app comes to the front (its package name, from window changes) so play time counts only while
// the game is in front. Any button
// also skips the launch cover (LaunchCover) once the game is starting underneath.

package com.deckos.ingame;

import android.accessibilityservice.AccessibilityService;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.text.TextUtils;
import android.view.KeyEvent;
import android.view.accessibility.AccessibilityEvent;

import java.util.HashMap;
import java.util.Map;


public class ShortcutService extends AccessibilityService {
    private static volatile boolean sConnected = false;
    private static volatile ShortcutService sInstance; // its overlay windows need no permission (LaunchCover)

    // [combo][0] = held button, [combo][1] = the button that completes it (index = Session.shortcut())
    private static final int[][] COMBOS = {
        {},
        { KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_START },
        { KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_R1 },
        { KeyEvent.KEYCODE_BUTTON_THUMBL, KeyEvent.KEYCODE_BUTTON_THUMBR },
    };

    // button -> when it went down. A release can get lost (screen off, a window change): a button "held"
    // longer than HELD_MAX_MS doesn't count, or the other one alone would open the menu
    private static final long HELD_MAX_MS = 10000;
    private final Map<Integer, Long> held = new HashMap<>();
    private final Handler main = new Handler(Looper.getMainLooper());
    private int swallowUp = 0;

    static ShortcutService instance() { return sInstance; }

    /// the user turned the service on in Android's accessibility settings
    static boolean enabled(Context ctx) {
        if (sConnected)
            return true;
        String list = Settings.Secure.getString(ctx.getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES);
        if (TextUtils.isEmpty(list))
            return false;
        String me = new ComponentName(ctx, ShortcutService.class).flattenToString();
        for (String s : list.split(":"))
            if (s.equalsIgnoreCase(me)) return true;
        return false;
    }

    @Override
    protected void onServiceConnected() {
        super.onServiceConnected();
        sConnected = true;
        sInstance = this;
        if (Session.app() == null)
            Session.init(this);
    }

    @Override
    public boolean onUnbind(Intent intent) {
        sConnected = false;
        sInstance = null;
        return super.onUnbind(intent);
    }

    @Override
    protected boolean onKeyEvent(KeyEvent e) {
        int k = e.getKeyCode();
        // the PC keyboard is up: B / Start close it, R3 is the mouse button; the rest goes to the game
        if (PcKeyboard.showing() && fromController(e)
            && PcKeyboard.onButton(k, e.getAction() == KeyEvent.ACTION_DOWN)) {
            held.remove(k);
            return true;
        }
        if (e.getAction() == KeyEvent.ACTION_UP) {
            held.remove(k);
            if (swallowUp == k) { swallowUp = 0; return true; }
            return false;
        }
        if (e.getAction() != KeyEvent.ACTION_DOWN)
            return false;
        final boolean cover = LaunchCover.showing();
        if (cover)
            LaunchCover.skip(); // a button while the game loads under the launch cover: show the game
        int combo = Session.app() != null ? Session.shortcut() : 0;
        // either order: pressed together, Start often lands a few ms before Select, and the combo was
        // missed (it took two or three tries). The first of the two still reaches the game.
        if (e.getRepeatCount() == 0 && combo > 0 && combo < COMBOS.length && !(cover && Session.frontendInFront)
            && ((k == COMBOS[combo][1] && isHeld(COMBOS[combo][0], e))
                || (k == COMBOS[combo][0] && isHeld(COMBOS[combo][1], e)))) {
            swallowUp = k;
            held.clear();
            // not in here: Android waits about half a second for this method, then hands the button to the
            // game after all, and building the menu over a heavy game can take that long
            main.post(this::open);
            return true;
        }
        if (e.getRepeatCount() == 0)
            held.put(k, e.getEventTime());
        return false;
    }

    /// not a key DeckOS's own PC keyboard pressed (Esc, arrows...)
    private static boolean fromController(KeyEvent e) {
        return KeyEvent.isGamepadButton(e.getKeyCode()) || (e.getDevice() != null && !e.getDevice().isVirtual());
    }

    // --- the right stick, for the PC keyboard's mouse (Android 14+) ---------------------------------------
    // From Android 14 an accessibility service can take the controller's sticks. They go to DeckOS instead of
    // the game meanwhile, so the camera doesn't turn along with the pointer. Older versions: InputHelper.

    private static volatile boolean sHearsStick = false;

    static boolean hearsStick() { return sHearsStick; }

    void hearStick(boolean on) {
        sHearsStick = false;
        if (android.os.Build.VERSION.SDK_INT < 34)
            return;
        try {
            android.accessibilityservice.AccessibilityServiceInfo info = getServiceInfo();
            info.getClass().getMethod("setMotionEventSources", int.class) // (DeckOS is built against Android 11)
                .invoke(info, on ? android.view.InputDevice.SOURCE_JOYSTICK : 0);
            setServiceInfo(info);
            sHearsStick = on;
        }
        catch (Exception e) {
            android.util.Log.w(Session.TAG, "right stick: " + e);
        }
    }

    /// Android 14+ calls this (no @Override: Android 11's class doesn't have it)
    public void onMotionEvent(android.view.MotionEvent e) {
        if (!PcKeyboard.showing())
            return;
        android.view.InputDevice d = e.getDevice();
        // Z / RZ is the right stick on every controller Android knows; RX / RY where those are missing
        boolean z = d == null || d.getMotionRange(android.view.MotionEvent.AXIS_Z, e.getSource()) != null;
        PcKeyboard.onServiceStick(e.getAxisValue(z ? android.view.MotionEvent.AXIS_Z : android.view.MotionEvent.AXIS_RX),
                                  e.getAxisValue(z ? android.view.MotionEvent.AXIS_RZ : android.view.MotionEvent.AXIS_RY));
    }

    /// the button that completes the shortcut together with this one; 0 if it isn't one of its two
    static int otherButton(int combo, int button) {
        if (combo <= 0 || combo >= COMBOS.length) return 0;
        return button == COMBOS[combo][0] ? COMBOS[combo][1] : button == COMBOS[combo][1] ? COMBOS[combo][0] : 0;
    }

    private boolean isHeld(int button, KeyEvent now) {
        Long since = held.get(button);
        return since != null && now.getEventTime() - since < HELD_MAX_MS;
    }

    private void open() {
        if (Session.frontendInFront) {
            Session.toggleQuickAccessInDeckOS();
            return;
        }
        if (QuickAccessOverlay.showing()) {
            QuickAccessOverlay.hide();
            return;
        }
        if (QuickAccessActivity.closeIfOpen())
            return;
        // "Keep game running": an accessibility overlay (no permission needed); otherwise the activity
        if (Session.keepRunning() && QuickAccessOverlay.show(this))
            return;
        Intent i = new Intent(this, QuickAccessActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
            startActivity(i);
        }
        catch (Exception ignored) {}
    }

    /// which app is in front (window changes only; nothing on screen is read): play time counts only
    /// while the game is (Session.onForegroundPackage)
    @Override
    public void onAccessibilityEvent(AccessibilityEvent event) {
        if (event != null && event.getEventType() == AccessibilityEvent.TYPE_WINDOW_STATE_CHANGED && event.getPackageName() != null)
        {
            Session.onForegroundPackage(event.getPackageName().toString());
            OutsideApp.onWindow(event.getPackageName().toString());
        }
    }

    @Override
    public void onInterrupt() {}
}
