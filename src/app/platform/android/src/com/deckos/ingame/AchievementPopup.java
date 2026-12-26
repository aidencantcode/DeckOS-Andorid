// DeckOS - in-game layer
// "Achievement unlocked" over the game, for Steam games with GoldBerg (offline Steam achievements; C++
// deckos/Goldberg). DeckOS's Qt side sleeps while the game is in front, so this watches the game's
// GoldBerg unlock files itself (<game>/.../steam_saves/<appid>/achievements.json) for the session:
// every 2 s, only when a file changed. A new unlock shows a Steam-style card at the top of the screen
// with the achievement's icon and a chime - in an overlay window (Display over other apps, or the
// controller shortcut's accessibility service), else as a heads-up notification.

package com.deckos.ingame;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.PixelFormat;
import android.media.AudioAttributes;
import android.media.MediaPlayer;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.text.TextUtils;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;


final class AchievementPopup {
    private static final String CHANNEL = "deckos_achievements";
    private static final long POLL_MS = 2000;
    private static final long SHOW_MS = 5500;
    private static final Handler MAIN = new Handler(Looper.getMainLooper());

    private static final class Def {
        String caption = "Achievement unlocked";
        String title = "", description = "", icon = "", iconGray = "";
        float rate = Float.NaN;
        boolean hidden;
        long earnedAt;
        int order;
    }

    private static HandlerThread sThread;
    private static Handler sWorker;
    private static int sGeneration;
    private static final List<File> sFiles = new ArrayList<>();
    private static final Map<String, Def> sDefs = new HashMap<>();
    private static boolean sActive = false;     // the running game has GoldBerg
    private static boolean sPopups = true;      // Settings: show the cards
    private static long sStartedAt = 0;
    private static final Set<String> sEarned = new HashSet<>();
    private static final Map<String, Long> sStamps = new HashMap<>();
    // cards waiting while one is shown
    private static final List<Def> sQueue = new ArrayList<>();
    private static boolean sShowing;

    private AchievementPopup() {}

    /// Session.setNowPlaying: the running game's GoldBerg files and list ({ files: [], achievements:
    /// [{ name, title, description, icon, earned }] }), or null when it has none
    static synchronized void start(JSONObject goldberg) {
        stop();
        if (goldberg == null)
            return;
        JSONArray files = goldberg.optJSONArray("files");
        JSONArray list = goldberg.optJSONArray("achievements");
        if (files == null || files.length() == 0)
            return;
        sActive = true;
        sPopups = goldberg.optBoolean("notify", true);
        sStartedAt = System.currentTimeMillis();
        for (int i = 0; i < files.length(); i++)
            sFiles.add(new File(files.optString(i)));
        if (list != null) {
            for (int i = 0; i < list.length(); i++) {
                JSONObject a = list.optJSONObject(i);
                if (a == null) continue;
                Def d = new Def();
                d.title = a.optString("title", a.optString("name"));
                d.description = a.optString("description", "");
                d.icon = a.optString("icon", "");
                d.iconGray = a.optString("iconGray", "");
                d.rate = (float) a.optDouble("rate", Double.NaN);
                d.hidden = a.optBoolean("hidden", false);
                d.earnedAt = a.optLong("earnedTime", 0) * 1000;
                d.order = i;
                sDefs.put(a.optString("name"), d);
                if (a.optBoolean("earned", false))
                    sEarned.add(a.optString("name"));
            }
        }
        final int gen = ++sGeneration;
        sThread = new HandlerThread("deckos-achievements");
        sThread.start();
        sWorker = new Handler(sThread.getLooper());
        sWorker.postDelayed(() -> poll(gen), POLL_MS);
        Log.i(Session.TAG, "achievements: watching " + sFiles.size() + " GoldBerg save file(s)");
        MAIN.postDelayed(() -> announce(gen, 0), 6000);
    }

