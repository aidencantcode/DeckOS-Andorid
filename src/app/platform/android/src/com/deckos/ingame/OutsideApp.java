// DeckOS - in-game layer
// The app in front that DeckOS didn't start: opened from Android's home screen, or an emulator running a
// game picked in its own menu. Quick Access shows it and can quit it (then Android's home screen comes, not
// DeckOS). When it is a game of the library, it is shown as that game, and the time played is handed to
// DeckOS's play time the next time DeckOS opens (takeSessions).
//
// Which app: Android's usage stats, else the accessibility service, else PServer / root (dumpsys).
// Which game: C++ writes the library's games into a file (path <tab> title <tab> system; setIndex). Then,
// through PServer / root, the files the app has open right now (/proc/<pid>/fd) - an emulator keeps its disc
// image open - and RetroArch's own history, whose first entry is what it runs. Android games match by package.

package com.deckos.ingame;

import android.app.usage.UsageEvents;
import android.app.usage.UsageStatsManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;


final class OutsideApp {
    private OutsideApp() {}

    private static final String KEY_INDEX = "game_index", KEY_SESSIONS = "outside_sessions";
    private static final long MIN_SESSION_MS = 60000;
    private static final Handler MAIN = new Handler(Looper.getMainLooper());

    static final class Entry {
        String key = "", title = "", system = "";
    }

    // what is in front ("" = Android's home screen, DeckOS, or unknown). Written under the class lock
    private static volatile String sPackage = "";
    private static volatile String sLabel = "";
    private static volatile Entry sGame;
    private static long sSince = 0;              // the current stretch in front (0: not in front)
    private static long sStarted = 0, sPlayed = 0;
    private static long sLookedAt = 0;           // for its game
    private static int sLooks = 0;
    private static long sEventsFrom = 0;

    static boolean present() { return !sPackage.isEmpty(); }
    static String packageName() { return sPackage; }
    /// the library game's title when it was recognised, else the app's name
    static String title() { Entry g = sGame; return g != null ? g.title : sLabel; }
    static String system() { Entry g = sGame; return g != null ? g.system : ""; }
    static boolean isLibraryGame() { return sGame != null; }

    static synchronized long playedMs() {
        return sPlayed + (sSince > 0 ? System.currentTimeMillis() - sSince : 0);
    }

    /// From C++ when the library has loaded: the file with its games
    static void setIndex(String path) {
        if (Session.app() == null) return;
        Session.prefs().edit().putString(KEY_INDEX, path).apply();
        synchronized (OutsideApp.class) { sIndex = null; }
    }

    /// SessionService, every 2 s while DeckOS is in the background without a game of its own;
    /// Quick Access asks once more as it opens. `then` on the main thread if something changed (may be null)
    static void check(Context context, Runnable then) {
        if (Session.app() == null || !BUSY.compareAndSet(false, true))
            return;
        final Context ctx = context.getApplicationContext();
        WORK.execute(() -> {
            try { look(ctx, then); }
            catch (Exception e) { Log.w(Session.TAG, "outside app: " + e); }
            BUSY.set(false);
        });
    }

    private static final java.util.concurrent.ExecutorService WORK = java.util.concurrent.Executors.newSingleThreadExecutor();
    private static final java.util.concurrent.atomic.AtomicBoolean BUSY = new java.util.concurrent.atomic.AtomicBoolean();

    private static void look(Context ctx, Runnable then) {
        if (Session.frontendInFront || Session.sessionOpen())
            return;
        String front = frontPackage(ctx);
        if (front == null)
            return; // nothing new
        boolean changed = false;
        synchronized (OutsideApp.class) {
            long now = System.currentTimeMillis();
            boolean outside = !front.isEmpty() && !front.equals(ctx.getPackageName()) && !isHome(ctx, front);
            if (outside && front.equals(sPackage)) {
                if (sSince == 0) sSince = now; // back in front
            }
            else if (outside) {
                finish(now);
                sPackage = front;
                sLabel = label(ctx, front);
                sStarted = sSince = now;
                sPlayed = 0;
                sLooks = 0;
                sLookedAt = 0;
                changed = true;
                Log.i(Session.TAG, "an app opened outside DeckOS is in front: " + front);
            }
            else if (sSince > 0) { // the home screen: it may come back
                sPlayed += now - sSince;
                sSince = 0;
            }
        }
        changed |= identify(ctx);
        if (changed && then != null)
            MAIN.post(then);
    }

