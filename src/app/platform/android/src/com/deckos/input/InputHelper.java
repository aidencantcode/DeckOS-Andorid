// DeckOS - PC keyboard and mouse for games
// Runs as root / PServer in a process of its own (app_process with DeckOS's APK as the class path; started
// by com.deckos.ingame.PcInput), because Android lets no normal app press keys in another app. It connects
// back to DeckOS over the loopback interface, proves itself with the token it was started with, and then
// does what it's told, one line each:
//   k <down 1|0> <Android key code> <meta state> <repeat>   a key of a keyboard
//   m <dx> <dy> <buttons> <wheel>                           the mouse (buttons: 1 left, 2 right, 4 middle)
//   r <event device name>                                   report this controller's right stick
// It ends when the connection does, so nothing stays behind when the keyboard closes or DeckOS dies.
//
// Keys go through Android's input manager (injectInputEvent), not through a virtual USB keyboard: a new
// keyboard device changes the device configuration, and an emulator that doesn't expect that restarts its
// screen - the running game would be lost. The mouse is a real virtual device (/dev/uhid, as scrcpy's
// UHID mouse does it), so Android shows its own pointer and games see a mouse. Device layout: the kernel's
// uhid.h and the USB HID boot mouse (checked 2026-12-26).

package com.deckos.input;

import android.os.SystemClock;
import android.system.Os;
import android.system.OsConstants;
import android.view.InputDevice;
import android.view.InputEvent;
import android.view.KeyCharacterMap;
import android.view.KeyEvent;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.InputStreamReader;
import java.io.PrintWriter;
import java.lang.reflect.Method;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.regex.Matcher;
import java.util.regex.Pattern;


public final class InputHelper {
    private InputHelper() {}

    public static void main(String[] args) {
        if (args.length < 2)
            System.exit(1);
        try (Socket socket = new Socket()) {
            socket.connect(new InetSocketAddress(InetAddress.getByName("127.0.0.1"), Integer.parseInt(args[0])), 4000);
            socket.setTcpNoDelay(true);
            PrintWriter out = new PrintWriter(socket.getOutputStream(), true);
            BufferedReader in = new BufferedReader(new InputStreamReader(socket.getInputStream(), StandardCharsets.US_ASCII));
            Mouse mouse = new Mouse();
            boolean hasMouse = mouse.open();
            Keys keys = new Keys();
            out.println(args[1] + " keys=" + (keys.ready() ? 1 : 0) + " mouse=" + (hasMouse ? 1 : 0));
            String line;
            while ((line = in.readLine()) != null) {
                String[] p = line.split(" ", 2);
                try {
                    if ("r".equals(p[0]) && p.length > 1) {
                        startStick(p[1], out);
                        continue;
                    }
                    String[] v = p.length > 1 ? p[1].split(" ") : new String[0];
                    if ("k".equals(p[0]) && v.length >= 4)
                        keys.send(num(v[0]) == 1, num(v[1]), num(v[2]), num(v[3]));
                    else if ("m".equals(p[0]) && v.length >= 4)
                        mouse.move(num(v[0]), num(v[1]), num(v[2]), num(v[3]));
                }
                catch (Exception e) {
                    System.err.println("DeckOS input: " + e);
                }
            }
            keys.releaseAll();
            mouse.close();
        }
        catch (Throwable e) {
            System.err.println("DeckOS input: " + e);
        }
        System.exit(0); // the stick's thread too
    }

    private static int num(String s) { return Integer.parseInt(s); }


    // --- keys ----------------------------------------------------------------------------------------------

    private static final class Keys {
        private Object manager;
        private Method inject;
        private final java.util.Map<Integer, Long> down = new java.util.HashMap<>();

        Keys() {
            // Android 14 moved the instance to InputManagerGlobal
            for (String name : new String[] { "android.hardware.input.InputManagerGlobal", "android.hardware.input.InputManager" }) {
                try {
                    Class<?> c = Class.forName(name);
                    Object m = c.getMethod("getInstance").invoke(null);
                    Method i = c.getMethod("injectInputEvent", InputEvent.class, int.class);
                    if (m != null) {
                        manager = m;
                        inject = i;
                        return;
                    }
                }
                catch (Throwable ignored) {}
            }
        }

