// DeckOS - in-game layer
// Privileged commands through "PServer", the command runner that AYN and Retroid firmware ship as the
// system service "PServerBinder" (no root, Shizuku or permission needed). It's how DeckOS switches the
// vendor performance / fan modes, writes CPU and GPU limits (underclocking) and reads the frame counter.
//
// Protocol (documented by ClusterTune, MIT, from the AYN Thor's /system/bin/pservice; checked
// 2026-11-25): transaction code 0, flags 0, no interface token; Parcel = int32 count (2), the shell
// command (UTF-16, at most 255 bytes) and "0" (no output capture). It's fire-and-forget: output comes
// back through files DeckOS creates in its code cache folder (the privileged shell writes into them, so
// they stay DeckOS's and readable), as ClusterTune does with its host launcher.
// Longer work goes into a script in that folder, run with `cd <dir> && sh <script>`.
// A transaction that may have run is never retried.
// Rooted devices without PServer (Magisk, KernelSU): the same commands go through one long-lived `su`
// shell, each in its own background subshell (fire-and-forget, like PServer). The root manager asks
// once; denied, DeckOS stops trying until it restarts. Neither: available() is false and every caller
// falls back (features hidden, or Android's own settings opened).

package com.deckos.ingame;

import android.content.Context;
import android.os.IBinder;
import android.os.Parcel;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;


final class Privileged {
    private static final int MAX_COMMAND_BYTES = 255;
    private static Boolean sAvailable;

    private Privileged() {}

    private static IBinder service() {
        try {
            Object b = Class.forName("android.os.ServiceManager")
                .getMethod("checkService", String.class)
                .invoke(null, "PServerBinder");
            return b instanceof IBinder ? (IBinder) b : null;
        }
        catch (Throwable e) {
            return null;
        }
    }

    /// PServer or root is there (cached once found)
    static boolean available() {
        return pserver() || root();
    }

    /// PServer is there and alive
    static boolean pserver() {
        if (sAvailable != null && sAvailable)
            return true;
        IBinder b = service();
        sAvailable = b != null && b.isBinderAlive();
        return sAvailable;
    }

    private static final java.util.concurrent.ExecutorService WORK = java.util.concurrent.Executors.newSingleThreadExecutor();

    /// Runs one short shell command (fire-and-forget). False if it couldn't be sent.
    /// From an interface thread (Android's or Qt's) it is handed to a worker: PServer can hold the caller until the command
    /// has finished, and `su` has to be started first - that froze Quick Access for seconds.
    static boolean run(String command) {
        if (command == null || command.isEmpty() || command.indexOf('\0') >= 0)
            return false;
        if (onInterfaceThread()) {
            if (!available())
                return false;
            WORK.execute(() -> runNow(command));
            return true;
        }
        return runNow(command);
    }

    /// Android's main thread, or the one Qt draws DeckOS from ("qtMainLoopThread"; it has no looper)
    private static boolean onInterfaceThread() {
        return android.os.Looper.myLooper() == android.os.Looper.getMainLooper()
            || Thread.currentThread().getName().startsWith("qtMain");
    }

    private static boolean runNow(String command) {
        if (!pserver())
            return runRoot(command);
        if (command.getBytes(StandardCharsets.UTF_8).length > MAX_COMMAND_BYTES) {
            Log.w(Session.TAG, "privileged command too long");
            return false;
        }
        IBinder b = service();
        if (b == null || !b.isBinderAlive())
            return false;
        Parcel request = Parcel.obtain();
        Parcel reply = Parcel.obtain();
        try {
            request.writeInt(2);
            request.writeString(command);
            request.writeString("0");
            return b.transact(0, request, reply, 0);
        }
        catch (Throwable e) {
            Log.w(Session.TAG, "PServer: " + e);
            return false;
        }
        finally {
            reply.recycle();
            request.recycle();
        }
    }

    // --- root (no PServer) -----------------------------------------------------------------------------

    private static Boolean sSuPresent;
    private static boolean sSuDenied;
    private static int sSuFailures;
    private static java.lang.Process sSu;
    private static java.io.OutputStream sSuIn;

    /// a `su` binary is there and wasn't refused
    static boolean root() {
        if (sSuDenied)
            return false;
        if (sSuPresent == null) {
            java.util.List<String> dirs = new java.util.ArrayList<>(java.util.Arrays.asList(
                "/system/bin", "/system/xbin", "/sbin", "/su/bin", "/debug_ramdisk", "/data/adb/ksu/bin"));
            String path = System.getenv("PATH");
            if (path != null)
                dirs.addAll(java.util.Arrays.asList(path.split(":")));
            boolean found = false;
            for (String d : dirs)
                if (!d.isEmpty() && new File(d, "su").exists()) { found = true; break; }
            sSuPresent = found;
        }
        return sSuPresent;
    }

