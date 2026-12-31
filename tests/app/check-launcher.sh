#!/bin/sh
# Exercise Launcher on the host without Android, JNI or a game.
set -eu
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
src=app/src/dev/okarina/app
cat >"$out/Context.java" <<'JAVA'
package android.content;
public class Context {
    public static final int MODE_PRIVATE = 0;
    public SharedPreferences getSharedPreferences(String name, int mode) { return new SharedPreferences(); }
}
JAVA
cat >"$out/PackageManager.java" <<'JAVA'
package android.content.pm;
public class PackageManager {
    public static class NameNotFoundException extends Exception {}
    public static class PackageInfo { public String versionName = "0.0.1"; }
    public PackageInfo getPackageInfo(String name, int flags) throws NameNotFoundException { return new PackageInfo(); }
    public boolean canRequestPackageInstalls() { return false; }
}
JAVA
echo 'package android.content; public class Intent { public Intent(String action, android.net.Uri uri) {} }' >"$out/Intent.java"
cat >"$out/Uri.java" <<'JAVA'
package android.net;
public class Uri {
    private final String value;
    private Uri(String value) { this.value = value; }
    public static Uri parse(String value) { return new Uri(value); }
    public String getScheme() { return java.net.URI.create(value).getScheme(); }
}
JAVA
echo 'package android.provider; public interface OpenableColumns { String DISPLAY_NAME = "_display_name"; }' >"$out/OpenableColumns.java"
echo 'package android.os; public class OperationCanceledException extends RuntimeException {}' >"$out/OperationCanceledException.java"
cat >"$out/CancellationSignal.java" <<'JAVA'
package android.os;
public class CancellationSignal {
    private boolean cancelled;
    public void cancel() { cancelled = true; }
    public boolean isCanceled() { return cancelled; }
    public void throwIfCanceled() { if (cancelled) throw new OperationCanceledException(); }
}
JAVA
cat >"$out/Cursor.java" <<'JAVA'
package android.database;
public class Cursor implements AutoCloseable {
    private final String name;
    public boolean closed;
    public Cursor(String name) { this.name = name; }
    public boolean moveToFirst() { return true; }
    public int getColumnIndex(String column) { return android.provider.OpenableColumns.DISPLAY_NAME.equals(column) ? 0 : -1; }
    public String getString(int index) { assert index == 0 && !closed; return name; }
    public void close() { closed = true; }
}
JAVA
cat >"$out/ParcelFileDescriptor.java" <<'JAVA'
package android.os;
public class ParcelFileDescriptor implements java.io.Closeable {
    private final int fd;
    private final long size;
    public boolean closed;
    public ParcelFileDescriptor(int fd, long size) { this.fd = fd; this.size = size; }
    public long getStatSize() { return size; }
    public int getFd() { assert !closed; return fd; }
    public void close() { closed = true; }
}
JAVA
cat >"$out/ContentResolver.java" <<'JAVA'
package android.content;
import android.database.Cursor;
import android.net.Uri;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
public class ContentResolver {
    public static final String SCHEME_CONTENT = "content";
    public String name;
    public long size = 1024;
    public boolean missing, denied;
    public int opens;
    public Cursor cursor;
    public ParcelFileDescriptor descriptor;
    public Cursor query(Uri uri, String[] columns, String selection, String[] args, String order, CancellationSignal signal) {
        signal.throwIfCanceled();
        assert cursor == null || cursor.closed;
        return cursor = new Cursor(name);
    }
    public ParcelFileDescriptor openFileDescriptor(Uri uri, String mode, CancellationSignal signal)
            throws java.io.FileNotFoundException {
        signal.throwIfCanceled();
        assert "r".equals(mode);
        assert descriptor == null || descriptor.closed;
        if (denied) throw new SecurityException();
        return descriptor = missing ? null : new ParcelFileDescriptor(++opens, size);
    }
}
JAVA
echo 'package android.provider; public class Settings { public static final String ACTION_MANAGE_UNKNOWN_APP_SOURCES = ""; }' >"$out/Settings.java"
echo 'package android.util; public class Log { public static void w(String tag, String text, Throwable e) { throw new AssertionError(e); } }' >"$out/Log.java"
cat >"$out/SharedPreferences.java" <<'JAVA'
package android.content;
public class SharedPreferences {
    private final java.util.Map<String, String> strings = new java.util.HashMap<>();
    public int getInt(String key, int fallback) {
        return Integer.parseInt(strings.getOrDefault(key, Integer.toString(fallback)));
    }
    public boolean getBoolean(String key, boolean fallback) {
        return Boolean.parseBoolean(strings.getOrDefault(key, Boolean.toString(fallback)));
    }
    public String getString(String key, String fallback) { return strings.getOrDefault(key, fallback); }
    public SharedPreferences edit() { return this; }
    public SharedPreferences putInt(String key, int value) { return putString(key, Integer.toString(value)); }
    public SharedPreferences putBoolean(String key, boolean value) { return putString(key, Boolean.toString(value)); }
    public SharedPreferences putString(String key, String value) { strings.put(key, value); return this; }
    public void apply() {}
}
JAVA
cat >"$out/View.java" <<'JAVA'
package android.view;
public class View {
    public static final int GONE = 8, VISIBLE = 0;
    public View(android.content.Context context) {}
    public void setVisibility(int value) {}
    public int getVisibility() { return VISIBLE; }
    public void setClickable(boolean value) {}
    public boolean focusable = true;
    public void setFocusable(boolean value) { focusable = value; }
    public int getHeight() { return 1024; } // Synthetic rows extend to y=1019.
    public int getWidth() { return 1024; }
    public void invalidate() {}
    public void postInvalidateDelayed(long delay) {}
    public Runnable timer;
    public long delay;
    public void postDelayed(Runnable task, long delay) { timer = task; this.delay = delay; }
    public void removeCallbacks(Runnable task) { if (timer == task) timer = null; }
    protected void onDraw(android.graphics.Canvas canvas) {}
    public boolean onTouchEvent(MotionEvent event) { return false; }
    public void onWindowFocusChanged(boolean focused) {}
}
JAVA
cat >"$out/KeyEvent.java" <<'JAVA'
package android.view;
public class KeyEvent {
    public static final int ACTION_DOWN = 0, ACTION_UP = 1;
    private final int action, code, repeats;
    private final boolean cancelled;
    public KeyEvent(int action, int code, int repeats, boolean cancelled) {
        this.action = action;
        this.code = code;
        this.repeats = repeats;
        this.cancelled = cancelled;
    }
    public int getAction() { return action; }
    public int getKeyCode() { return code; }
    public int getRepeatCount() { return repeats; }
    public boolean isCanceled() { return cancelled; }
}
JAVA
echo 'package android.view; public class InputDevice { public static final int SOURCE_JOYSTICK = 0x01000010; }' >"$out/InputDevice.java"
cat >"$out/MotionEvent.java" <<'JAVA'
package android.view;
public class MotionEvent {
    public static final int ACTION_DOWN = 0, ACTION_UP = 1, ACTION_MOVE = 2, ACTION_CANCEL = 3, ACTION_POINTER_DOWN = 5;
    public static final int AXIS_HAT_X = 15, AXIS_HAT_Y = 16;
    private final int action, x, y;
    private float[] hats;
    private float[] horizontal;
    public MotionEvent(int action, int y) { this(action, 512, y); }
    public MotionEvent(int action, int x, int y) { this.action = action; this.x = x; this.y = y; }
    public float getX() { return x; }
    public MotionEvent(float[] hats) { this(ACTION_MOVE, 0); this.hats = hats; }
    public MotionEvent(float[] x, float[] y) { this(y); this.horizontal = x; }
    public boolean isFromSource(int source) { return hats != null && source == InputDevice.SOURCE_JOYSTICK; }
    public int getAction() { return action; }
    public int getActionMasked() { return action; }
    public float getY() { return y; }
    public int getHistorySize() { return hats.length - 1; }
    public float getAxisValue(int axis) { return getHistoricalAxisValue(axis, hats.length - 1); }
    public float getHistoricalAxisValue(int axis, int i) {
        if (axis == AXIS_HAT_X) return horizontal == null ? 0 : horizontal[i];
        assert axis == AXIS_HAT_Y;
        return hats[i];
    }
}
JAVA
cat >"$out/Bitmap.java" <<'JAVA'
package android.graphics;
public class Bitmap {
    public static final int DENSITY_NONE = 0;
    public enum Config { ARGB_8888 }
    public static Bitmap createBitmap(int w, int h, Config config) { throw new AssertionError(); }
    public int getHeight() { return 0; }
    public int getWidth() { return 0; }
    public void setDensity(int value) {}
}
JAVA
echo 'package android.graphics; public class Canvas { public void drawBitmap(Bitmap b, int x, int y, Object p) {} }' >"$out/Canvas.java"
echo 'package android.os; public class SystemClock { public static long now; public static long uptimeMillis() { return now; } }' >"$out/SystemClock.java"
javac --release 11 -Xlint:-options -d "$out" "$out"/*.java "$src/Launcher.java" "$src/Pad.java" \
    "$src/Release.java" "$src/GameStore.java" "$src/GameImport.java" "$src/SharedFolder.java" "$src/RomSource.java" \
    tests/app/LauncherTest.java tests/app/RomSourceTest.java
java -ea -cp "$out" dev.okarina.app.RomSourceTest
java -ea -cp "$out" dev.okarina.app.LauncherTest "$out"