        boolean ready() { return inject != null; }

        void send(boolean press, int code, int meta, int repeat) throws Exception {
            long now = SystemClock.uptimeMillis();
            Long since = down.get(code);
            long at = since != null ? since : now;
            if (press) down.put(code, at);
            else down.remove(code);
            KeyEvent e = new KeyEvent(at, now, press ? KeyEvent.ACTION_DOWN : KeyEvent.ACTION_UP, code, repeat, meta,
                                      KeyCharacterMap.VIRTUAL_KEYBOARD, 0, 0, InputDevice.SOURCE_KEYBOARD);
            if (inject != null)
                inject.invoke(manager, e, 0); // 0: don't wait for the app
        }

        void releaseAll() {
            for (Integer code : new java.util.ArrayList<>(down.keySet())) {
                try { send(false, code, 0, 0); } catch (Exception ignored) {}
            }
        }
    }


    // --- mouse ---------------------------------------------------------------------------------------------

    private static final class Mouse {
        private static final int UHID_DESTROY = 1, UHID_CREATE2 = 11, UHID_INPUT2 = 12;
        private static final int DATA_MAX = 4096;
        // relative mouse: 3 buttons, X, Y, wheel (one signed byte each)
        private static final int[] DESCRIPTOR = {
            0x05, 0x01, 0x09, 0x02, 0xA1, 0x01,             // Generic Desktop, Mouse, Collection (Application)
            0x09, 0x01, 0xA1, 0x00,                         //   Pointer, Collection (Physical)
            0x05, 0x09, 0x19, 0x01, 0x29, 0x03,             //     Buttons 1-3
            0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
            0x95, 0x01, 0x75, 0x05, 0x81, 0x01,             //     5 bits of padding
            0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, //     X, Y, Wheel
            0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06,
            0xC0, 0xC0,
        };
        private FileDescriptor fd;

        boolean open() {
            try {
                fd = Os.open("/dev/uhid", OsConstants.O_RDWR, 0);
                ByteBuffer b = ByteBuffer.allocate(4 + 128 + 64 + 64 + 2 + 2 + 4 * 4 + DATA_MAX).order(ByteOrder.LITTLE_ENDIAN);
                b.putInt(UHID_CREATE2);
                b.put("DeckOS Mouse".getBytes(StandardCharsets.US_ASCII));
                b.position(4 + 128 + 64 + 64);
                b.putShort((short) DESCRIPTOR.length);
                b.putShort((short) 0x06);  // BUS_VIRTUAL
                b.putInt(0).putInt(0).putInt(0).putInt(0); // vendor, product, version, country
                for (int v : DESCRIPTOR) b.put((byte) v);
                Os.write(fd, b.array(), 0, b.capacity());
                // the kernel's messages (start, open...) have to be taken, or its queue fills up
                Thread drain = new Thread(() -> {
                    byte[] buf = new byte[4 + 4 + DATA_MAX + 300];
                    try { while (Os.read(fd, buf, 0, buf.length) > 0) { /* nothing to answer */ } }
                    catch (Exception ignored) {}
                });
                drain.setDaemon(true);
                drain.start();
                return true;
            }
            catch (Throwable e) {
                System.err.println("DeckOS input, no mouse: " + e);
                fd = null;
                return false;
            }
        }

        void move(int dx, int dy, int buttons, int wheel) throws Exception {
            if (fd == null) return;
            ByteBuffer b = ByteBuffer.allocate(4 + 2 + 4).order(ByteOrder.LITTLE_ENDIAN); // shorter is fine: the kernel fills up with zeros
            b.putInt(UHID_INPUT2).putShort((short) 4);
            b.put((byte) buttons).put(s8(dx)).put(s8(dy)).put(s8(wheel));
            Os.write(fd, b.array(), 0, b.capacity());
        }