    /// a few seconds into the game: DeckOS knows it and follows its achievements
    private static void announce(int gen, int tries) {
        final Def d = new Def();
        synchronized (AchievementPopup.class) {
            if (gen != sGeneration || !sActive || !sPopups)
                return;
            if ((LaunchCover.showing() || !Session.gameFocused()) && tries < 30) { // the launch screen is still up
                MAIN.postDelayed(() -> announce(gen, tries + 1), 1000);
                return;
            }
            int total = sDefs.size(), earned = 0;
            for (String name : sEarned) if (sDefs.containsKey(name)) earned++;
            d.caption = total > 0 ? "Tracking achievements" : "GoldBerg";
            d.title = Session.title;
            d.description = total > 0 ? earned + " of " + total + " unlocked"
                                      : "No achievement list yet: Properties › GoldBerg › Get the achievement list";
            d.icon = Session.cover.startsWith("file:") ? android.net.Uri.parse(Session.cover).getPath() : "";
        }
        enqueue(d);
    }

    /// the running game is a Steam game with GoldBerg
    static synchronized boolean active() { return sActive; }

    /// the game has touched its GoldBerg save folder since it was started: GoldBerg runs in it
    static synchronized boolean seenRunning() {
        for (File f : sFiles) {
            File dir = f.getParentFile();
            if (f.lastModified() >= sStartedAt - 2000 || (dir != null && dir.lastModified() >= sStartedAt - 2000)) return true;
        }
        return false;
    }

    /// its achievements for Quick Access, like a RetroAchievements game's (earned ones first, newest on top)
    static synchronized RaClient.Game snapshot() {
        RaClient.Game g = new RaClient.Game();
        g.title = Session.title;
        g.console = "Steam · GoldBerg";
        g.icon = "";
        for (Map.Entry<String, Def> e : sDefs.entrySet()) {
            Def d = e.getValue();
            RaClient.Achievement a = new RaClient.Achievement();
            a.earned = sEarned.contains(e.getKey());
            boolean secret = d.hidden && !a.earned;
            a.title = secret ? "Hidden achievement" : d.title;
            a.description = secret ? "Keep playing to find out." : d.description;
            a.iconPath = a.earned || d.iconGray.isEmpty() ? d.icon : d.iconGray;
            a.rate = d.rate;
            a.order = d.order;
            a.earnedAt = d.earnedAt;
            g.achievements.add(a);
        }
        java.util.Collections.sort(g.achievements, (a, b) -> {
            if (a.earned != b.earned) return a.earned ? -1 : 1;
            if (a.earned && a.earnedAt != b.earnedAt) return Long.compare(b.earnedAt, a.earnedAt);
            return Integer.compare(a.order, b.order);
        });
        return g;
    }

    /// the session is over
    static synchronized void stop() {
        sGeneration++;
        if (sThread != null)
            sThread.quitSafely();
        sThread = null;
        sWorker = null;
        sActive = false;
        sFiles.clear();
        sDefs.clear();
        sEarned.clear();
        sStamps.clear();
    }

    private static void poll(int gen) {
        List<Def> fresh = new ArrayList<>();
        synchronized (AchievementPopup.class) {
            if (gen != sGeneration)
                return;
            for (File f : sFiles) {
                long stamp = f.isFile() ? f.lastModified() + f.length() : 0;
                Long last = sStamps.get(f.getPath());
                if (last != null && last == stamp)
                    continue;
                sStamps.put(f.getPath(), stamp);
                if (stamp == 0)
                    continue;
                JSONObject unlocks = readJson(f);
                if (unlocks == null)
                    continue;
                JSONArray names = unlocks.names();
                for (int i = 0; names != null && i < names.length(); i++) {
                    String name = names.optString(i);
                    JSONObject u = unlocks.optJSONObject(name);
                    // gbe_fork: an entry without "earned" counts as earned
                    boolean earned = u == null || !u.has("earned") || u.optBoolean("earned", false);
                    if (!earned || sEarned.contains(name))
                        continue;
                    sEarned.add(name);
                    Def d = sDefs.get(name);
                    if (d == null) {
                        d = new Def();
                        d.title = name;
                    }
                    d.earnedAt = System.currentTimeMillis();
                    if (sPopups) fresh.add(d);
                }
            }
            if (sWorker != null)
                sWorker.postDelayed(() -> poll(gen), POLL_MS);
        }
        for (Def d : fresh) {
            Log.i(Session.TAG, "achievement unlocked: " + d.title);
            MAIN.post(() -> enqueue(d));
        }
    }

