// DeckOS - media
// Updates and the Store (C++ deckos/Updates): which version of an app is installed and where it came from,
// installing a downloaded APK, and the "Downloads" notifications with their progress bars.
//
// Installing: Android's own installer screen (needs "Install unknown apps" for DeckOS - opened for the user
// the first time), or, with PServer / root and the setting on, `pm install -r` without a screen
// (Session.installPrivileged). An app from the Play Store can't be updated with a GitHub build (they're
// signed by different keys): installerOf() tells, and the Store sends those to the Play Store.

package com.deckos.media;

import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.util.Log;

import androidx.core.app.NotificationCompat;
import androidx.core.content.FileProvider;

import org.json.JSONArray;
import org.json.JSONObject;
import org.pegasus_frontend.android.R;

import java.io.File;
import java.security.MessageDigest;
import java.util.HashMap;
import java.util.Map;


public final class Packages {
    private static final String TAG = "DeckOS/packages";
    private static final String CHANNEL = "deckos_downloads";

    private Packages() {}

    /// { installed, version, code, updated (ms), installer } as JSON
    public static String info(Context ctx, String pkg) {
        JSONObject o = new JSONObject();
        try {
            o.put("installed", false);
            if (ctx == null || pkg == null || pkg.isEmpty())
                return o.toString();
            PackageManager pm = ctx.getPackageManager();
            PackageInfo pi = pm.getPackageInfo(pkg, 0);
            o.put("installed", true);
            o.put("version", pi.versionName == null ? "" : pi.versionName);
            o.put("code", Build.VERSION.SDK_INT >= 28 ? pi.getLongVersionCode() : pi.versionCode);
            o.put("updated", pi.lastUpdateTime);
            o.put("installer", installerOf(ctx, pkg));
        }
        catch (PackageManager.NameNotFoundException e) {
            // not installed
        }
        catch (Exception e) {
            Log.w(TAG, "info " + pkg + ": " + e);
        }
        return o.toString();
    }

    /// { package: { version, code, updated, installer } } for those of the comma-separated list that are installed
    public static String infos(Context ctx, String packages) {
        JSONObject all = new JSONObject();
        if (ctx == null || packages == null) return all.toString();
        Map<String, PackageInfo> found = new HashMap<>();
        try { // one question instead of hundreds
            for (PackageInfo pi : ctx.getPackageManager().getInstalledPackages(0)) found.put(pi.packageName, pi);
        }
        catch (Exception e) {
            Log.w(TAG, "installed packages: " + e);
        }
        for (String pkg : packages.split(",")) {
            PackageInfo pi = found.get(pkg);
            if (pi == null || all.has(pkg)) continue;
            try {
                JSONObject o = new JSONObject();
                o.put("version", pi.versionName == null ? "" : pi.versionName);
                o.put("code", codeOf(pi));
                o.put("updated", pi.lastUpdateTime);
                o.put("installer", installerOf(ctx, pkg));
                all.put(pkg, o);
            }
            catch (Exception ignored) {}
        }
        return all.toString();
    }

    private static long codeOf(PackageInfo pi) { return Build.VERSION.SDK_INT >= 28 ? pi.getLongVersionCode() : pi.versionCode; }

    /// the signing certificate's SHA-256 ("" when it can't be read)
    @SuppressWarnings("deprecation")
    private static String signerOf(PackageInfo pi) {
        try {
            android.content.pm.Signature[] s = null;
            if (Build.VERSION.SDK_INT >= 28 && pi.signingInfo != null)
                s = pi.signingInfo.hasMultipleSigners() ? pi.signingInfo.getApkContentsSigners() : pi.signingInfo.getSigningCertificateHistory();
            if ((s == null || s.length == 0) && pi.signatures != null) s = pi.signatures;
            if (s == null || s.length == 0) return "";
            // the newest certificate of a rotated key is the last one
            byte[] sum = MessageDigest.getInstance("SHA-256").digest(s[s.length - 1].toByteArray());
            StringBuilder hex = new StringBuilder();
            for (byte b : sum) hex.append(String.format("%02x", b));
            return hex.toString();
        }
        catch (Exception e) {
            return "";
        }
    }

    /// a downloaded APK: { package, version, code, sig, otherSigner (an installed one has another signature) };
    /// {} when Android can't read it
    @SuppressWarnings("deprecation")
    public static String apkInfo(Context ctx, String path) {
        JSONObject o = new JSONObject();
        try {
            PackageManager pm = ctx.getPackageManager();
            int what = PackageManager.GET_SIGNATURES | (Build.VERSION.SDK_INT >= 28 ? PackageManager.GET_SIGNING_CERTIFICATES : 0);
            PackageInfo pi = pm.getPackageArchiveInfo(path, what);
            if (pi == null) pi = pm.getPackageArchiveInfo(path, PackageManager.GET_SIGNATURES);
            if (pi == null) return o.toString();
            String sig = signerOf(pi);
            o.put("package", pi.packageName);
            o.put("version", pi.versionName == null ? "" : pi.versionName);
            o.put("code", codeOf(pi));
            o.put("sig", sig);
            boolean other = false;
            try {
                String there = signerOf(pm.getPackageInfo(pi.packageName, what));
                other = !sig.isEmpty() && !there.isEmpty() && !sig.equals(there);
            }
            catch (PackageManager.NameNotFoundException ignored) {}
            o.put("otherSigner", other);
        }
        catch (Exception e) {
            Log.w(TAG, "apk " + path + ": " + e);
        }
        return o.toString();
    }