        void close() {
            if (fd == null) return;
            try {
                Os.write(fd, ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(UHID_DESTROY).array(), 0, 4);
                Os.close(fd);
            }
            catch (Exception ignored) {}
        }

        private static byte s8(int v) { return (byte) Math.max(-127, Math.min(127, v)); }
    }


    // --- the controller's right stick (before Android 14, where DeckOS's service can't hear it) --------------

    private static void startStick(String name, PrintWriter out) {
        Thread t = new Thread(() -> {
            try { readStick(name, out); }
            catch (Throwable e) { System.err.println("DeckOS input, stick: " + e); }
        });
        t.setDaemon(true);
        t.start();
    }

    private static final Pattern ABS = Pattern.compile("(?:ABS \\(0003\\): )?\\b([0-9a-f]{4})\\s+:\\s+value (-?\\d+), min (-?\\d+), max (-?\\d+)");

    private static void readStick(String name, PrintWriter out) throws Exception {
        String event = eventDevice(name);
        if (event == null)
            return;
        // `getevent -p`: every axis with its value and range
        java.util.Map<Integer, int[]> axes = new java.util.HashMap<>();
        Process p = new ProcessBuilder("getevent", "-p", "/dev/input/" + event).redirectErrorStream(true).start();
        try (BufferedReader r = new BufferedReader(new InputStreamReader(p.getInputStream()))) {
            String line;
            while ((line = r.readLine()) != null) {
                Matcher m = ABS.matcher(line);
                if (m.find())
                    axes.put(Integer.parseInt(m.group(1), 16), new int[] { num(m.group(2)), num(m.group(3)), num(m.group(4)) });
            }
        }
        // the right stick is RX/RY or Z/RZ; the other pair is then the triggers, which rest at one end
        int ax = -1, ay = -1;
        for (int[] pair : new int[][] { { 3, 4 }, { 2, 5 } }) {
            if (ax < 0 && centred(axes.get(pair[0])) && centred(axes.get(pair[1]))) {
                ax = pair[0];
                ay = pair[1];
            }
        }
        if (ax < 0)
            return;
        int[] rx = axes.get(ax), ry = axes.get(ay);
        final int size = android.os.Process.is64Bit() ? 24 : 16; // struct input_event
        byte[] buf = new byte[size];
        ByteBuffer b = ByteBuffer.wrap(buf).order(ByteOrder.LITTLE_ENDIAN);
        float x = 0, y = 0;
        try (FileInputStream in = new FileInputStream("/dev/input/" + event)) {
            while (true) {
                int got = 0;
                while (got < size) {
                    int n = in.read(buf, got, size - got);
                    if (n < 0) return;
                    got += n;
                }
                int type = b.getShort(size - 8) & 0xffff, code = b.getShort(size - 6) & 0xffff, value = b.getInt(size - 4);
                if (type == 3 && code == ax) x = scaled(value, rx);
                else if (type == 3 && code == ay) y = scaled(value, ry);
                else if (type == 0) out.println("s " + Math.round(x * 1000) + " " + Math.round(y * 1000));
            }
        }
    }

    private static boolean centred(int[] a) {
        return a != null && a[2] > a[1] && Math.abs(scaled(a[0], a)) < 0.5f;
    }

    private static float scaled(int v, int[] a) {
        return 2f * (v - a[1]) / (a[2] - a[1]) - 1f;
    }

    /// "event5" for the device with this name (/proc/bus/input/devices)
    private static String eventDevice(String name) throws Exception {
        try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(new File("/proc/bus/input/devices"))))) {
            String line;
            boolean mine = false;
            while ((line = r.readLine()) != null) {
                if (line.startsWith("N: Name="))
                    mine = line.substring(8).replace("\"", "").equals(name);
                else if (mine && line.startsWith("H: Handlers=")) {
                    Matcher m = Pattern.compile("event\\d+").matcher(line);
                    if (m.find()) return m.group();
                }
            }
        }
        return null;
    }
}