    private static JSONObject readJson(File f) {
        if (f.length() > 8 * 1024 * 1024)
            return null;
        try (FileInputStream in = new FileInputStream(f)) {
            byte[] buf = new byte[(int) f.length()];
            int got = 0;
            while (got < buf.length) {
                int n = in.read(buf, got, buf.length - got);
                if (n < 0) break;
                got += n;
            }
            return new JSONObject(new String(buf, 0, got, StandardCharsets.UTF_8));
        }
        catch (Exception e) {
            return null; // being written right now: next time
        }
    }

    // --- showing (main thread) -------------------------------------------------------------------------

    private static void enqueue(Def d) {
        sQueue.add(d);
        if (!sShowing)
            showNext();
    }

    private static void showNext() {
        if (sQueue.isEmpty()) {
            sShowing = false;
            return;
        }
        sShowing = true;
        Def d = sQueue.remove(0);
        if (d.caption.equals("Achievement unlocked")) chime();
        if (!showCard(d)) {
            notify(d);
            MAIN.postDelayed(AchievementPopup::showNext, 600);
        }
    }

    /// the card in an overlay window, like the launch cover; false when there's no way to draw over the game
    private static boolean showCard(Def d) {
        ShortcutService acc = ShortcutService.instance();
        Context ctx = acc != null ? acc : Session.app();
        if (ctx == null || (acc == null && !Session.overlayAllowed()))
            return false;
        DisplayMetrics dm = ctx.getResources().getDisplayMetrics();
        float u = Math.min(dm.heightPixels, dm.widthPixels) / 800f * Session.overlayScale() / 100f;
        Ui ui = new Ui(ctx, u);

        LinearLayout card = new LinearLayout(ctx);
        card.setOrientation(LinearLayout.HORIZONTAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        card.setPadding(ui.px(12), ui.px(10), ui.px(18), ui.px(10));
        card.setBackground(Ui.rect(Ui.PANEL, ui.px(6)));
        card.setElevation(ui.px(8));

        ImageView badge = new ImageView(ctx);
        badge.setScaleType(ImageView.ScaleType.CENTER_CROP);
        Bitmap bmp = loadIcon(d.icon, ui.px(64));
        if (bmp != null) badge.setImageBitmap(bmp);
        else badge.setBackground(Ui.rect(Ui.BLUE, ui.px(4)));
        LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(ui.px(56), ui.px(56));
        blp.rightMargin = ui.px(14);
        card.addView(badge, blp);

        LinearLayout texts = new LinearLayout(ctx);
        texts.setOrientation(LinearLayout.VERTICAL);
        texts.addView(ui.caps(d.caption));
        TextView title = ui.text(d.title, 19, 0xFFFFFFFF, true);
        title.setSingleLine(true);
        title.setEllipsize(TextUtils.TruncateAt.END);
        title.setPadding(0, ui.px(5), 0, ui.px(3));
        texts.addView(title);
        if (!d.description.isEmpty()) {
            TextView desc = ui.text(d.description, 14, Ui.TEXT2, false);
            desc.setSingleLine(true);
            desc.setEllipsize(TextUtils.TruncateAt.END);
            texts.addView(desc);
        }
        card.addView(texts, new LinearLayout.LayoutParams(ui.px(330), LinearLayout.LayoutParams.WRAP_CONTENT));

        int type = acc != null ? WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY
                 : Build.VERSION.SDK_INT >= 26 ? WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
                 : WindowManager.LayoutParams.TYPE_PHONE;
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
            WindowManager.LayoutParams.WRAP_CONTENT, WindowManager.LayoutParams.WRAP_CONTENT, type,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN | WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED,
            PixelFormat.TRANSLUCENT);
        lp.gravity = Gravity.TOP | Gravity.CENTER_HORIZONTAL;
        lp.y = ui.px(18);
        lp.setTitle("DeckOS achievement");
        WindowManager wm = (WindowManager) ctx.getSystemService(Context.WINDOW_SERVICE);
        try {
            wm.addView(card, lp);
        }
        catch (Exception e) {
            Log.w(Session.TAG, "achievement card: " + e);
            return false;
        }
        card.setTranslationY(-ui.px(120));
        card.setAlpha(0f);
        card.animate().translationY(0).alpha(1f).setDuration(260).start();
        MAIN.postDelayed(() -> card.animate().translationY(-ui.px(120)).alpha(0f).setDuration(240).withEndAction(() -> {
            try { wm.removeView(card); } catch (Exception ignored) {}
            showNext();
        }).start(), SHOW_MS);
        return true;
    }

