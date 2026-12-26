// DeckOS - in-game layer
// Quick Settings controls: brightness, Wi-Fi and Bluetooth, switched in place instead of opening
// Android's settings. Android 10+ doesn't let apps switch Wi-Fi, so that (and the network list) goes
// through PServer (`svc wifi`, `cmd wifi ...`) on AYN / Retroid; without it the rows open Android's
// panels. Everything that asks the radios runs off the interface's thread.

package com.deckos.ingame;

import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.res.Resources;
import android.net.ConnectivityManager;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.util.Log;

import java.io.File;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.regex.Matcher;
import java.util.regex.Pattern;


final class QuickControls {
    private QuickControls() {}

    // --- brightness --------------------------------------------------------------------------------

    private static int maxBrightness() {
        try {
            Resources sys = Resources.getSystem();
            int id = sys.getIdentifier("config_screenBrightnessSettingMaximum", "integer", "android");
            if (id != 0) {
                int v = sys.getInteger(id);
                if (v > 0) return v;
            }
        }
        catch (Exception ignored) {}
        return 255;
    }

    static boolean canWriteSettings(Context ctx) {
        return Build.VERSION.SDK_INT < 23 || Settings.System.canWrite(ctx);
    }

    static boolean canSetBrightness(Context ctx) {
        return canWriteSettings(ctx) || Privileged.available();
    }

    static int brightnessPercent(Context ctx) {
        try {
            int v = Settings.System.getInt(ctx.getContentResolver(), Settings.System.SCREEN_BRIGHTNESS);
            return Math.round(100f * v / maxBrightness());
        }
        catch (Exception e) {
            return 50;
        }
    }

    private static long sLastPrivileged = 0;

    /// done: the last value of a drag (always applied; in-between values through PServer are throttled)
    static void setBrightnessPercent(Context ctx, int pct, boolean done) {
        int v = Math.max(1, Math.round(maxBrightness() * Math.max(0, Math.min(100, pct)) / 100f));
        if (canWriteSettings(ctx)) {
            try {
                Settings.System.putInt(ctx.getContentResolver(), Settings.System.SCREEN_BRIGHTNESS_MODE,
                                       Settings.System.SCREEN_BRIGHTNESS_MODE_MANUAL);
                Settings.System.putInt(ctx.getContentResolver(), Settings.System.SCREEN_BRIGHTNESS, v);
                return;
            }
            catch (Exception e) {
                Log.w(Session.TAG, "brightness: " + e);
            }
        }
        long now = System.currentTimeMillis();
        if (!done && now - sLastPrivileged < 250) return; // each `settings` call starts a process
        sLastPrivileged = now;
        Privileged.run("settings put system screen_brightness_mode 0; settings put system screen_brightness " + v);
    }


    // --- state (Wi-Fi, Bluetooth, network), read off the interface's thread -------------------------------
    // Every question to Android's Wi-Fi and Bluetooth services can take a while (they queue behind whatever
    // the radios are doing), and Quick Access used to ask each second on its own thread.

    private static final ExecutorService IO = Executors.newSingleThreadExecutor();
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static volatile boolean sWifiOn = false, sBtOn = false, sHasBt = true, sOnline = false;
    private static volatile long sWifiSetAt = 0, sBtSetAt = 0; // just switched: the radio needs a moment
    private static volatile String sSsid = "";
    private static final AtomicBoolean sReading = new AtomicBoolean();

    static boolean wifiOn() { return sWifiOn; }
    static boolean bluetoothOn() { return sBtOn; }
    static boolean hasBluetooth() { return sHasBt; }
    static boolean online() { return sOnline; }
    /// the network DeckOS is connected to, "" if unknown (named by the last scan)
    static String ssid() { return sSsid; }

