// DeckOS - in-game layer
// The on-screen PC keyboard: every key of a real one (Esc, F1-F12, Ctrl, Alt, Win, arrows, Insert...), in
// the Deck keyboard's look, along the bottom of the screen over the running game. Opened from Quick Access ›
// Keyboard. The game keeps the focus: the window never takes it, and the keys are pressed by PcInput as if
// a keyboard were plugged in.
//
// Touch only. Keys go down and up with the finger (hold W to walk; several at once work). Ctrl, Shift, Alt
// and Win: tap one and it stays down for the next key, tap it twice and it stays until tapped again, or hold it.
// The controller doesn't move around the keyboard. While it is up: the right stick moves a mouse pointer,
// R3 is the left mouse button, B or Start closes the keyboard (ShortcutService swallows those buttons).

package com.deckos.ingame;

import android.accessibilityservice.AccessibilityService;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.util.Log;
import android.util.SparseArray;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;

import java.util.ArrayList;
import java.util.List;


final class PcKeyboard extends View implements PcInput.Listener {
    private static PcKeyboard sCurrent;

    static boolean showing() { return sCurrent != null; }

    /// ctx: the accessibility service if it runs (its windows need no permission), else the app.
    /// False if it can't be shown (no way to draw over the game, or nothing to press keys with).
    static boolean show(Context context) {
        if (sCurrent != null)
            return true;
        ShortcutService acc = ShortcutService.instance();
        Context ctx = acc != null ? acc : context.getApplicationContext();
        if (!possible())
            return false;
        PcKeyboard k = new PcKeyboard(ctx);
        int type = ctx instanceof AccessibilityService ? WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY
                 : Build.VERSION.SDK_INT >= 26 ? WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
                 : WindowManager.LayoutParams.TYPE_PHONE;
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
            WindowManager.LayoutParams.MATCH_PARENT, Math.round(k.wantedHeight()), type,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL
                | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN | WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED,
            PixelFormat.TRANSLUCENT);
        lp.gravity = Gravity.BOTTOM | Gravity.START;
        lp.setTitle("DeckOS PC keyboard");
        try {
            k.wm.addView(k, lp);
        }
        catch (Exception e) {
            Log.w(Session.TAG, "can't show the keyboard: " + e);
            return false;
        }
        sCurrent = k;
        k.setTranslationY(k.wantedHeight());
        k.animate().translationY(0).setDuration(180).start();
        k.input.start(ctx);
        if (acc != null) acc.hearStick(true);
        return true;
    }

    /// something to press the keys with, and a way to be over the game
    static boolean possible() {
        return Privileged.available() && (ShortcutService.instance() != null || Session.overlayAllowed());
    }

    static void hide() {
        if (sCurrent != null)
            sCurrent.close();
    }

    /// ShortcutService: a controller button while the keyboard is up; true: it was for the keyboard
    static boolean onButton(int code, boolean down) {
        PcKeyboard k = sCurrent;
        if (k == null)
            return false;
        switch (code) {
            case KeyEvent.KEYCODE_BUTTON_B:
            case KeyEvent.KEYCODE_BUTTON_START:
            case KeyEvent.KEYCODE_BACK:
                // closes on release: the game never sees half a press
                if (!down) k.post(k::close);
                return true;
            case KeyEvent.KEYCODE_BUTTON_THUMBR:
                k.post(() -> k.button(1, down));
                return true;
            default:
                return false;
        }
    }

    /// ShortcutService (Android 14+): the right stick
    static void onServiceStick(float x, float y) {
        PcKeyboard k = sCurrent;
        if (k != null) k.post(() -> k.onStick(x, y));
    }


    // --- keys ------------------------------------------------------------------------------------------------

    private static final int MOUSE = -1; // code: a mouse button, `mouse` = which

    private static final class Key {
        final String label, upper;
        final int code;
        float x, y, w;       // in key units
        int mouse;
        final RectF rect = new RectF();
        int pointers = 0;    // fingers on it
        // modifiers: 0 up, 1 down for the next key, 2 down until tapped again
        int latch = 0;
        boolean usedWhileHeld;
        Key(String label, String upper, int code, float x, float y, float w) {
            this.label = label; this.upper = upper; this.code = code; this.x = x; this.y = y; this.w = w;
        }
        boolean modifier() { return metaOf(code) != 0; }
        boolean down() { return pointers > 0 || latch > 0; }
    }

    private static final float COLUMNS = 18.3f, ROWS = 6f;
    private final List<Key> keys = new ArrayList<>();

    private static int metaOf(int code) {
        switch (code) {
            case KeyEvent.KEYCODE_SHIFT_LEFT: return KeyEvent.META_SHIFT_ON | KeyEvent.META_SHIFT_LEFT_ON;
            case KeyEvent.KEYCODE_SHIFT_RIGHT: return KeyEvent.META_SHIFT_ON | KeyEvent.META_SHIFT_RIGHT_ON;
            case KeyEvent.KEYCODE_CTRL_LEFT: return KeyEvent.META_CTRL_ON | KeyEvent.META_CTRL_LEFT_ON;
            case KeyEvent.KEYCODE_CTRL_RIGHT: return KeyEvent.META_CTRL_ON | KeyEvent.META_CTRL_RIGHT_ON;
            case KeyEvent.KEYCODE_ALT_LEFT: return KeyEvent.META_ALT_ON | KeyEvent.META_ALT_LEFT_ON;
            case KeyEvent.KEYCODE_ALT_RIGHT: return KeyEvent.META_ALT_ON | KeyEvent.META_ALT_RIGHT_ON;
            case KeyEvent.KEYCODE_META_LEFT: return KeyEvent.META_META_ON | KeyEvent.META_META_LEFT_ON;
            default: return 0;
        }
    }

    private float cx, cy;
    private void row(float y) { cx = 0; cy = y; }
    private void gap(float w) { cx += w; }
    private void key(String label, int code, float w) { key(label, null, code, w); }
    private void key(String label, String upper, int code, float w) {
        keys.add(new Key(label, upper, code, cx, cy, w));
        cx += w;
    }
    private void letters(String s) {
        for (char c : s.toCharArray())
            key(String.valueOf(c), String.valueOf(Character.toUpperCase(c)), KeyEvent.KEYCODE_A + (c - 'a'), 1);
    }
    private void mouseKey(String label, int button) {
        key(label, MOUSE, 1);
        keys.get(keys.size() - 1).mouse = button;
    }

    private void buildKeys() {
        final float nav = 0.3f;
        row(0);
        key("Esc", KeyEvent.KEYCODE_ESCAPE, 1); gap(1);
        for (int i = 0; i < 12; i++) {
            if (i == 4 || i == 8) gap(0.5f);
            key("F" + (i + 1), KeyEvent.KEYCODE_F1 + i, 1);
        }
        gap(nav);
        key("PrtSc", KeyEvent.KEYCODE_SYSRQ, 1); key("ScrLk", KeyEvent.KEYCODE_SCROLL_LOCK, 1); key("Pause", KeyEvent.KEYCODE_BREAK, 1);
        row(1);
        key("`", "~", KeyEvent.KEYCODE_GRAVE, 1);
        String shifted = "!@#$%^&*(";
        for (int i = 0; i < 9; i++)
            key(String.valueOf(i + 1), shifted.substring(i, i + 1), KeyEvent.KEYCODE_1 + i, 1);
        key("0", ")", KeyEvent.KEYCODE_0, 1); key("-", "_", KeyEvent.KEYCODE_MINUS, 1); key("=", "+", KeyEvent.KEYCODE_EQUALS, 1);
        key("Backspace", KeyEvent.KEYCODE_DEL, 2);
        gap(nav);
        key("Ins", KeyEvent.KEYCODE_INSERT, 1); key("Home", KeyEvent.KEYCODE_MOVE_HOME, 1); key("PgUp", KeyEvent.KEYCODE_PAGE_UP, 1);
        row(2);
        key("Tab", KeyEvent.KEYCODE_TAB, 1.5f);
        letters("qwertyuiop");
        key("[", "{", KeyEvent.KEYCODE_LEFT_BRACKET, 1); key("]", "}", KeyEvent.KEYCODE_RIGHT_BRACKET, 1);
        key("\\", "|", KeyEvent.KEYCODE_BACKSLASH, 1.5f);
        gap(nav);
        key("Del", KeyEvent.KEYCODE_FORWARD_DEL, 1); key("End", KeyEvent.KEYCODE_MOVE_END, 1); key("PgDn", KeyEvent.KEYCODE_PAGE_DOWN, 1);
        row(3);
        key("Caps", KeyEvent.KEYCODE_CAPS_LOCK, 1.75f);
        letters("asdfghjkl");
        key(";", ":", KeyEvent.KEYCODE_SEMICOLON, 1); key("'", "\"", KeyEvent.KEYCODE_APOSTROPHE, 1);
        key("Enter", KeyEvent.KEYCODE_ENTER, 2.25f);
        gap(nav);
        mouseKey("Click L", 1); mouseKey("Click M", 4); mouseKey("Click R", 2);
        row(4);
        key("Shift", KeyEvent.KEYCODE_SHIFT_LEFT, 2.25f);
        letters("zxcvbnm");
        key(",", "<", KeyEvent.KEYCODE_COMMA, 1); key(".", ">", KeyEvent.KEYCODE_PERIOD, 1); key("/", "?", KeyEvent.KEYCODE_SLASH, 1);
        key("Shift", KeyEvent.KEYCODE_SHIFT_RIGHT, 2.75f);
        gap(nav + 1);
        key("↑", KeyEvent.KEYCODE_DPAD_UP, 1);
        row(5);
        key("Ctrl", KeyEvent.KEYCODE_CTRL_LEFT, 1.5f); key("Win", KeyEvent.KEYCODE_META_LEFT, 1.25f); key("Alt", KeyEvent.KEYCODE_ALT_LEFT, 1.25f);
        key("Space", KeyEvent.KEYCODE_SPACE, 7);
        key("Alt", KeyEvent.KEYCODE_ALT_RIGHT, 1.25f); key("Menu", KeyEvent.KEYCODE_MENU, 1.25f); key("Ctrl", KeyEvent.KEYCODE_CTRL_RIGHT, 1.5f);
        gap(nav);
        key("←", KeyEvent.KEYCODE_DPAD_LEFT, 1); key("↓", KeyEvent.KEYCODE_DPAD_DOWN, 1); key("→", KeyEvent.KEYCODE_DPAD_RIGHT, 1);
    }


    // --- view ------------------------------------------------------------------------------------------------

    private static final int BG = Color.argb(0xf2, 0x0e, 0x11, 0x16);
    private static final int KEY = Color.rgb(0x2b, 0x30, 0x39);
    private static final int KEY_SPECIAL = Color.rgb(0x1d, 0x21, 0x28);
    private static final int KEY_DOWN = Color.rgb(0x1a, 0x9f, 0xff);
    private static final int KEY_LATCHED = Color.rgb(0x1a, 0x5c, 0x8f);

    private final WindowManager wm;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final PcInput input = new PcInput(this);
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float u;
    private final RectF closeRect = new RectF();
    private String status = "Starting…";
    private boolean ready = false, mouseReady = false;
    private boolean closing = false;
    private final SparseArray<Key> touched = new SparseArray<>(); // pointer id -> key
    private int buttons = 0;

    private PcKeyboard(Context ctx) {
        super(ctx);
        wm = (WindowManager) ctx.getSystemService(Context.WINDOW_SERVICE);
        DisplayMetrics dm = getResources().getDisplayMetrics();
        u = Math.min(dm.heightPixels, dm.widthPixels) / 800f;
        paint.setTypeface(Typeface.DEFAULT_BOLD);
        buildKeys();
    }

    private float stripHeight() { return 34 * u; }
    private float wantedHeight() { return stripHeight() + ROWS * 56 * u + 10 * u; }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        float pad = 8 * u, gap = 4 * u;
        float kw = (w - 2 * pad) / COLUMNS, kh = (h - stripHeight() - 10 * u) / ROWS;
        for (Key k : keys)
            k.rect.set(pad + k.x * kw + gap / 2, stripHeight() + k.y * kh + gap / 2,
                       pad + (k.x + k.w) * kw - gap / 2, stripHeight() + (k.y + 1) * kh - gap / 2);
        closeRect.set(w - 60 * u, 0, w, stripHeight());
    }

    @Override
    protected void onDraw(Canvas c) {
        c.drawColor(BG);
        paint.setStyle(Paint.Style.FILL);
        paint.setTextAlign(Paint.Align.LEFT);
        paint.setTextSize(13 * u);
        paint.setColor(Ui.TEXT2);
        c.drawText(status, 14 * u, stripHeight() / 2 + 5 * u, paint);
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(18 * u);
        paint.setColor(Ui.TEXT);
        c.drawText("✕", closeRect.centerX(), closeRect.centerY() + 6 * u, paint);
        boolean shift = shiftDown();
        for (Key k : keys) {
            boolean word = k.label.length() > 1;
            paint.setColor(k.pointers > 0 || k.latch == 2 ? KEY_DOWN : k.latch == 1 ? KEY_LATCHED : word ? KEY_SPECIAL : KEY);
            c.drawRoundRect(k.rect, 4 * u, 4 * u, paint);
            paint.setColor(ready ? Ui.TEXT : Ui.DIM);
            float cy = k.rect.centerY();
            if (k.upper == null) {
                paint.setTextSize((word ? 13 : 19) * u);
                c.drawText(k.label, k.rect.centerX(), cy + (word ? 5 : 7) * u, paint);
            } else {
                paint.setTextSize(19 * u);
                c.drawText(shift ? k.upper : k.label, k.rect.centerX(), cy + 7 * u, paint);
                if (!Character.isLetter(k.label.charAt(0))) { // the other sign, small
                    paint.setTextSize(11 * u);
                    paint.setColor(Ui.DIM);
                    c.drawText(shift ? k.label : k.upper, k.rect.right - 10 * u, k.rect.top + 14 * u, paint);
                }
            }
        }
    }

    private boolean shiftDown() { return (meta() & KeyEvent.META_SHIFT_ON) != 0; }

    private int meta() {
        int m = 0;
        for (Key k : keys)
            if (k.modifier() && k.down()) m |= metaOf(k.code);
        return m;
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int i = e.getActionIndex();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                float x = e.getX(i), y = e.getY(i);
                if (closeRect.contains(x, y)) { close(); return true; }
                Key k = keyAt(x, y);
                if (k != null && ready) {
                    touched.put(e.getPointerId(i), k);
                    press(k);
                }
                return true;
            }
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                lift(e.getPointerId(i));
                return true;
            case MotionEvent.ACTION_CANCEL:
                for (int n = touched.size() - 1; n >= 0; n--) lift(touched.keyAt(n));
                return true;
            default:
                return true;
        }
    }

    private Key keyAt(float x, float y) {
        float slack = 2.5f * u; // no dead lines between the keys
        for (Key k : keys)
            if (x >= k.rect.left - slack && x <= k.rect.right + slack && y >= k.rect.top - slack && y <= k.rect.bottom + slack) return k;
        return null;
    }

    private void press(Key k) {
        boolean first = k.pointers++ == 0;
        invalidate();
        if (!first) return;
        if (k.code == MOUSE) { button(k.mouse, true); return; }
        if (k.modifier()) {
            k.usedWhileHeld = false;
            if (k.latch == 0) input.key(true, k.code, meta(), 0); // else it's down already
            return;
        }
        for (Key m : keys)
            if (m.modifier() && m.pointers > 0) m.usedWhileHeld = true;
        input.key(true, k.code, meta(), 0);
        repeating = k;
        repeats = 0;
        handler.removeCallbacks(repeat);
        handler.postDelayed(repeat, 420);
    }

    private void lift(int pointer) {
        Key k = touched.get(pointer);
        touched.remove(pointer);
        if (k == null || --k.pointers > 0) return;
        invalidate();
        if (k.code == MOUSE) { button(k.mouse, false); return; }
        if (k.modifier()) {
            if (k.usedWhileHeld) k.latch = 0;          // held with other keys, like on a real one
            else k.latch = (k.latch + 1) % 3;          // next key, until tapped again, off
            if (k.latch == 0) input.key(false, k.code, meta(), 0);
            return;
        }
        if (repeating == k) { repeating = null; handler.removeCallbacks(repeat); }
        input.key(false, k.code, meta(), 0);
        for (Key m : keys) {
            if (m.latch == 1 && m.pointers == 0) {     // "for the next key": done
                m.latch = 0;
                input.key(false, m.code, meta(), 0);
            }
        }
    }

    // a held key repeats, as the system does for a plugged-in keyboard
    private Key repeating;
    private int repeats = 0;
    private final Runnable repeat = new Runnable() {
        @Override
        public void run() {
            if (repeating == null) return;
            input.key(true, repeating.code, meta(), ++repeats);
            handler.postDelayed(this, 45);
        }
    };


    // --- mouse -----------------------------------------------------------------------------------------------

    private float stickX = 0, stickY = 0, restX = 0, restY = 0;
    private boolean moving = false;
    private long lastMove = 0;

    @Override
    public void onStick(float x, float y) {
        float len = (float) Math.sqrt(x * x + y * y);
        final float dead = 0.14f;
        if (len < dead) { stickX = stickY = 0; return; }
        // slow near the middle for aiming at small things, fast at the edge
        float t = Math.min(1f, (len - dead) / (1f - dead));
        float speed = 90f + 1500f * t * t; // pixels per second at 800p
        stickX = x / len * speed * u;
        stickY = y / len * speed * u;
        if (!moving && !closing) {
            moving = true;
            lastMove = System.nanoTime();
            postOnAnimation(mover);
        }
    }

    private final Runnable mover = new Runnable() {
        @Override
        public void run() {
            if (closing || (stickX == 0 && stickY == 0)) { moving = false; restX = restY = 0; return; }
            long now = System.nanoTime();
            float dt = Math.min(0.05f, (now - lastMove) / 1e9f);
            lastMove = now;
            restX += stickX * dt;
            restY += stickY * dt;
            int dx = (int) restX, dy = (int) restY;
            restX -= dx;
            restY -= dy;
            if (dx != 0 || dy != 0) input.mouse(dx, dy, buttons, 0);
            postOnAnimation(this);
        }
    };

    private void button(int which, boolean down) {
        if (closing) return;
        buttons = down ? buttons | which : buttons & ~which;
        input.mouse(0, 0, buttons, 0);
    }


    // --- PcInput / closing ----------------------------------------------------------------------------------

    @Override
    public void onReady(boolean keysWork, boolean mouse) {
        ready = keysWork;
        mouseReady = mouse;
        if (!keysWork)
            status = "The keyboard couldn't start: DeckOS needs root (allow it in Magisk) or the AYN / Retroid system service.";
        else if (mouse)
            status = "Right stick: mouse  ·  R3: click  ·  B or Start: close";
        else
            status = "B or Start: close  ·  No mouse on this device";
        if (mouse && !ShortcutService.hearsStick()) {
            for (int id : InputDevice.getDeviceIds()) {
                InputDevice d = InputDevice.getDevice(id);
                if (d != null && !d.isVirtual() && (d.getSources() & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) {
                    input.watchStick(d.getName());
                    break;
                }
            }
        }
        invalidate();
    }

    private void close() {
        if (closing) return;
        closing = true;
        handler.removeCallbacks(repeat);
        // nothing stays pressed in the game
        for (Key k : keys) {
            if (k.code != MOUSE && k.down()) input.key(false, k.code, 0, 0);
            k.pointers = 0;
            k.latch = 0;
        }
        if (buttons != 0) input.mouse(0, 0, 0, 0);
        input.close();
        ShortcutService acc = ShortcutService.instance();
        if (acc != null) acc.hearStick(false);
        if (sCurrent == this) sCurrent = null;
        animate().translationY(getHeight()).setDuration(150).withEndAction(() -> {
            try { wm.removeView(this); } catch (Exception ignored) {}
        }).start();
    }
}