    private static synchronized boolean runRoot(String command) {
        if (!root())
            return false;
        try {
            if (sSu != null) {
                try {
                    sSu.exitValue(); // ended: refused, or the root manager stopped it
                    sSu = null;
                    if (++sSuFailures >= 2) { sSuDenied = true; Log.w(Session.TAG, "root refused"); return false; }
                }
                catch (IllegalThreadStateException running) { /* still there */ }
            }
            if (sSu == null) {
                final java.lang.Process p = new ProcessBuilder("su").redirectErrorStream(true).start();
                Thread drain = new Thread(() -> {
                    try (java.io.InputStream in = p.getInputStream()) {
                        byte[] buf = new byte[4096];
                        while (in.read(buf) >= 0) { /* nothing to read: output goes to files */ }
                    }
                    catch (Exception ignored) {}
                }, "deckos-su");
                drain.setDaemon(true);
                drain.start();
                sSu = p;
                sSuIn = p.getOutputStream();
            }
            // its own background subshell: a long or looping command doesn't hold up the next one
            sSuIn.write(("( " + command + " ) </dev/null >/dev/null 2>&1 &\n").getBytes(StandardCharsets.UTF_8));
            sSuIn.flush();
            return true;
        }
        catch (Exception e) {
            Log.w(Session.TAG, "su: " + e);
            sSu = null;
            if (++sSuFailures >= 2) sSuDenied = true;
            return false;
        }
    }

    /// Settings › Permissions and Access › Root access: straight through su, even with PServer there,
    /// so the root manager asks - again after an earlier refusal
    static boolean askRoot(String command) {
        synchronized (Privileged.class) {
            sSuDenied = false;
            sSuFailures = 0;
            sSuPresent = null;
            if (sSu != null) {
                try { sSu.exitValue(); sSu = null; } // ended: start a new shell (a new prompt)
                catch (IllegalThreadStateException running) { /* still there */ }
            }
        }
        return runRoot(command);
    }

    /// The folder for scripts and their output files (DeckOS-owned).
    static File dir(Context ctx) {
        File d = new File(ctx.getCodeCacheDir(), "deckos-priv");
        if (!d.isDirectory())
            d.mkdirs();
        d.setExecutable(true, false);
        d.setReadable(true, false);
        return d;
    }

    /// Writes `body` as a shell script named `name` and runs it in its folder.
    static boolean runScript(Context ctx, String name, String body) {
        File d = dir(ctx);
        File script = new File(d, name);
        if (!writeText(script, "#!/system/bin/sh\n" + body + "\n"))
            return false;
        script.setReadable(true, false);
        script.setExecutable(true, false);
        // in the background of the privileged shell: a long script (a Wi-Fi scan) holds up nobody. Only `sh`
        // itself may be in the background, with nothing of the caller's open: "cd x && sh y >/dev/null &" left
        // a shell behind that kept PServer's pipe open until the script ended - with immersive mode's watcher
        // that was never, and DeckOS froze waiting for it (0.2.4)
        return run("cd " + quote(d.getAbsolutePath()) + " && { sh " + quote(name) + " </dev/null >/dev/null 2>&1 & }");
    }

    /// An empty, DeckOS-owned file the privileged shell can write output into.
    static File outputFile(Context ctx, String name) {
        File f = new File(dir(ctx), name);
        writeText(f, "");
        f.setReadable(true, false);
        f.setWritable(true, false);
        return f;
    }

    static String quote(String s) {
        return "'" + s.replace("'", "'\\''") + "'";
    }

    static boolean writeText(File f, String text) {
        try (FileOutputStream out = new FileOutputStream(f)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
            return true;
        }
        catch (Exception e) {
            Log.w(Session.TAG, "can't write " + f.getName() + ": " + e);
            return false;
        }
    }

    static String readText(File f) {
        if (f == null || !f.isFile())
            return "";
        try (FileInputStream in = new FileInputStream(f)) {
            byte[] buf = new byte[(int) Math.min(f.length(), 256 * 1024)];
            int n = 0, r;
            while (n < buf.length && (r = in.read(buf, n, buf.length - n)) > 0)
                n += r;
            return new String(buf, 0, n, StandardCharsets.UTF_8);
        }
        catch (Exception e) {
            return "";
        }
    }
}