    /// reads it all again; `then` runs on the main thread when it's there (may be null)
    static void refresh(Context ctx, Runnable then) {
        if (!sReading.compareAndSet(false, true))
            return;
        final Context app = ctx.getApplicationContext();
        IO.execute(() -> {
            try {
                long now = System.currentTimeMillis();
                WifiManager wm = (WifiManager) app.getSystemService(Context.WIFI_SERVICE);
                if (now - sWifiSetAt > 4000) sWifiOn = wm != null && wm.isWifiEnabled();
                BluetoothAdapter a = adapter();
                sHasBt = a != null;
                if (now - sBtSetAt > 4000) sBtOn = a != null && a.isEnabled();
                ConnectivityManager cm = (ConnectivityManager) app.getSystemService(Context.CONNECTIVITY_SERVICE);
                if (Build.VERSION.SDK_INT >= 23) sOnline = cm != null && cm.getActiveNetwork() != null;
                else {
                    android.net.NetworkInfo info = cm != null ? cm.getActiveNetworkInfo() : null;
                    sOnline = info != null && info.isConnected();
                }
            }
            catch (Exception e) {
                Log.w(Session.TAG, "network state: " + e);
            }
            sReading.set(false);
            if (then != null) MAIN.post(then);
        });
    }


    // --- Wi-Fi -------------------------------------------------------------------------------------

    static boolean canSwitchWifi() { return Privileged.available(); }

    static boolean setWifi(boolean on) {
        sWifiOn = on;
        sWifiSetAt = System.currentTimeMillis();
        return Privileged.run("svc wifi " + (on ? "enable" : "disable"));
    }

    static final class Network {
        String ssid;
        int rssi;
        boolean secure;    // needs a password (or a login)
        boolean connected;
        boolean saved;     // Android knows it already
        String type;       // for `cmd wifi connect-network`: open, owe, wpa2, wpa3; null: only Android can join it
    }

    /// `more`: the radio is still looking, a second answer follows
    interface NetworksCallback { void done(List<Network> networks, boolean more); }

    // "  aa:bb:cc:dd:ee:ff       5180       -57(0:-57/1:-60)       1.234    Name            [WPA2-PSK-CCMP][ESS]"
    // The part in brackets after the signal is there on phones with several antennas (Snapdragon): without
    // allowing for it no line matched, and the list stayed empty.
    private static final Pattern SCAN_LINE = Pattern.compile(
        "^\\s*([0-9a-fA-F:]{17})\\s+(\\d+)\\s+(-?\\d+)\\s*(?:\\([^)]*\\))?\\s+(\\S+)\\s+(.*?)\\s*(\\[.*)?$");
    private static final Pattern STATUS_SSID = Pattern.compile("(?:SSID: |connected to )\"([^\"]*)\"");
    private static final Pattern SAVED_LINE = Pattern.compile("^\\d+\\s+(.*?)\\s{2,}\\S.*$");

    /// the networks around: first what Android already knows (at once), then again after a fresh scan
    static void scanWifi(Context context, NetworksCallback cb) {
        final Context ctx = context.getApplicationContext();
        final Thread t = new Thread(() -> {
            final File first = Privileged.outputFile(ctx, "wifi-known.txt");
            final File second = Privileged.outputFile(ctx, "wifi-scan.txt");
            String info = "cmd wifi status; echo ==; cmd wifi list-networks; echo ==; cmd wifi list-scan-results; echo ==end";
            boolean sent = Privileged.runScript(ctx, "wifi-scan.sh",
                "{ " + info + "; } > wifi-known.txt 2>&1\n"
                + "cmd wifi start-scan >/dev/null 2>&1\n"
                + "sleep 3\n"
                + "{ " + info + "; } > wifi-scan.txt 2>&1\n");
            if (!sent) {
                MAIN.post(() -> cb.done(new ArrayList<>(), false));
                return;
            }
            final List<Network> known = parseNetworks(waitFor(first, 4000));
            if (!known.isEmpty())
                MAIN.post(() -> cb.done(known, true));
            String text = waitFor(second, 9000);
            final List<Network> fresh = parseNetworks(text);
            if (fresh.isEmpty())
                Log.w(Session.TAG, "wifi scan: no networks in " + text.length() + " characters"); // (no names in the log)
            MAIN.post(() -> cb.done(fresh.isEmpty() ? known : fresh, false));
        }, "deckos-wifi");
        t.setDaemon(true);
        t.start();
    }