    private static Bitmap loadIcon(String path, int size) {
        if (path == null || path.isEmpty() || path.startsWith("http") || !new File(path).isFile())
            return null;
        try {
            BitmapFactory.Options o = new BitmapFactory.Options();
            o.inJustDecodeBounds = true;
            BitmapFactory.decodeFile(path, o);
            int sample = 1;
            while (o.outWidth / (sample * 2) >= size && o.outHeight / (sample * 2) >= size)
                sample *= 2;
            o = new BitmapFactory.Options();
            o.inSampleSize = sample;
            return BitmapFactory.decodeFile(path, o);
        }
        catch (Exception e) {
            return null;
        }
    }

    /// no overlay: a heads-up notification
    private static void notify(Def d) {
        Context ctx = Session.app();
        if (ctx == null)
            return;
        NotificationManager nm = (NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm == null)
            return;
        if (Build.VERSION.SDK_INT >= 26 && nm.getNotificationChannel(CHANNEL) == null) {
            NotificationChannel ch = new NotificationChannel(CHANNEL, "Achievements", NotificationManager.IMPORTANCE_HIGH);
            ch.setDescription("Achievements earned in games (GoldBerg)");
            ch.setSound(null, null); // DeckOS plays its own chime
            nm.createNotificationChannel(ch);
        }
        Notification.Builder b = Build.VERSION.SDK_INT >= 26 ? new Notification.Builder(ctx, CHANNEL) : new Notification.Builder(ctx);
        b.setSmallIcon(org.pegasus_frontend.android.R.drawable.deckos_ic_gamepad)
         .setContentTitle(d.caption + ": " + d.title)
         .setContentText(d.description)
         .setAutoCancel(true);
        Bitmap bmp = loadIcon(d.icon, 128);
        if (bmp != null) b.setLargeIcon(bmp);
        if (Build.VERSION.SDK_INT >= 26) b.setTimeoutAfter(8000);
        else b.setPriority(Notification.PRIORITY_HIGH);
        try {
            nm.notify(("ach:" + d.title).hashCode(), b.build());
        }
        catch (Exception e) {
            Log.w(Session.TAG, "achievement notification: " + e);
        }
    }

    private static void chime() {
        Context ctx = Session.app();
        if (ctx == null)
            return;
        int id = ctx.getResources().getIdentifier("deckos_achievement", "raw", ctx.getPackageName());
        if (id == 0)
            return;
        try {
            MediaPlayer mp = MediaPlayer.create(ctx, id, new AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_ASSISTANCE_SONIFICATION)
                .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build(), 0);
            if (mp == null)
                return;
            mp.setOnCompletionListener(MediaPlayer::release);
            mp.start();
        }
        catch (Exception e) {
            Log.w(Session.TAG, "achievement chime: " + e);
        }
    }
}