    /// { exact, apps: [{ package, title, system, launchable, size, lastPlayed, playSeconds }] }. exact: the
    /// sizes hold the apps' data too (needs "Usage access"); else only their APKs
    public static String apps(Context ctx) {
        JSONObject out = new JSONObject();
        JSONArray list = new JSONArray();
        try {
            PackageManager pm = ctx.getPackageManager();
            boolean exact = Build.VERSION.SDK_INT >= 26 && com.deckos.ingame.Session.usageAccessAllowed();
            Map<String, android.app.usage.UsageStats> used = new HashMap<>();
            if (exact) {
                android.app.usage.UsageStatsManager um = (android.app.usage.UsageStatsManager) ctx.getSystemService(Context.USAGE_STATS_SERVICE);
                long now = System.currentTimeMillis();
                Map<String, android.app.usage.UsageStats> stats = um == null ? null : um.queryAndAggregateUsageStats(now - 365L * 24 * 3600 * 1000, now);
                if (stats != null) used.putAll(stats);
            }
            for (ApplicationInfo a : pm.getInstalledApplications(0)) {
                if (a.packageName.equals(ctx.getPackageName())) continue;
                boolean system = (a.flags & ApplicationInfo.FLAG_SYSTEM) != 0;
                boolean launchable = pm.getLaunchIntentForPackage(a.packageName) != null;
                JSONObject o = new JSONObject();
                o.put("package", a.packageName);
                o.put("title", String.valueOf(pm.getApplicationLabel(a)));
                o.put("system", system);
                o.put("launchable", launchable);
                o.put("size", system ? 0 : sizeOf(ctx, a, exact));
                android.app.usage.UsageStats u = used.get(a.packageName);
                o.put("lastPlayed", u == null || u.getLastTimeUsed() < 1000000000000L ? 0 : u.getLastTimeUsed());
                o.put("playSeconds", u == null ? 0 : u.getTotalTimeInForeground() / 1000);
                list.put(o);
            }
            out.put("exact", exact);
        }
        catch (Exception e) {
            Log.w(TAG, "apps: " + e);
        }
        try { out.put("apps", list); } catch (Exception ignored) {}
        return out.toString();
    }

    private static long sizeOf(Context ctx, ApplicationInfo a, boolean exact) {
        if (exact && Build.VERSION.SDK_INT >= 26) {
            try {
                android.app.usage.StorageStatsManager sm = (android.app.usage.StorageStatsManager) ctx.getSystemService(Context.STORAGE_STATS_SERVICE);
                android.app.usage.StorageStats s = sm.queryStatsForPackage(a.storageUuid, a.packageName, android.os.Process.myUserHandle());
                return s.getAppBytes() + s.getDataBytes();
            }
            catch (Exception ignored) {}
        }
        long sum = new File(a.sourceDir == null ? "" : a.sourceDir).length();
        if (a.splitSourceDirs != null)
            for (String s : a.splitSourceDirs) sum += new File(s).length();
        return sum;
    }

    /// opens an app
    public static void start(Context ctx, String pkg) {
        try {
            Intent i = ctx.getPackageManager().getLaunchIntentForPackage(pkg);
            if (i == null) return;
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(i);
        }
        catch (Exception e) {
            Log.w(TAG, "start " + pkg + ": " + e);
        }
    }