    /// a script's output file once its last line is there ("" if it never came)
    private static String waitFor(File f, long ms) {
        long until = System.currentTimeMillis() + ms;
        while (System.currentTimeMillis() < until) {
            String s = Privileged.readText(f);
            if (s.contains("==end")) return s;
            try { Thread.sleep(150); } catch (InterruptedException e) { break; }
        }
        return Privileged.readText(f);
    }

    static List<Network> parseNetworks(String text) {
        String[] parts = text.split("(?m)^==(?:end)?\\s*$");
        Matcher sm = STATUS_SSID.matcher(parts.length > 0 ? parts[0] : "");
        final String connected = sm.find() ? sm.group(1) : "";
        sSsid = connected;
        Set<String> saved = new HashSet<>();
        for (String line : (parts.length > 1 ? parts[1] : "").split("\n")) {
            Matcher m = SAVED_LINE.matcher(line.trim());
            if (m.find()) saved.add(m.group(1).replaceAll("^\"|\"$", ""));
        }
        Map<String, Network> best = new LinkedHashMap<>();
        for (String line : (parts.length > 2 ? parts[2] : "").split("\n")) {
            Matcher m = SCAN_LINE.matcher(line);
            if (!m.find()) continue;
            Network n = new Network();
            n.ssid = m.group(5).trim().replaceAll("^\"(.*)\"$", "$1");
            if (n.ssid.isEmpty()) continue; // hidden
            try { n.rssi = Integer.parseInt(m.group(3)); } catch (NumberFormatException e) { n.rssi = -100; }
            String flags = m.group(6) == null ? "" : m.group(6);
            boolean psk = flags.contains("PSK"), sae = flags.contains("SAE");
            n.secure = psk || sae || flags.contains("EAP") || flags.contains("WEP");
            n.type = flags.contains("EAP") || flags.contains("WEP") ? null
                   : psk ? "wpa2" : sae ? "wpa3" : flags.contains("OWE") ? "owe" : "open";
            n.connected = n.ssid.equals(connected);
            n.saved = saved.contains(n.ssid);
            Network old = best.get(n.ssid);
            if (old == null || old.rssi < n.rssi) best.put(n.ssid, n);
        }
        final List<Network> list = new ArrayList<>(best.values());
        Collections.sort(list, (a, b) -> a.connected != b.connected ? (a.connected ? -1 : 1)
                                       : a.saved != b.saved ? (a.saved ? -1 : 1) : b.rssi - a.rssi);
        return list;
    }

    interface JoinCallback { void done(boolean connected); }

    /// joins a network DeckOS can join itself (n.type). The password goes through a script that is deleted
    /// as it runs, never into a log.
    static void join(Context context, final Network n, String password, JoinCallback cb) {
        final Context ctx = context.getApplicationContext();
        final String command = "cmd wifi connect-network " + Privileged.quote(n.ssid) + " " + n.type
                             + (n.secure ? " " + Privileged.quote(password) : "");
        final Thread t = new Thread(() -> {
            File out = Privileged.outputFile(ctx, "wifi-join.txt");
            boolean sent = Privileged.runScript(ctx, "wifi-join.sh", "rm -f wifi-join.sh\n" + command + " >/dev/null 2>&1\n"
                + "i=0; while [ $i -lt 12 ]; do sleep 1; i=$((i+1)); cmd wifi status > wifi-now.tmp 2>&1\n"
                + "grep -qF " + Privileged.quote("\"" + n.ssid + "\"") + " wifi-now.tmp && break; done\n"
                + "{ cat wifi-now.tmp; echo ==end; } > wifi-join.txt; rm -f wifi-now.tmp\n");
            boolean ok = false;
            if (sent) {
                Matcher m = STATUS_SSID.matcher(waitFor(out, 16000));
                ok = m.find() && n.ssid.equals(m.group(1));
            }
            if (ok) sSsid = n.ssid;
            final boolean result = ok;
            MAIN.post(() -> cb.done(result));
        }, "deckos-wifi-join");
        t.setDaemon(true);
        t.start();
    }


