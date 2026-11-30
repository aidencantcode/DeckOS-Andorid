// DeckOS - Settings › Permissions and Access
// Every Android permission DeckOS asks for, in one place: what's allowed (state(), JSON for C++'s
// deckos.permissions) and asking for one (request(name)). With PServer / root, the ones Android lets a
// shell grant are granted without a dialog (usage access, running in the background); the others open
// Android's own page for DeckOS.

package com.deckos.ingame;

import android.Manifest;
import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.PowerManager;
import android.provider.Settings;
import android.util.Log;

import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.nio.charset.StandardCharsets;


public final class Permissions {
    private static final int REQUEST_CODE = 7310;
    private static boolean sTriedShellBattery;

    private Permissions() {}

    private static Activity activity() {
        try {
            return org.qtproject.qt5.android.QtNative.activity();
        }
        catch (Throwable e) {
            return null;
        }
    }

    private static boolean granted(Context ctx, String permission) {
        return Build.VERSION.SDK_INT < 23 || ctx.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED;
    }

    private static void open(Context ctx, Intent intent, Intent fallback) {
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
            ctx.startActivity(intent);
        }
        catch (ActivityNotFoundException | SecurityException e) {
            if (fallback == null) {
                Log.w(Session.TAG, "permissions: no page for " + intent.getAction());
                return;
            }
            fallback.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            try {
                ctx.startActivity(fallback);
            }
            catch (Exception e2) {
                Log.w(Session.TAG, "permissions: " + e2);
            }
        }
    }

    /** DECKOS: Properties › Delete / Hide: Android's own "Uninstall this app?" dialog (its app page if that fails) */
    public static void uninstall(String pkg) {
        Activity a = activity();
        if (a == null || pkg == null || pkg.isEmpty()) return;
        Uri uri = Uri.parse("package:" + pkg);
        open(a, new Intent(Intent.ACTION_DELETE, uri), new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, uri));
    }

    private static Intent appDetails(Context ctx) {
        return new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + ctx.getPackageName()));
    }

    static boolean storage(Context ctx) {
        if (Build.VERSION.SDK_INT >= 30)
            return Environment.isExternalStorageManager();
        return granted(ctx, Manifest.permission.WRITE_EXTERNAL_STORAGE);
    }

    static boolean battery(Context ctx) {
        if (Build.VERSION.SDK_INT < 23)
            return true;
        PowerManager pm = (PowerManager) ctx.getSystemService(Context.POWER_SERVICE);
        return pm != null && pm.isIgnoringBatteryOptimizations(ctx.getPackageName());
    }

    static boolean install(Context ctx) {
        return Build.VERSION.SDK_INT < 26 || ctx.getPackageManager().canRequestPackageInstalls();
    }

    static boolean writeSettings(Context ctx) {
        return Build.VERSION.SDK_INT < 23 || Settings.System.canWrite(ctx);
    }

    private static File rootCheckFile(Context ctx) {
        return new File(Privileged.dir(ctx), "root-check.txt");
    }

    /// root answered "uid=0" to the last request
    static boolean rootGranted(Context ctx) {
        File f = rootCheckFile(ctx);
        if (!f.isFile() || f.length() == 0 || f.length() > 4096)
            return false;
        try (FileInputStream in = new FileInputStream(f)) {
            byte[] buf = new byte[(int) f.length()];
            int n = in.read(buf);
            return n > 0 && new String(buf, 0, n, StandardCharsets.UTF_8).contains("uid=0");
        }
        catch (Exception e) {
            return false;
        }
    }

    /// JSON: storage, overlay, usage, notifications, battery, install, writeSettings, pserver, su,
    /// rootGranted (booleans)
    public static String state() {
        Context ctx = Session.app();
        JSONObject o = new JSONObject();
        if (ctx == null)
            return o.toString();
        try {
            o.put("storage", storage(ctx));
            o.put("overlay", Session.overlayAllowed());
            o.put("usage", Foreground.usageAllowed(ctx));
            o.put("notifications", !Session.notificationsBlocked()
                                   && (Build.VERSION.SDK_INT < 33 || granted(ctx, "android.permission.POST_NOTIFICATIONS")));
            o.put("battery", battery(ctx));
            o.put("install", install(ctx));
            o.put("writeSettings", writeSettings(ctx));
            o.put("pserver", Privileged.pserver());
            o.put("su", Privileged.root());
            o.put("rootGranted", rootGranted(ctx));
        }
        catch (Exception e) {
            Log.w(Session.TAG, "permissions state: " + e);
        }
        return o.toString();
    }

    /// asks for one: storage, overlay, usage, notifications, battery, install, writeSettings, root
    public static void request(String name) {
        Context ctx = Session.app();
        if (ctx == null || name == null)
            return;
        String pkg = ctx.getPackageName();
        Uri pkgUri = Uri.parse("package:" + pkg);
        switch (name) {
            case "storage":
                if (Build.VERSION.SDK_INT >= 30) {
                    open(ctx, new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, pkgUri),
                         new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                } else {
                    Activity a = activity();
                    if (a != null && Build.VERSION.SDK_INT >= 23)
                        a.requestPermissions(new String[] { Manifest.permission.READ_EXTERNAL_STORAGE,
                                                            Manifest.permission.WRITE_EXTERNAL_STORAGE }, REQUEST_CODE);
                }
                break;
            case "overlay":
                Session.requestOverlayPermission();
                break;
            case "usage":
                if (!Foreground.grantUsage(ctx))
                    Foreground.openUsageSettings();
                break;
            case "notifications": {
                Activity a = activity();
                if (Build.VERSION.SDK_INT >= 33 && a != null && !granted(ctx, "android.permission.POST_NOTIFICATIONS"))
                    a.requestPermissions(new String[] { "android.permission.POST_NOTIFICATIONS" }, REQUEST_CODE);
                else
                    Session.openNotificationSettings();
                break;
            }
            case "battery":
                // PServer / root: on the battery allowlist and allowed to run in the background, no dialog
                // (once; if Android still says no, the next press opens its own dialog)
                if (Privileged.available() && !sTriedShellBattery) {
                    sTriedShellBattery = true;
                    Privileged.run("dumpsys deviceidle whitelist +" + pkg
                                   + "; cmd appops set " + pkg + " RUN_ANY_IN_BACKGROUND allow"
                                   + "; cmd appops set " + pkg + " RUN_IN_BACKGROUND allow");
                    break;
                }
                if (Build.VERSION.SDK_INT >= 23)
                    open(ctx, new Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, pkgUri),
                         new Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS));
                break;
            case "install":
                if (Build.VERSION.SDK_INT >= 26)
                    open(ctx, new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, pkgUri), appDetails(ctx));
                break;
            case "writeSettings":
                if (Build.VERSION.SDK_INT >= 23)
                    open(ctx, new Intent(Settings.ACTION_MANAGE_WRITE_SETTINGS, pkgUri), appDetails(ctx));
                break;
            case "root": {
                // straight through su (even with PServer there): this is what makes the root manager ask
                File out = rootCheckFile(ctx);
                Privileged.writeText(out, "");
                out.setWritable(true, false);
                out.setReadable(true, false);
                if (!Privileged.askRoot("id > " + Privileged.quote(out.getAbsolutePath())))
                    Log.i(Session.TAG, "permissions: no root on this device");
                break;
            }
            case "app":
                open(ctx, appDetails(ctx), null);
                break;
            default:
                Log.w(Session.TAG, "permissions: unknown " + name);
        }
    }
}