    /// DeckOS is in front again, or starts a game of its own: its stretch ends
    static synchronized void reset() {
        finish(System.currentTimeMillis());
        sPackage = "";
        sLabel = "";
        sGame = null;
        sSince = 0;
        sPlayed = 0;
        sEventsFrom = 0;
    }

    /// keeps the time for DeckOS if it was a game of the library (class lock held)
    private static void finish(long now) {
        if (sSince > 0) sPlayed += now - sSince;
        sSince = 0;
        Entry g = sGame;
        sGame = null;
        if (g == null || sPlayed < MIN_SESSION_MS || Session.app() == null)
            return;
        try {
            JSONArray all = new JSONArray(Session.prefs().getString(KEY_SESSIONS, "[]"));
            all.put(new JSONObject().put("key", g.key).put("start", sStarted / 1000).put("seconds", sPlayed / 1000));
            Session.prefs().edit().putString(KEY_SESSIONS, all.toString()).apply();
            Log.i(Session.TAG, "played outside DeckOS: " + g.title + ", " + sPlayed / 60000 + " min");
        }
        catch (Exception e) {
            Log.w(Session.TAG, "outside session: " + e);
        }
    }

    /// From C++: [{ key, start, seconds }] since the last time
    static synchronized String takeSessions() {
        if (Session.app() == null) return "[]";
        String s = Session.prefs().getString(KEY_SESSIONS, "[]");
        if (!"[]".equals(s)) Session.prefs().edit().remove(KEY_SESSIONS).apply();
        return s;
    }


    // --- which app ---------------------------------------------------------------------------------------------

    private static volatile String sServiceFront = null;

    /// ShortcutService: a window of this app came to the front
    static void onWindow(String pkg) { sServiceFront = pkg; }

    private static final Pattern RESUMED = Pattern.compile("u\\d+\\s+([A-Za-z0-9_.]+)/");

    /// null: no news
    private static String frontPackage(Context ctx) {
        if (Foreground.usageAllowed(ctx)) {
            try {
                UsageStatsManager usm = (UsageStatsManager) ctx.getSystemService(Context.USAGE_STATS_SERVICE);
                long now = System.currentTimeMillis();
                boolean first = sEventsFrom == 0;
                UsageEvents events = usm.queryEvents(first ? now - 6 * 3600 * 1000L : sEventsFrom, now + 1000);
                UsageEvents.Event e = new UsageEvents.Event();
                String front = null;
                long last = first ? now - 1000 : sEventsFrom - 1;
                while (events != null && events.hasNextEvent()) {
                    events.getNextEvent(e);
                    last = Math.max(last, e.getTimeStamp());
                    if (e.getEventType() == Foreground.RESUMED) {
                        if (ctx.getPackageName().equals(e.getPackageName()))
                            front = ""; // DeckOS itself: whatever was there before it isn't any more
                        else if (!Session.ignored(e.getPackageName()))
                            front = e.getPackageName();
                    }
                    else if (e.getEventType() == Foreground.SCREEN_OFF)
                        front = "";
                }
                sEventsFrom = last + 1;
                return front;
            }
            catch (Exception e) {
                Log.w(Session.TAG, "front app: " + e);
            }
        }
        String seen = sServiceFront;
        if (seen != null)
            return Session.ignored(seen) ? null : seen;
        if (!Privileged.available())
            return null;
        String out = shell(ctx, "front-app", "dumpsys activity activities 2>/dev/null | grep -m1 -E 'topResumedActivity|mResumedActivity|ResumedActivity:'", 1500);
        Matcher m = RESUMED.matcher(out);
        return m.find() && !Session.ignored(m.group(1)) ? m.group(1) : null;
    }