    // --- Bluetooth ---------------------------------------------------------------------------------

    @SuppressWarnings("deprecation")
    private static BluetoothAdapter adapter() {
        try { return BluetoothAdapter.getDefaultAdapter(); } catch (Exception e) { return null; }
    }

    /// false: Android's settings have to do it
    static void setBluetooth(boolean on) {
        sBtOn = on;
        sBtSetAt = System.currentTimeMillis();
        IO.execute(() -> {
            BluetoothAdapter a = adapter();
            try {
                if (a != null && (on ? a.enable() : a.disable())) return;
            }
            catch (Exception e) {
                Log.w(Session.TAG, "bluetooth: " + e);
            }
            Privileged.run("svc bluetooth " + (on ? "enable" : "disable"));
        });
    }

    static final class Device {
        String name, address;
        boolean paired, connected, pairing;
    }

    /// `looking`: the search goes on, more may come
    interface DevicesCallback { void changed(List<Device> devices, boolean looking); }

    /// Lists the paired devices and looks for new ones nearby until stop(). Android 12+ wants the "Nearby
    /// devices" permission for that and older ones the location permission; DeckOS gives itself both through
    /// PServer / root. Callbacks on the main thread.
    static final class BluetoothSearch extends BroadcastReceiver {
        private final Context ctx;
        private final DevicesCallback cb;
        private final Map<String, Device> found = new LinkedHashMap<>();
        private volatile boolean stopped = false, looking = true;
        private boolean registered = false;

        BluetoothSearch(Context context, DevicesCallback cb) {
            this.ctx = context.getApplicationContext();
            this.cb = cb;
        }

        void start() {
            IntentFilter f = new IntentFilter(BluetoothDevice.ACTION_FOUND);
            f.addAction(BluetoothDevice.ACTION_NAME_CHANGED);
            f.addAction(BluetoothDevice.ACTION_BOND_STATE_CHANGED);
            f.addAction(BluetoothDevice.ACTION_ACL_CONNECTED);
            f.addAction(BluetoothDevice.ACTION_ACL_DISCONNECTED);
            f.addAction(BluetoothAdapter.ACTION_DISCOVERY_FINISHED);
            f.addAction(BluetoothAdapter.ACTION_STATE_CHANGED);
            ctx.registerReceiver(this, f);
            registered = true;
            IO.execute(this::run);
        }

        @SuppressWarnings("MissingPermission")
        private void run() {
            if (!allowed(ctx) && Privileged.available()) {
                String pkg = ctx.getPackageName();
                Privileged.runScript(ctx, "bt-allow.sh",
                    "for p in BLUETOOTH_CONNECT BLUETOOTH_SCAN ACCESS_COARSE_LOCATION ACCESS_FINE_LOCATION; do\n"
                    + "pm grant " + pkg + " android.permission.$p\ndone\n");
                for (int i = 0; i < 30 && !allowed(ctx) && !stopped; i++) {
                    try { Thread.sleep(100); } catch (InterruptedException e) { return; }
                }
            }
            publish();
            if (stopped) return;
            BluetoothAdapter a = adapter();
            try {
                if (a == null || !a.isEnabled()) looking = false;
                else {
                    if (a.isDiscovering()) a.cancelDiscovery();
                    looking = a.startDiscovery();
                }
            }
            catch (Exception e) {
                Log.w(Session.TAG, "bluetooth search: " + e);
                looking = false;
            }
            publish();
        }

