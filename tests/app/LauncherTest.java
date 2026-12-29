package dev.okarina.app;

import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import static android.view.KeyEvent.*;

final class Input {
    static final int A = 1, B = 2, SELECT = 4, START = 8, L = 512, R = 256, X = 1024, Y = 2048;
    static int bit(int key) { return key; }
}

final class Updates {
    static Release check(String current) throws IOException {
        return new Release("v0.0.2", "sha256:" + "0".repeat(64), 1, "");
    }
    static void download(android.content.Context context, Release release, java.util.function.IntConsumer progress) {
        throw new AssertionError("unexpected download");
    }
}

final class UpdateProvider {
    static android.content.Intent install(Main app) { throw new AssertionError(); }
}

final class Main extends android.content.Context {
    private final java.util.concurrent.BlockingQueue<Runnable> ui = new java.util.concurrent.LinkedBlockingQueue<>();
    void runOnUiThread(Runnable task) { ui.add(task); }
    void nextCallback() throws InterruptedException {
        Runnable task = ui.poll(5, java.util.concurrent.TimeUnit.SECONDS);
        if (task == null) throw new AssertionError("missing UI callback");
        task.run();
    }
    android.content.pm.PackageManager getPackageManager() { return new android.content.pm.PackageManager(); }
    String getPackageName() { return "test"; }
    android.content.Context getApplicationContext() { return this; }
    void startActivityForResult(android.content.Intent intent, int request) { throw new AssertionError(); }
    void startActivity(android.content.Intent intent) { throw new AssertionError(); }
    final Thread uiThread = Thread.currentThread();
    int launches, cancellations;
    void launchChoice(File file) { launches++; }
    boolean removeOriginal(GameStore.Original source) {
        assert Thread.currentThread() != uiThread : "ROM verification blocked the UI";
        return source.deleteIfUnchanged();
    }
    File getFilesDir() { throw new AssertionError(); }
    void scanAgain() { throw new AssertionError(); }
    void chooseStorage() { throw new AssertionError(); }
    void finish() { throw new AssertionError(); }
    void cancelImport() { cancellations++; }
    boolean isDestroyed() { return false; }
    boolean isFinishing() { return false; }
    boolean isResumedForLauncher() { return true; }
}

public final class LauncherTest {
    private final Main app = new Main();
    private final Launcher launcher = new Launcher(app);
    private final View top, bottom;

    LauncherTest() throws Exception {
        top = launcher.panel(app, 0);
        bottom = launcher.panel(app, 1);
        // Supply the row height normally returned by native paint().
        var row = bottom.getClass().getDeclaredField("row");
        row.setAccessible(true);
        row.setInt(bottom, 100);
    }

    private String label(View panel) throws ReflectiveOperationException {
        var field = panel.getClass().getDeclaredField("label");
        field.setAccessible(true);
        return (String) field.get(panel);
    }

    private void key(int action, int bit) {
        if (!launcher.key(new KeyEvent(action, bit, 0, false))) throw new AssertionError(bit);
    }

    private void warning() {
        key(ACTION_DOWN, Input.X);
        key(ACTION_UP, Input.X);
    }

    private void touch(int action) {
        bottom.onTouchEvent(new MotionEvent(action, 300)); // third row
    }

