// DeckOS - in-game layer
// The line to com.deckos.input.InputHelper, the process that presses PC keys and moves the mouse in the
// game (see there). Started through PServer / root when the on-screen keyboard opens, ended when it closes:
// it goes as soon as the connection does. It connects to a port only this process listens on (loopback) and
// has to show the token it was started with; anything else that connects is dropped.

package com.deckos.ingame;

import android.content.Context;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.util.Log;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.io.PrintWriter;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.security.SecureRandom;


final class PcInput {
    interface Listener {
        /// keys / mouse: what works; both false: the helper couldn't start
        void onReady(boolean keys, boolean mouse);
        /// the controller's right stick, -1..1 (only after watchStick)
        void onStick(float x, float y);
    }

    private static final int START_TIMEOUT_MS = 8000;

    private final Handler main = new Handler(Looper.getMainLooper());
    private final Listener listener;
    private HandlerThread thread;
    private Handler sender;
    private volatile ServerSocket server;
    private volatile Socket socket;
    private volatile PrintWriter out;
    private volatile boolean closed = false;

    PcInput(Listener listener) { this.listener = listener; }

    void start(Context ctx) {
        thread = new HandlerThread("deckos-pc-input");
        thread.start();
        sender = new Handler(thread.getLooper());
        final Context app = ctx.getApplicationContext();
        Thread t = new Thread(() -> connect(app), "deckos-pc-input-in");
        t.setDaemon(true);
        t.start();
    }

    private void connect(Context app) {
        boolean ready = false;
        try {
            byte[] random = new byte[16];
            new SecureRandom().nextBytes(random);
            StringBuilder token = new StringBuilder();
            for (byte b : random) token.append(String.format("%02x", b));
            server = new ServerSocket(0, 4, InetAddress.getByName("127.0.0.1"));
            String body = "export CLASSPATH=" + Privileged.quote(app.getPackageCodePath()) + "\n"
                        + "exec app_process /system/bin com.deckos.input.InputHelper " + server.getLocalPort() + " " + token
                        + " > pc-input.txt 2>&1\n";
            if (closed || !Privileged.available() || !Privileged.runScript(app, "pc-input.sh", body)) {
                report(false, false);
                return;
            }
            long until = System.currentTimeMillis() + START_TIMEOUT_MS;
            while (!closed && !ready && System.currentTimeMillis() < until) {
                server.setSoTimeout((int) Math.max(1, until - System.currentTimeMillis()));
                Socket s = server.accept();
                s.setTcpNoDelay(true);
                s.setSoTimeout(2000);
                BufferedReader in = new BufferedReader(new InputStreamReader(s.getInputStream()));
                String hello = in.readLine();
                if (hello == null || !hello.startsWith(token + " ")) {
                    s.close(); // not ours
                    continue;
                }
                s.setSoTimeout(0);
                socket = s;
                out = new PrintWriter(s.getOutputStream(), true);
                ready = true;
                report(hello.contains("keys=1"), hello.contains("mouse=1"));
                String line;
                while (!closed && (line = in.readLine()) != null) {
                    String[] p = line.split(" ");
                    if (p.length == 3 && "s".equals(p[0])) {
                        final float x = Integer.parseInt(p[1]) / 1000f, y = Integer.parseInt(p[2]) / 1000f;
                        main.post(() -> { if (!closed) listener.onStick(x, y); });
                    }
                }
            }
        }
        catch (Exception e) {
            if (!closed) Log.w(Session.TAG, "PC keyboard: " + e);
        }
        if (!ready) report(false, false);
        shut();
    }

    private void report(boolean keys, boolean mouse) {
        Log.i(Session.TAG, "PC keyboard: keys " + keys + ", mouse " + mouse);
        main.post(() -> { if (!closed) listener.onReady(keys, mouse); });
    }

    void key(boolean down, int code, int meta, int repeat) {
        send("k " + (down ? 1 : 0) + " " + code + " " + meta + " " + repeat);
    }

    void mouse(int dx, int dy, int buttons, int wheel) {
        send("m " + dx + " " + dy + " " + buttons + " " + wheel);
    }

    /// the helper reports this controller's right stick (InputDevice name)
    void watchStick(String device) {
        if (device != null && device.indexOf('\n') < 0) send("r " + device);
    }

    private void send(final String line) {
        Handler h = sender;
        if (h == null || closed) return;
        h.post(() -> { PrintWriter w = out; if (w != null) w.println(line); });
    }

    void close() {
        if (closed) return;
        closed = true;
        final Handler h = sender;
        // after the key releases still waiting to go out
        if (h != null) h.post(() -> { shut(); thread.quitSafely(); });
    }

    private void shut() {
        try { if (socket != null) socket.close(); } catch (Exception ignored) {}
        try { if (server != null) server.close(); } catch (Exception ignored) {}
        out = null;
    }
}