    /// Android's own page of an app
    public static void openInfo(Context ctx, String pkg) {
        try {
            Intent i = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + pkg));
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(i);
        }
        catch (Exception e) {
            Log.w(TAG, "info page " + pkg + ": " + e);
        }
    }

    /// shows a folder in the file manager: Android's Files app takes the folder's own document address
    public static boolean openFolder(Context ctx, String path) {
        try {
            path = new File(path).getCanonicalPath(); // /sdcard -> /storage/emulated/0
            String main = android.os.Environment.getExternalStorageDirectory().getCanonicalPath();
            String id;
            if (path.equals(main) || path.startsWith(main + "/")) {
                id = "primary:" + path.substring(Math.min(path.length(), main.length() + 1));
            }
            else if (path.startsWith("/storage/")) { // an SD card or USB drive, by its volume's name
                String rest = path.substring("/storage/".length());
                int slash = rest.indexOf('/');
                id = slash < 0 ? rest + ":" : rest.substring(0, slash) + ":" + rest.substring(slash + 1);
            }
            else {
                return false;
            }
            Uri uri = android.provider.DocumentsContract.buildDocumentUri("com.android.externalstorage.documents", id);
            Intent i = new Intent(Intent.ACTION_VIEW);
            i.setDataAndType(uri, android.provider.DocumentsContract.Document.MIME_TYPE_DIR);
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(i);
            return true;
        }
        catch (Exception e) {
            Log.w(TAG, "folder " + path + ": " + e);
            return false;
        }
    }

    /// the store that installed it ("com.android.vending" = Play Store), "" if sideloaded / unknown
    static String installerOf(Context ctx, String pkg) {
        try {
            PackageManager pm = ctx.getPackageManager();
            String who;
            if (Build.VERSION.SDK_INT >= 30)
                who = pm.getInstallSourceInfo(pkg).getInstallingPackageName();
            else
                who = pm.getInstallerPackageName(pkg);
            return who == null ? "" : who;
        }
        catch (Exception e) {
            return "";
        }
    }

    /// Android lets DeckOS open the installer ("Install unknown apps")
    public static boolean canInstall(Context ctx) {
        return ctx != null && (Build.VERSION.SDK_INT < 26 || ctx.getPackageManager().canRequestPackageInstalls());
    }

    /// Android's "Install unknown apps" switch for DeckOS
    public static void openInstallSettings(Context ctx) {
        if (ctx == null || Build.VERSION.SDK_INT < 26)
            return;
        try {
            Intent i = new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + ctx.getPackageName()));
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(i);
        }
        catch (Exception e) {
            Log.w(TAG, "install settings: " + e);
        }
    }

    /// installs a downloaded APK: privileged (no screen) when asked and possible, else Android's installer.
    /// 0: started, 1: needs "Install unknown apps" (its settings were opened), 2: failed
    public static int install(Context ctx, String path, boolean privileged, String thenStart) {
        if (ctx == null || path == null || !new File(path).isFile())
            return 2;
        if (privileged && com.deckos.ingame.Session.installPrivileged(path, thenStart))
            return 0;
        if (!canInstall(ctx)) {
            openInstallSettings(ctx);
            return 1;
        }
        try {
            Uri uri = FileProvider.getUriForFile(ctx, ctx.getPackageName() + ".files", new File(path));
            Intent i = new Intent(Intent.ACTION_VIEW);
            i.setDataAndType(uri, "application/vnd.android.package-archive");
            i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
            ctx.startActivity(i);
            return 0;
        }
        catch (Exception e) {
            Log.w(TAG, "can't open the installer: " + e);
            return 2;
        }
    }

    /// the app's page in the Play Store (an app installed from there updates there)
    public static void openStorePage(Context ctx, String pkg) {
        if (ctx == null || pkg == null)
            return;
        for (String u : new String[] { "market://details?id=" + pkg, "https://play.google.com/store/apps/details?id=" + pkg }) {
            try {
                Intent i = new Intent(Intent.ACTION_VIEW, Uri.parse(u));
                i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                ctx.startActivity(i);
                return;
            }
            catch (Exception ignored) {}
        }
    }

    /// a download's notification: progress 0-100, -1 unknown, 101 finished, -2 failed (then it can be swiped)
    public static void notifyDownload(Context ctx, int id, String title, String text, int progress) {
        if (ctx == null)
            return;
        try {
            NotificationManager nm = (NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE);
            if (nm == null)
                return;
            if (Build.VERSION.SDK_INT >= 26 && nm.getNotificationChannel(CHANNEL) == null) {
                NotificationChannel ch = new NotificationChannel(CHANNEL, "Downloads", NotificationManager.IMPORTANCE_LOW);
                ch.setDescription("DeckOS and emulator updates being downloaded");
                ch.setShowBadge(false);
                nm.createNotificationChannel(ch);
            }
            boolean running = progress >= -1 && progress <= 100;
            NotificationCompat.Builder b = new NotificationCompat.Builder(ctx, CHANNEL)
                .setSmallIcon(running ? android.R.drawable.stat_sys_download : android.R.drawable.stat_sys_download_done)
                .setContentTitle(title)
                .setContentText(text)
                .setOnlyAlertOnce(true)
                .setOngoing(running)
                .setAutoCancel(!running)
                .setPriority(NotificationCompat.PRIORITY_LOW);
            if (running)
                b.setProgress(100, Math.max(0, progress), progress < 0);
            Intent open = ctx.getPackageManager().getLaunchIntentForPackage(ctx.getPackageName());
            if (open != null) {
                int flags = android.app.PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 23 ? android.app.PendingIntent.FLAG_IMMUTABLE : 0);
                b.setContentIntent(android.app.PendingIntent.getActivity(ctx, 7000 + id, open, flags));
            }
            nm.notify(7000 + id, b.build());
        }
        catch (Exception e) {
            Log.w(TAG, "download notification: " + e);
        }
    }

    public static void cancelNotification(Context ctx, int id) {
        try {
            NotificationManager nm = (NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE);
            if (nm != null) nm.cancel(7000 + id);
        }
        catch (Exception ignored) {}
    }
}