    private static boolean isHome(Context ctx, String pkg) {
        try {
            Intent home = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_HOME);
            for (ResolveInfo r : ctx.getPackageManager().queryIntentActivities(home, 0))
                if (r.activityInfo != null && pkg.equals(r.activityInfo.packageName)) return true;
        }
        catch (Exception ignored) {}
        return false;
    }

    private static String label(Context ctx, String pkg) {
        try {
            PackageManager pm = ctx.getPackageManager();
            return pm.getApplicationLabel(pm.getApplicationInfo(pkg, 0)).toString();
        }
        catch (Exception e) {
            return pkg;
        }
    }


    // --- which game --------------------------------------------------------------------------------------------

    private static Map<String, Entry> sIndex; // file name, lower case -> game (null value: two games share it)

    private static Map<String, Entry> index() {
        synchronized (OutsideApp.class) {
            if (sIndex != null) return sIndex;
        }
        Map<String, Entry> map = new HashMap<>();
        String path = Session.prefs().getString(KEY_INDEX, "");
        if (!path.isEmpty() && new File(path).isFile()) {
            try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(path), StandardCharsets.UTF_8))) {
                String line;
                while ((line = r.readLine()) != null) {
                    String[] p = line.split("\t", -1);
                    if (p.length < 3) continue;
                    Entry e = new Entry();
                    e.key = p[0];
                    e.title = p[1];
                    e.system = p[2];
                    map.put(p[0].toLowerCase(Locale.ROOT), e);
                    String name = nameOf(p[0]);
                    if (!p[0].startsWith("android:"))
                        map.put(name, map.containsKey(name) ? null : e);
                }
            }
            catch (Exception e) {
                Log.w(Session.TAG, "game list: " + e);
            }
        }
        synchronized (OutsideApp.class) { sIndex = map; }
        return map;
    }

    private static String nameOf(String path) {
        return path.substring(path.lastIndexOf('/') + 1).toLowerCase(Locale.ROOT);
    }

    /// looks a few times: the emulator's menu may be up for a while before the game is
    private static boolean identify(Context ctx) {
        final String pkg = sPackage;
        long now = System.currentTimeMillis();
        if (pkg.isEmpty() || sSince == 0 || now - sLookedAt < (sLooks < 5 ? 4000 : 20000))
            return false;
        sLookedAt = now;
        sLooks++;
        Map<String, Entry> games = index();
        Entry found = games.get("android:" + pkg.toLowerCase(Locale.ROOT));
        if (found == null && Privileged.available()) {
            String body = "for p in $(pidof " + Privileged.quote(pkg) + "); do ls -l /proc/$p/fd 2>/dev/null; done"
                        + " | grep -o ' -> /.*' | grep -E '/(storage|mnt|data/media|sdcard)/' | sort -u | head -n 200\n";
            if (pkg.startsWith("com.retroarch"))
                body += "for f in /storage/emulated/0/RetroArch/content_history.lpl /storage/emulated/0/RetroArch/playlists/builtin/content_history.lpl"
                      + " /data/data/" + pkg + "/content_history.lpl; do"
                      + " [ -f $f ] && grep -m1 '\"path\"' $f && break; done\n";
            for (String line : shell(ctx, "open-files", body, 2500).split("\n")) {
                int at = line.indexOf(" -> ");
                String path = at >= 0 ? line.substring(at + 4) : line.replaceAll("^\\s*\"path\"\\s*:\\s*\"(.*)\",?\\s*$", "$1");
                int archive = path.indexOf('#'); // RetroArch: "game.zip#game.sfc"
                Entry e = game(games, path);
                if (e == null && archive > 0) e = game(games, path.substring(0, archive));
                if (e != null) { found = e; break; }
            }
        }
        Entry old = sGame;
        if (found == null || (old != null && old.key.equals(found.key)))
            return false; // (a game that loaded and closed its file stays the one)
        synchronized (OutsideApp.class) {
            if (!pkg.equals(sPackage)) return false;
            if (old != null) { // another game in the same emulator
                long t = System.currentTimeMillis();
                finish(t);
                sStarted = sSince = t;
                sPlayed = 0;
            }
            sGame = found;
        }
        Log.i(Session.TAG, "it is a game of the library: " + found.title);
        return true;
    }

    private static Entry game(Map<String, Entry> games, String path) {
        String p = path.trim().toLowerCase(Locale.ROOT);
        if (p.isEmpty()) return null;
        Entry e = games.get(p);
        // the same file through another mount (/data/media/0, /mnt/user/0/...): by its name
        return e != null ? e : games.get(nameOf(p));
    }

    /// runs a script through PServer / root and waits for its output (worker threads only)
    private static String shell(Context ctx, String name, String body, long ms) {
        File f = Privileged.outputFile(ctx, name + ".txt");
        if (!Privileged.runScript(ctx, name + ".sh", "{\n" + body + "\necho ==end\n} > " + name + ".txt 2>/dev/null"))
            return "";
        long until = System.currentTimeMillis() + ms;
        while (System.currentTimeMillis() < until) {
            String s = Privileged.readText(f);
            if (s.contains("==end")) return s;
            try { Thread.sleep(60); } catch (InterruptedException e) { break; }
        }
        return Privileged.readText(f);
    }
}