        /// the paired ones first (connected on top), then the new ones that have a name
        @SuppressWarnings("MissingPermission")
        private void publish() {
            final List<Device> list = new ArrayList<>();
            Set<String> have = new HashSet<>();
            try {
                BluetoothAdapter a = adapter();
                Set<BluetoothDevice> bonded = a != null ? a.getBondedDevices() : null;
                if (bonded != null) {
                    for (BluetoothDevice d : bonded) {
                        Device dev = describe(d);
                        dev.paired = true;
                        list.add(dev);
                        have.add(dev.address);
                    }
                }
            }
            catch (Exception e) {
                Log.w(Session.TAG, "paired devices: " + e);
            }
            Collections.sort(list, (x, y) -> x.connected != y.connected ? (x.connected ? -1 : 1) : x.name.compareToIgnoreCase(y.name));
            synchronized (found) {
                for (Device d : found.values())
                    if (!have.contains(d.address)) list.add(d);
            }
            final boolean more = looking;
            MAIN.post(() -> { if (!stopped) cb.changed(list, more); });
        }

        @Override
        public void onReceive(Context c, Intent intent) {
            final BluetoothDevice d = intent.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE);
            final String action = intent.getAction();
            if (stopped) return;
            IO.execute(() -> {
                if (BluetoothAdapter.ACTION_DISCOVERY_FINISHED.equals(action)) looking = false;
                else if (BluetoothAdapter.ACTION_STATE_CHANGED.equals(action)) sBtSetAt = 0;
                else if (d != null) {
                    try {
                        Device dev = describe(d);
                        // nameless beacons, watches and TVs of the whole street would fill the list
                        if (!dev.name.equals(dev.address) || dev.pairing)
                            synchronized (found) { found.put(dev.address, dev); }
                    }
                    catch (Exception e) {
                        Log.w(Session.TAG, "bluetooth device: " + e);
                    }
                }
                publish();
            });
        }

        @SuppressWarnings("MissingPermission")
        void pair(Device d) {
            IO.execute(() -> {
                BluetoothAdapter a = adapter();
                try {
                    if (a == null) return;
                    a.cancelDiscovery(); // pairing while searching often fails
                    looking = false;
                    a.getRemoteDevice(d.address).createBond();
                }
                catch (Exception e) {
                    Log.w(Session.TAG, "pairing: " + e);
                }
                publish();
            });
        }

        @SuppressWarnings("MissingPermission")
        void stop() {
            if (stopped) return;
            stopped = true;
            if (registered) try { ctx.unregisterReceiver(this); } catch (Exception ignored) {}
            IO.execute(() -> {
                BluetoothAdapter a = adapter();
                try { if (a != null) a.cancelDiscovery(); } catch (Exception ignored) {}
            });
        }
    }

    /// Android hides new devices while Location is off
    static boolean locationOff(Context ctx) {
        try {
            android.location.LocationManager lm = (android.location.LocationManager) ctx.getSystemService(Context.LOCATION_SERVICE);
            return Build.VERSION.SDK_INT >= 28 && lm != null && !lm.isLocationEnabled();
        }
        catch (Exception e) {
            return false;
        }
    }

    private static boolean allowed(Context ctx) {
        for (String p : Build.VERSION.SDK_INT >= 31
                ? new String[] { "android.permission.BLUETOOTH_CONNECT", "android.permission.BLUETOOTH_SCAN", "android.permission.ACCESS_FINE_LOCATION" }
                : new String[] { "android.permission.ACCESS_FINE_LOCATION" }) {
            if (ctx.checkCallingOrSelfPermission(p) != android.content.pm.PackageManager.PERMISSION_GRANTED)
                return false;
        }
        return true;
    }

    @SuppressWarnings("MissingPermission")
    private static Device describe(BluetoothDevice d) {
        Device dev = new Device();
        dev.address = d.getAddress();
        dev.name = d.getName() != null && !d.getName().isEmpty() ? d.getName() : dev.address;
        dev.pairing = d.getBondState() == BluetoothDevice.BOND_BONDING;
        dev.paired = d.getBondState() == BluetoothDevice.BOND_BONDED;
        try {
            Object c = d.getClass().getMethod("isConnected").invoke(d); // hidden API, read-only
            dev.connected = c instanceof Boolean && (Boolean) c;
        }
        catch (Throwable ignored) {}
        return dev;
    }
}
