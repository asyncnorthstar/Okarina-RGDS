package dev.okarina.app;

import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import static android.view.KeyEvent.*;

final class Input {
    static final int A = 1, B = 2, SELECT = 4, L = 512, R = 256, X = 1024, Y = 2048;
    static int bit(int key) { return key; }
}

final class Main extends android.content.Context {
    int launches, cancellations;
    void launchChoice(File file) { launches++; }
    boolean removeOriginal(GameStore.Original source) {
        try { return source.deleteIfUnchanged(); }
        catch (IOException e) { throw new AssertionError(e); }
    }
    File getFilesDir() { throw new AssertionError(); }
    void scanAgain() { throw new AssertionError(); }
    void chooseStorage() { throw new AssertionError(); }
    void finish() { throw new AssertionError(); }
    void cancelImport() { cancellations++; }
    void runOnUiThread(Runnable task) { throw new AssertionError(); }
    boolean isDestroyed() { return false; }
    boolean isFinishing() { return false; }
    boolean isResumedForLauncher() { return true; }
}

public final class LauncherTest {
    private final Main app = new Main();
    private final Launcher launcher = new Launcher(app);
    private final View bottom;

    LauncherTest() throws Exception {
        launcher.panel(app, 0);
        bottom = launcher.panel(app, 1);
        // Supply the row height normally returned by native paint().
        var row = bottom.getClass().getDeclaredField("row");
        row.setAccessible(true);
        row.setInt(bottom, 100);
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
        assert !file.exists() && app.launches == 1 : "fresh Y";
        Files.write(file.toPath(), new byte[]{2});
        launcher.afterInstall(GameStore.Original.capture(file), false);
        warning();
        touch(MotionEvent.ACTION_DOWN);
        touch(MotionEvent.ACTION_UP);
        assert !file.exists() && app.launches == 2 : "fresh tap";

        launcher.progress(1);
        key(ACTION_DOWN, Input.B);
        launcher.progress(2);
        key(ACTION_UP, Input.B);
        assert app.cancellations == 1 : "percentage update lost Cancel";
    }

    public static void main(String[] args) throws Exception {
        new LauncherTest().run(File.createTempFile("source", ".cci", new File(args[0])));
        System.out.println("PASS launcher gestures");
    }
}