    private void run(File file) throws Exception {
        Files.write(file.toPath(), new byte[]{1});
        launcher.afterInstall(GameStore.Original.capture(file), false);
        key(ACTION_DOWN, Input.Y);
        warning();
        key(ACTION_UP, Input.Y);
        assert file.exists() : "held Y crossed the warning";

        launcher.afterInstall(GameStore.Original.capture(file), false);
        touch(MotionEvent.ACTION_DOWN);
        warning();
        touch(MotionEvent.ACTION_UP);
        assert file.exists() : "old touch crossed the warning";

        launcher.key(new KeyEvent(ACTION_DOWN, Input.Y, 1, false));
        key(ACTION_UP, Input.Y);
        assert file.exists() : "repeat armed deletion";
        key(ACTION_DOWN, Input.Y);
        launcher.key(new KeyEvent(ACTION_UP, Input.Y, 0, true));
        key(ACTION_UP, Input.Y);
        touch(MotionEvent.ACTION_DOWN);
        touch(MotionEvent.ACTION_CANCEL);
        touch(MotionEvent.ACTION_UP);
        assert file.exists() : "cancelled input";

        touch(MotionEvent.ACTION_DOWN);
        touch(MotionEvent.ACTION_POINTER_DOWN);
        touch(MotionEvent.ACTION_UP);
        bottom.onTouchEvent(new MotionEvent(MotionEvent.ACTION_DOWN, 200));
        touch(MotionEvent.ACTION_UP);
        assert file.exists() : "second finger or changed row";

        key(ACTION_DOWN, Input.Y);
        touch(MotionEvent.ACTION_DOWN);
        bottom.onWindowFocusChanged(false);
        bottom.onWindowFocusChanged(true);
        key(ACTION_UP, Input.Y);
        touch(MotionEvent.ACTION_UP);
        assert file.exists() && app.launches == 0 : "focus loss";

        key(ACTION_DOWN, Input.Y);
        touch(MotionEvent.ACTION_DOWN);
        warning(); // Back, then reopen the same warning.
        warning();
        key(ACTION_UP, Input.Y);
        touch(MotionEvent.ACTION_UP);
        assert file.exists() : "previous warning";

        key(ACTION_DOWN, Input.Y);
        launcher.pause();
        key(ACTION_UP, Input.Y);
        assert file.exists() : "paused launcher";

        key(ACTION_DOWN, Input.Y);
        key(ACTION_UP, Input.Y);
        key(ACTION_DOWN, Input.A);
        key(ACTION_UP, Input.A);
        assert app.launches == 0 : "launched before verification completed";
        app.nextCallback();
        assert !file.exists() && app.launches == 1 : "fresh Y";
        Files.write(file.toPath(), new byte[]{2});
        launcher.afterInstall(GameStore.Original.capture(file), false);
        warning();
        touch(MotionEvent.ACTION_DOWN);
        touch(MotionEvent.ACTION_UP);
        app.nextCallback();
        assert !file.exists() && app.launches == 2 : "fresh tap";

        Files.write(file.toPath(), new byte[]{3});
        launcher.afterInstall(GameStore.Original.capture(file), false);
        warning();
        var stamp = Files.getLastModifiedTime(file.toPath());
        Files.write(file.toPath(), new byte[]{4});
        Files.setLastModifiedTime(file.toPath(), stamp);
        key(ACTION_DOWN, Input.Y);
        key(ACTION_UP, Input.Y);
        app.nextCallback();
        assert file.exists() && app.launches == 2 : "changed original";
        key(ACTION_DOWN, Input.A);
        key(ACTION_UP, Input.A);
        assert app.launches == 3 : "continue after failed verification";

        launcher.progress(1);
        key(ACTION_DOWN, Input.B);
        launcher.progress(2);
        key(ACTION_UP, Input.B);
        assert app.cancellations == 1 : "percentage update lost Cancel";
    }

    private void updates(File folder) throws Exception {
        launcher.open(folder, true, false);
        app.nextCallback(); // scan
        assert label(top).startsWith("OKARINA v0.0.1   /   RG DS\n") : "installed APK during countdown";
        app.nextCallback(); // automatic check
        bottom.onTouchEvent(new MotionEvent(MotionEvent.ACTION_DOWN, 500)); // SELECT becomes START
        bottom.onTouchEvent(new MotionEvent(MotionEvent.ACTION_UP, 500));
        assert label(top).startsWith("OKARINA v0.0.1   /   RG DS\n") : "installed APK after pause";
        key(ACTION_DOWN, Input.A);
        key(ACTION_UP, Input.A);
        assert app.launches == 1 : "pause tap opened the updater";

        launcher.open(folder, true, true);
        app.nextCallback();
        app.nextCallback();
        key(ACTION_DOWN, Input.START); // not visible until the countdown pauses
        key(ACTION_UP, Input.START);
        key(ACTION_DOWN, Input.A);
        key(ACTION_UP, Input.A);
        assert app.launches == 2 : "hidden START opened the updater";

        key(ACTION_DOWN, Input.A);
        bottom.onTouchEvent(new MotionEvent(MotionEvent.ACTION_DOWN, 100));
        key(ACTION_DOWN, Input.START);
        key(ACTION_UP, Input.START);
        key(ACTION_DOWN, Input.B); // Back during the check must not become Later
        app.nextCallback(); // manual offer
        assert label(top).startsWith("OKARINA v0.0.1   /   RG DDS\n") && label(top).contains("v0.0.1 -> v0.0.2")
                : "the offered update must not replace the installed version";
        key(ACTION_UP, Input.B);
        key(ACTION_UP, Input.A);
        bottom.onTouchEvent(new MotionEvent(MotionEvent.ACTION_UP, 100));
        assert app.launches == 2 : "old input crossed the offer";

        key(ACTION_DOWN, Input.A);
        key(ACTION_DOWN, Input.B);
        key(ACTION_UP, Input.B); // Later
        key(ACTION_UP, Input.A);
        assert app.launches == 2 : "held Update now became Play";
        key(ACTION_DOWN, Input.A);
        key(ACTION_UP, Input.A);
        assert app.launches == 3 : "fresh Play after Later";
        launcher.graphics(true, 0, 0, 0);
        assert label(bottom).equals("RG DDS   /   v0.0.1") : "installed APK during graphics preparation";
    }

    public static void main(String[] args) throws Exception {
        new LauncherTest().run(File.createTempFile("source", ".cci", new File(args[0])));
        new LauncherTest().updates(new File(args[0], "empty"));
        System.out.println("PASS launcher gestures");
    }
}
