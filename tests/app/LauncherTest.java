package dev.okarina.app;

import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import static android.view.KeyEvent.*;

final class Input {
    static final int A = 1, B = 2, SELECT = 4, START = 8, L = 512, R = 256, X = 1024, Y = 2048;
    static final int UP = Pad.UP, DOWN = Pad.DOWN, LEFT = Pad.LEFT, RIGHT = Pad.RIGHT;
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
    final android.content.SharedPreferences prefs = new android.content.SharedPreferences();
    @Override public android.content.SharedPreferences getSharedPreferences(String name, int mode) {
        assert name.equals("launcher");
        return prefs;
    }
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
    int launches, cancellations, exits, storage, pickers;
    File expectedImport;
    String progress(String request, String region, int language) {
        assert Thread.currentThread() != uiThread;
        if (request.equals("menu"))
            return "USA Rev 1\tIn-game saves   1\tSave states   2\nsaves|In-game saves\nstates|Save states\nback|Back";
        if (request.equals("saves"))
            return "In-game saves\nsaves:backup|Back up\nsaves:restore|Restore\nmenu|Back";
        if (request.equals("saves:backup"))
            return "Replace all?\nsaves|Cancel\nsaves:backup:token|\t\tReplace";
        throw new AssertionError(request);
    }
    String offer = "", resumed, checked;
    String checkState(String pin) {
        assert Thread.currentThread() != uiThread;
        checked = pin;
        return offer;
    }
    void resumeState(String name) { resumed = name; }
    void launchChoice(File file) {
        assert java.util.Objects.equals(file, expectedImport) : "unexpected launch: " + file;
        expectedImport = null;
        launches++;
    }
    boolean removeOriginal(GameStore.Original source) {
        assert Thread.currentThread() != uiThread : "ROM verification blocked the UI";
        return source.deleteIfUnchanged();
    }
    File getFilesDir() { return new File("."); }
    Runnable rescan = () -> { throw new AssertionError("unexpected rescan"); };
    void scanAgain() { rescan.run(); }
    void chooseRom() { pickers++; }
    Launcher.Check check = Launcher.Check.OK;
    boolean cleared;
    int repairPicks, repairs, checks;
    Launcher.Check checkInstallation(String expected, java.util.function.IntConsumer progress) {
        assert Thread.currentThread() != uiThread : "Installation check blocked the UI";
        checks++;
        progress.accept(80);
        return check;
    }
    boolean resetGraphics() { cleared = true; return true; }
    void chooseRepairRom() { repairPicks++; }
    void repair(RomSource rom, String region) {
        assert rom.name.equals("ok.cci") && region.equals("USA");
        repairs++;
    }
    void chooseStorage() { storage++; }
    void finish() { exits++; }
    void cancelImport() { cancellations++; }
    boolean isDestroyed() { return false; }
    boolean isFinishing() { return false; }
    boolean isResumedForLauncher() { return true; }
}

public final class LauncherTest {
    private final Main app;
    private final Launcher launcher;
    private final View top, bottom;
    private final int[] rows;

    LauncherTest() throws Exception {
        this(new Main());
    }

    private static LauncherTest withAutomaticStart() throws Exception {
        Main app = new Main();
        app.prefs.edit().putBoolean("autostart", true).apply();
        return new LauncherTest(app);
    }

    private LauncherTest(Main app) throws Exception {
        this.app = app;
        launcher = new Launcher(app);
        top = launcher.panel(app, 0);
        bottom = launcher.panel(app, 1);
        assert !top.focusable && !bottom.focusable : "Android would take the first D-pad key after touch";
        var field = bottom.getClass().getDeclaredField("rows");
        field.setAccessible(true);
        rows = (int[])field.get(bottom);
    }

    private String label(View panel) throws ReflectiveOperationException {
        var field = panel.getClass().getDeclaredField("label");
        field.setAccessible(true);
        return (String) field.get(panel);
    }

    private void key(int action, int bit) {
        if (!launcher.key(new KeyEvent(action, bit, 0, false))) throw new AssertionError(bit);
    }

    private void press(int bit) {
        key(ACTION_DOWN, bit);
        key(ACTION_UP, bit);
    }

    private void warning() {
        press(Input.DOWN);
        press(Input.A);
    }

    private void hats(float... values) {
        assert launcher.motion(new MotionEvent(values));
    }

    private int cursor() throws ReflectiveOperationException {
        return (int) field("cursor");
    }

    private void touch(int action, int y) {
        // Simulate the layout returned by paint(). Its origin differs
        // from the old text margin and its rows start at 140, 220, 300.
        rows[0] = 140;
        rows[1] = 80;
        bottom.onTouchEvent(new MotionEvent(action, y));
    }

    private void tap(int y) {
        touch(MotionEvent.ACTION_DOWN, y);
        touch(MotionEvent.ACTION_UP, y);
    }

    private void touch(int action) {
        touch(action, 300);
    }

    private void run(File file) throws Exception {
        Files.write(file.toPath(), new byte[]{1});
        launcher.afterInstall(GameStore.Original.capture(file), false);
        warning();
        assert label(top).contains("\nsource ") && label(top).contains("...")
                && label(top).endsWith(".cci\n1 MiB") && !label(top).contains(file.getName())
                : "the source name must leave room for the file size";
        assert cursor() == 1 && label(bottom).equals("Keep and play\nBack\nDelete and play");
        press(Input.A);
        assert file.exists() && app.launches == 0 && label(bottom).endsWith("Delete ROM...")
                : "second A must cancel deletion";
        tap(220);
        tap(220);
        assert file.exists() && app.launches == 0 && label(bottom).endsWith("Delete ROM...")
                : "repeat tap must cancel deletion";

        warning();
        press(Input.DOWN);
        press(Input.B);
        assert file.exists() && app.launches == 0 && label(bottom).endsWith("Delete ROM...")
                : "B must cancel even with deletion selected";

        key(ACTION_DOWN, Input.A);
        tap(220);
        key(ACTION_UP, Input.A);
        assert file.exists() && app.launches == 0 && label(bottom).endsWith("Delete and play")
                : "held A crossed the warning";

        launcher.afterInstall(GameStore.Original.capture(file), false);
        touch(MotionEvent.ACTION_DOWN);
        warning();
        touch(MotionEvent.ACTION_UP);
        assert file.exists() : "old touch crossed the warning";

        press(Input.DOWN);
        assert cursor() == 2;
        launcher.key(new KeyEvent(ACTION_DOWN, Input.A, 1, false));
        key(ACTION_UP, Input.A);
        assert file.exists() : "repeat armed deletion";
        key(ACTION_DOWN, Input.A);
        launcher.key(new KeyEvent(ACTION_UP, Input.A, 0, true));
        key(ACTION_UP, Input.A);
        touch(MotionEvent.ACTION_DOWN);
        touch(MotionEvent.ACTION_CANCEL);
        touch(MotionEvent.ACTION_UP);
        assert file.exists() : "cancelled input";

        touch(MotionEvent.ACTION_DOWN);
        touch(MotionEvent.ACTION_POINTER_DOWN);
        touch(MotionEvent.ACTION_UP);
        touch(MotionEvent.ACTION_DOWN, 220);
        touch(MotionEvent.ACTION_UP);
        assert file.exists() : "second finger or changed row";

        key(ACTION_DOWN, Input.A);
        press(Input.DOWN);
        key(ACTION_UP, Input.A);
        assert file.exists() && app.launches == 0 && cursor() == 2 : "A moved to another action";
        key(ACTION_DOWN, Input.A);
        bottom.onWindowFocusChanged(false);
        bottom.onWindowFocusChanged(true);
        key(ACTION_UP, Input.A);
        touch(MotionEvent.ACTION_DOWN);
        top.onWindowFocusChanged(false);
        top.onWindowFocusChanged(true);
        touch(MotionEvent.ACTION_UP);
        assert file.exists() && app.launches == 0 : "focus loss";

        key(ACTION_DOWN, Input.A);
        touch(MotionEvent.ACTION_DOWN);
        tap(220); // Back, then reopen the same warning.
        warning();
        key(ACTION_UP, Input.A);
        touch(MotionEvent.ACTION_UP);
        assert file.exists() && label(bottom).endsWith("Delete and play") : "previous warning";

        press(Input.DOWN);
        key(ACTION_DOWN, Input.A);
        launcher.pause();
        key(ACTION_UP, Input.A);
        assert file.exists() : "paused launcher";

        press(Input.A);
        press(Input.A);
        assert app.launches == 0 : "launched before verification completed";
        app.nextCallback();
        assert !file.exists() && app.launches == 1 : "fresh A";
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
        press(Input.DOWN);
        press(Input.A);
        app.nextCallback();
        assert file.exists() && app.launches == 2 : "changed original";
        key(ACTION_DOWN, Input.A);
        key(ACTION_UP, Input.A);
        assert app.launches == 3 : "continue after failed verification";
    }

    private void importProgress(File folder) throws Exception {
        launcher.open(folder, new GameStore(folder), true, false);
        app.nextCallback();
        Runnable start = top.timer;
        assert start != null;
        SystemClock.now = 100;
        launcher.progress(-1);
        app.nextCallback(); // Ignore the late update result and countdown callback.
        start.run();
        assert top.timer == null && field("update") == null && app.launches == 0;
        assert java.util.Arrays.equals((String[])field("home"), new String[]{"RG DS", "v0.0.1", "", ""});
        assert field("importStep").toString().equals("GAME") && (int)field("importPercent") < 0
                : "no percentage before the byte count is known";
        assert label(top).isEmpty() && label(bottom).isEmpty() && rows[1] == 0;
        long opened = (long)field("opened");
        SystemClock.now += 200;
        key(ACTION_DOWN, Input.A);
        launcher.progress(1);
        launcher.progress(2);
        assert (int)field("importPercent") == 2;
        key(ACTION_UP, Input.A);
        assert app.cancellations == 1 : "percentage update lost Cancel";
        press(Input.B);
        assert app.cancellations == 2 : "B must cancel the pending import";
        touch(MotionEvent.ACTION_DOWN, 140);
        launcher.progress(99);
        bottom.onTouchEvent(new MotionEvent(MotionEvent.ACTION_UP, 140));
        assert app.cancellations == 3 : "percentage update lost the Cancel touch row";
        key(ACTION_DOWN, Input.A);
        launcher.progress(100);
        key(ACTION_UP, Input.A);
        assert field("importStep").toString().equals("INSTALL") && (int)field("importPercent") < 0
                : "verified bytes do not measure file sync";
        assert label(top).isEmpty() && label(bottom).equals("Internal storage") && rows[1] == 0;
        assert (long)field("opened") == opened && !launcher.goBack() && app.cancellations == 3
                : "a held button crossed the end of verification";
        launcher.hide(); // Main hides the import panels before preparing Vulkan.
        SystemClock.now += 200;
        launcher.graphics(false, 0, 0, 0);
        assert (long)field("opened") == opened : "title animation restarted between steps";
        assert (int)field("phase") == 0 && (int)field("total") == 0 && field("importStep") == null;
        launcher.graphics(false, 2, 1, 4);
        assert (int)field("done") == 1 && (int)field("total") == 4;
        launcher.hide();
        launcher.graphics(false, 0, 0, 0);
        assert (int)field("phase") == 0 && (int)field("importPercent") < 0
                : "a warm start must not show the old installation";
    }

    private Object field(String name) throws ReflectiveOperationException {
        var field = Launcher.class.getDeclaredField(name);
        field.setAccessible(true);
        return field.get(launcher);
    }

    @SuppressWarnings("unchecked")
    private void addRom(File file, String region) throws ReflectiveOperationException {
        // Supply a scan result without calling the native ROM identifier.
        ((java.util.List<File>)field("files")).add(file);
        ((java.util.List<String>)field("regions")).add(region);
    }

    private void firstInstall(File folder) throws Exception {
        launcher.open(folder, null, false, false);
        app.nextCallback();
        String prefix = "first\n" + "W".repeat(22) + "\ud83d\udcc1";
        String suffix = "\ud83d\udcc1" + "W".repeat(19) + "-USA.3ds";
        File rom = new File(folder, prefix + "W".repeat(140) + suffix);
        addRom(rom, "USA");
        addRom(new File(folder, "other.cci"), "EUR");
        // Redraw the picker with both candidates.
        var menu = Launcher.class.getDeclaredMethod("menu");
        menu.setAccessible(true);
        menu.invoke(launcher);
        assert label(top).endsWith(prefix.replace('\n', ' ') + "..." + suffix)
                : "the scan keeps whole characters at both ends of a long filename";
        assert label(bottom).startsWith("Install & Play\nGame  1/2\nChoose ROM\n");
        app.expectedImport = rom;
        press(Input.A);
        assert app.launches == 1 : "first install asked for confirmation";
    }

    private void documentInstall(File folder) throws Exception {
        launcher.open(folder, null, false, false);
        app.nextCallback();
        String guide = label(bottom);
        assert guide.startsWith("Search again\nChoose ROM\n") && launcher.waitingForRom();
        tap(220);
        assert app.pickers == 1 && !launcher.waitingForRom() : "resume would rescan during the picker";
        launcher.documentCancelled();
        assert label(bottom).equals(guide) && launcher.waitingForRom() && app.launches == 0;

        press(Input.DOWN);
        press(Input.A);
        assert app.pickers == 2;
        int[] cancelled = {0}, installed = {0};
        launcher.readingRom(() -> cancelled[0]++);
        assert label(bottom).equals("Cancel") && !launcher.waitingForRom();
        assert launcher.goBack() && cancelled[0] == 1 : "system Back must cancel the read";
        launcher.documentCancelled();
        tap(220);
        launcher.readingRom(() -> cancelled[0]++);
        key(ACTION_DOWN, Input.A);
        launcher.documentPreview("download.3ds", "EUR", () -> installed[0]++);
        key(ACTION_UP, Input.A);
        assert cancelled[0] == 1 && installed[0] == 0 : "held Cancel crossed the preview";
        assert label(bottom).equals("Install & Play\nBack") && !launcher.waitingForRom();
        String preview = label(top);
        assert preview.contains("download.3ds") && preview.contains("EUR")
                && preview.contains("Internal storage") && preview.contains("487 MiB");
        press(Input.A);
        assert installed[0] == 1 && app.launches == 0 : "first document install must use the chosen source";
    }

    private void documentReplacement(File folder) throws Exception {
        app.prefs.edit().putString("volume", "SD1").putString("name.SD1", "current.cci")
                .putString("region.SD1", "USA").apply();
        launcher.open(folder, new GameStore(folder), true, true);
        app.nextCallback();
        File scanned = new File(folder, "folder.3ds");
        addRom(scanned, "JPN");
        tap(220); // Options
        tap(220); // Game
        tap(300); // Choose ROM
        assert app.pickers == 1 && top.timer == null;
        int[] installed = {0};
        Runnable install = () -> installed[0]++;
        launcher.documentPreview("download.cci", "EUR", install);
        String preview = label(top);
        assert preview.contains("SD card SD1") && preview.contains("477 MiB SD") && preview.contains("10 MiB internal")
                && preview.contains("download.cci") && preview.contains("EUR") && !preview.contains("folder.3ds");
        press(Input.B);
        assert launcher.matchesSelection(new RomSource(scanned), "JPN") && label(top).contains("folder.3ds")
                && top.timer == null && installed[0] == 0 : "Back lost the folder selection";
        tap(300);
        assert app.pickers == 2;
        launcher.documentPreview("download.cci", "EUR", install);
        tap(140);
        assert cursor() == 0 && label(bottom).equals("Cancel\n\t\tReplace & Play");
        assert label(top).contains("USA\ncurrent.cci") && label(top).contains("EUR\ndownload.cci")
                && label(top).contains("SD card SD1") && !label(top).contains("JPN");
        tap(140); // Repeating Install must cancel.
        assert label(top).contains("download.cci") && label(bottom).equals("Install & Play\nBack")
                && installed[0] == 0;
        press(Input.A);
        press(Input.DOWN);
        press(Input.A);
        assert installed[0] == 1 && app.launches == 0 : "replacement must import only the chosen document";
    }

    private void recreatedPicker(File folder, boolean installed) throws Exception {
        int[] installs = {0};
        launcher.afterDocumentScan(() ->
                launcher.documentPreview("picked.3ds", "EUR", () -> installs[0]++));
        launcher.open(folder, installed ? new GameStore(folder) : null, installed, false);
        app.nextCallback();
        assert label(top).contains("picked.3ds") && top.timer == null && !(boolean)field("automatic")
                && !launcher.waitingForRom();
        press(Input.A);
        if (installed) {
            assert installs[0] == 0 && label(bottom).equals("Cancel\n\t\tReplace & Play")
                    : "picker result bypassed the recovered installation";
        } else assert installs[0] == 1;
        assert app.launches == 0 && top.timer == null;

        // A later scan must not reopen an already handled picker result.
        launcher.open(folder, null, false, false);
        app.nextCallback();
        assert launcher.waitingForRom() && label(bottom).startsWith("Search again");
    }

    private void documentErrors(File folder) throws Exception {
        launcher.open(folder, null, false, false);
        app.nextCallback();
        int requests = 0;
        for (String kind : new String[]{"not_card", "unreadable", "revision", "picker", "verif", "changed"}) {
            tap(220);
            requests++;
            assert app.pickers == requests && !launcher.waitingForRom();
            launcher.refusal(kind, folder, false);
            String message = label(top);
            if (kind.equals("not_card")) assert message.contains(".cci") && message.contains(".3ds") : message;
            if (kind.equals("unreadable")) assert message.contains("read") : message;
            if (kind.equals("revision")) assert message.contains("revision") : message;
            if (kind.equals("picker")) assert message.contains("folder") : message;
            if (kind.equals("verif")) assert message.contains("damaged") : message;
            if (kind.equals("changed")) assert message.contains("changed") && message.contains("again") : message;
            assert label(bottom).startsWith("Search again\nChoose ROM\n") && !label(bottom).contains("Play");
        }
        boolean[] rescanned = {false};
        app.rescan = () -> rescanned[0] = true;
        tap(140); // Search again still scans the folder.
        assert rescanned[0] && app.pickers == requests && app.launches == 0 && app.exits == 0;
    }

    private void replacement(File folder, boolean card) throws Exception {
        app.prefs.edit().putString("name", "current.cci").putString("region", "USA")
                .putString("name.SD1", "on-card.cci").putString("region.SD1", "USA")
                .putString("volume", card ? "SD1" : "internal").apply();
        GameStore store = new GameStore(Files.createTempDirectory(folder.getParentFile().toPath(), "private").toFile());
        if (card) {
            Files.createDirectory(store.staging.toPath());
            store.stageTitle("installed-on-card.cci", "USA");
            Files.writeString(store.staging.toPath().resolve("stamp"), "current");
            store.publish();
        }
        launcher.open(folder, store, true, card);
        app.nextCallback();
        File other = new File(folder, "replacement.3ds");
        addRom(other, "EUR");
        tap(220); // Options
        tap(220); // Game
        tap(140); // Install & Play
        String prompt = "Cancel\n\t\tReplace & Play";
        assert cursor() == 0 && label(bottom).equals(prompt) && top.timer == null;
        String message = label(top);
        assert message.contains(card ? "SD card SD1" : "Internal storage");
        assert message.contains("USA\n" + (card ? "installed-on-card.cci" : "current.cci"))
                && message.contains("EUR\nreplacement.3ds") && message.contains("previous ROM");
        RomSource chosen = new RomSource(other);
        assert launcher.matchesSelection(chosen, "EUR") && !launcher.matchesSelection(chosen, "JPN");
        tap(140);
        assert label(bottom).startsWith("Install & Play") && app.launches == 0 : "repeated tap";
        press(Input.A);
        press(Input.A);
        assert label(bottom).startsWith("Install & Play") && app.launches == 0 : "repeated A";

        press(Input.A);
        press(Input.DOWN);
        press(Input.B);
        assert label(bottom).startsWith("Install & Play") && top.timer == null;
        press(Input.A);
        assert launcher.goBack() && label(bottom).startsWith("Install & Play") : "system Back";
        key(ACTION_DOWN, Input.A);
        tap(140);
        press(Input.DOWN);
        key(ACTION_UP, Input.A);
        launcher.key(new KeyEvent(ACTION_DOWN, Input.A, 1, false));
        key(ACTION_UP, Input.A);
        key(ACTION_DOWN, Input.A);
        launcher.key(new KeyEvent(ACTION_UP, Input.A, 0, true));
        touch(MotionEvent.ACTION_DOWN, 220);
        bottom.onTouchEvent(new MotionEvent(MotionEvent.ACTION_UP, -1, 220));
        assert app.launches == 0 : "released outside the panel";
        touch(MotionEvent.ACTION_DOWN, 220);
        touch(MotionEvent.ACTION_MOVE, 140);
        touch(MotionEvent.ACTION_UP, 220);
        assert app.launches == 0 : "dragged across Cancel";
        touch(MotionEvent.ACTION_DOWN, 220);
        touch(MotionEvent.ACTION_CANCEL, 220);
        touch(MotionEvent.ACTION_UP, 220);
        key(ACTION_DOWN, Input.A);
        launcher.pause();
        key(ACTION_UP, Input.A);
        assert cursor() == 1 && app.launches == 0 && label(bottom).equals(prompt);

        app.expectedImport = other;
        if (card) tap(220);
        else press(Input.A);
        assert app.launches == 1 && app.expectedImport == null : "fresh confirmation";
        launcher.progress(8);
        launcher.refusal("stopped", folder, true);
        assert label(top).contains("Cancelled") && label(bottom).startsWith("Play\nSearch again");
        press(Input.A);
        assert app.launches == 2 : "installed game after cancellation";
        boolean[] rescanned = {false};
        app.rescan = () -> rescanned[0] = true;
        press(Input.B);
        assert rescanned[0] : "stale ROM selection after a failed replacement";
        launcher.refusal("write", folder, false);
        assert !label(bottom).contains("Play") : "unverified game offered";
    }

    private void interruptedReplacement(File folder) throws Exception {
        GameStore store = new GameStore(Files.createTempDirectory(folder.getParentFile().toPath(), "private").toFile());
        var staging = store.staging.toPath();
        Files.createDirectory(staging);
        store.stageTitle("original.cci", "USA");
        Files.writeString(staging.resolve("stamp"), "one");
        store.publish();
        var part = Files.writeString(Files.createDirectory(staging).resolve("romfs.bin.part"), "unfinished");

        // A size check on the old installation can still pass after damage.
        app.check = Launcher.Check.DAMAGED;
        launcher.open(folder, store, true, false);
        app.nextCallback();
        assert top.timer == null && label(top).contains("damaged") && !label(bottom).contains("Play")
                : "an interrupted replacement bypassed the installation check";
        assert !Files.exists(part);
        press(Input.B);
        assert !label(bottom).startsWith("Play") : "Back exposed a damaged game";

        app.check = Launcher.Check.OK;
        launcher.open(folder, store, true, false);
        app.nextCallback();
        assert top.timer == null && label(top).contains("interrupted") && label(bottom).startsWith("Play\n");
        assert !Files.exists(staging) && app.launches == 0;
        press(Input.A);
        assert app.launches == 1;
        launcher.open(folder, store, true, false);
        app.nextCallback();
        assert top.timer != null && app.checks == 2 : "ordinary starts must skip full verification";
        app.nextCallback(); // Automatic update check.

        Files.writeString(Files.createDirectory(staging).resolve("code.elf.part"), "cancelled");
        launcher.open(folder, store, false, false, "stopped");
        app.nextCallback();
        assert app.checks == 3 && !Files.exists(staging) && top.timer == null;
        assert label(top).contains("Cancelled") && label(bottom).startsWith("Play\n");
    }

    private void continueState(File folder) throws Exception {
        GameStore store = new GameStore(folder);
        File slot = new File(folder, "states/slot7");
        Files.createDirectories(slot.toPath());
        File old = new File(folder, "states/slot7.old");
        File quick = new File(folder, "states/quick.old");
        for (File dir : new File[] {slot, old, quick}) {
            Files.createDirectories(dir.toPath());
            Files.createFile(new File(dir, "guest.bin").toPath());
            Files.createFile(new File(dir, "renderer.bin").toPath());
        }
        Files.createFile(new File(old, "OOT3DSST").toPath());
        Files.createSymbolicLink(new File(folder, "states/slot8").toPath(), old.toPath());
        assert slot.setLastModified(1735732800000L);
        String date = java.time.Instant.ofEpochMilli(slot.lastModified())
                .atZone(java.time.ZoneId.systemDefault()).format(
                        java.time.format.DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm", java.util.Locale.ROOT));
        launcher.open(folder, store, true, false);
        app.nextCallback(); // scan
        assert label(bottom).equals("Play\nContinue\tSlot 7   /   " + date + "\nOptions\nExit") && cursor() == 0;
        assert launcher.panelPicture(false) == null && launcher.panelPicture(true) == null;
        top.timer.run();
        app.nextCallback(); // late update response must not start Continue
        assert app.launches == 1 && app.checked == null && app.resumed == null;
        launcher.open(folder, store, true, false);
        app.nextCallback(); // scan
        app.nextCallback(); // automatic update check
        app.offer = "slot7|1735732800|original";
        String path = new File(slot, "picture.ppm").getPath();
        press(Input.DOWN);
        assert path.equals(launcher.panelPicture(false)) && launcher.panelPicture(true) == null;
        assert app.checked == null && app.resumed == null : "focus must not validate or load the state";
        press(Input.DOWN);
        assert launcher.panelPicture(false) == null;
        touch(MotionEvent.ACTION_DOWN, 220);
        assert path.equals(launcher.panelPicture(false));
        touch(MotionEvent.ACTION_UP, 220);
        assert launcher.panelPicture(false) == null;
        app.nextCallback();
        assert label(top).contains("Slot 7") && label(top).contains("2025-01-");
        assert label(bottom).equals("Continue\nPlay\nBack") && app.checked.isEmpty();
        assert path.equals(launcher.panelPicture(true)) && launcher.panelPicture(false) == null;
        app.offer = "";
        press(Input.A);
        app.nextCallback();
        assert app.checked.equals("slot7|1735732800|original") && app.resumed == null;
        assert label(top).contains("Cannot resume") && field("picture") == null;
        press(Input.A);
        assert app.launches == 2;
        Files.createFile(new File(quick, "OOT3DSST").toPath());
        launcher.open(folder, store, true, false);
        app.nextCallback(); // scan
        assert label(bottom).contains("Continue\tQuick   /   ") && quick.isDirectory()
                && !new File(folder, "states/quick").exists() : "read-only backup hint";
        app.nextCallback(); // automatic update check
        app.offer = "quick|1735732801|new";
        warning();
        app.nextCallback();
        assert label(top).contains("Quick");
        press(Input.B);
        assert cursor() == 1 && top.timer == null && field("picture") == null;
        assert new File(quick, "picture.ppm").getPath().equals(launcher.panelPicture(false));
        press(Input.A);
        app.nextCallback();
        press(Input.A);
        app.nextCallback();
        assert app.checked.equals(app.offer) && app.resumed.equals("quick");
    }

    private void home(File folder) throws Exception {
        launcher.open(folder, null, false, false);
        app.nextCallback();
        assert field("home") == null && launcher.waitingForRom() && top.timer == null;
        assert label(bottom).startsWith("Search again") : "new installation bypassed the guide";
        launcher.open(folder, new GameStore(folder), true, false);
        app.nextCallback();
        String controls = "Play\nOptions\nExit";
        assert label(bottom).equals(controls) && top.timer != null && cursor() == 0;
        String[] home = (String[])field("home");
        assert home[0].equals("RG DS") && home[1].equals("v0.0.1");
        Runnable start = top.timer;
        for (int bit : new int[]{Input.START, Input.X, Input.Y, Input.L, Input.R})
            press(bit);
        assert cursor() == 0 && label(bottom).equals(controls) && top.timer == start
                && app.storage == 0 && app.exits == 0 && app.launches == 0 : "legacy shortcut";
        key(ACTION_DOWN, Input.DOWN);
        assert top.timer == null && cursor() == 1 && field("home") != null : "pause on navigation";
        app.nextCallback(); // stale automatic update check
        key(ACTION_UP, Input.DOWN);
        launcher.key(new KeyEvent(ACTION_DOWN, Input.DOWN, 1, false));
        start.run(); // even a late callback must not offer an update
        assert cursor() == 1 && label(bottom).equals(controls);
        press(Input.A);
        assert field("home") == null && label(bottom).equals("Choose ROM\n\tStorage\nLanguage  English\nAutomatic start  On\n\tCheck installation\nCheck for updates\nReset graphics cache\nSaves & backups\n\tBack");
        assert rows[1] == 0 : "old layout still active before the first draw";
        SystemClock.now = 7000;
        press(Input.UP);
        assert cursor() == 8;
        press(Input.A);
        assert label(bottom).equals(controls) && top.timer == null && app.exits == 0;
        assert (long)field("pausedAt") == SystemClock.now : "paused hint started before returning";
        tap(139);
        tap(380);
        assert app.exits == 0 && app.launches == 0 && label(bottom).equals(controls);
        touch(MotionEvent.ACTION_DOWN, 220);
        touch(MotionEvent.ACTION_UP, 219);
        assert app.launches == 0 && label(bottom).equals(controls) : "moved tap selected an action";

        addRom(new File(folder, "other.3ds"), "EUR");
        tap(220);
        assert label(bottom).startsWith("Choose ROM\nGame  1/2\n");
        press(Input.DOWN);
        press(Input.A);
        assert label(bottom).startsWith("Install & Play\nGame  2/2\nChoose ROM\n") && label(top).contains("other.3ds");
        assert cursor() == 1 && label(bottom).contains("2/2");
        press(Input.A);
        assert cursor() == 1 && label(bottom).contains("1/2");
        tap(220);
        tap(220);
        assert cursor() == 1 && label(bottom).startsWith("Choose ROM\nGame  1/2\n")
                && app.pickers == 0 && app.launches == 0 : "repeated Game taps activated another row";
        press(Input.A); // Select the other ROM again.
        tap(940); // Back
        tap(140);
        assert app.launches == 1 && app.exits == 0 : "Back failed to restore the installed game";
        tap(220);
        tap(380); // Language
        assert label(bottom).contains("Sprache") && cursor() == 3;
        press(Input.UP);
        press(Input.A);
        assert app.storage == 1;
        assert label(bottom).endsWith("Spielstände & Sicherungen\n\tZurück");
        press(Input.B);
        assert label(bottom).equals("Spielen\nOptionen\nVerlassen");
        tap(300);
        assert app.exits == 1 : "home Exit did not exit";
        launcher.hide();
        assert field("home") == null && top.timer == null;
    }

    private void installation(File folder) throws Exception {
        app.prefs.edit().putString("name", "ok.cci").putString("region", "USA").apply();
        GameStore store = new GameStore(folder);
        launcher.open(folder, store, true, false);
        app.nextCallback();
        tap(220); // Options
        app.nextCallback(); // Ignore the automatic update result.
        tap(460); // Check installation
        press(Input.B);
        app.nextCallback();
        app.nextCallback();
        assert cursor() == 4 && label(bottom).contains("Check installation") : "cancelled check changed the menu";
        for (Launcher.Check result : Launcher.Check.values()) {
            app.check = result;
            tap(460);
            assert label(bottom).equals("Cancel");
            app.nextCallback();
            assert (int)field("importPercent") == 80 && field("importStep") == null
                    : "the maintenance check must keep its own dialog";
            app.nextCallback();
            if (result == Launcher.Check.OK) {
                assert label(top).contains("Installation OK") && label(bottom).equals("Play\nBack");
            } else if (result == Launcher.Check.APP) {
                assert label(top).contains("Okarina.apk") && label(bottom).equals("Back");
            } else if (result == Launcher.Check.STORAGE) {
                assert label(top).contains("file access") && label(bottom).startsWith("Storage\nSearch again");
            } else {
                assert label(top).contains(result == Launcher.Check.MISSING ? "missing" : "damaged");
                assert label(top).contains(".3ds   USA") && label(bottom).equals("Choose ROM\nBack");
                press(Input.A);
                assert app.repairPicks > 0 && app.pickers == 0;
                launcher.repairPreview(new RomSource(new File(folder, "wrong.cci")), "JPN");
                assert label(top).contains("Wrong region") && label(bottom).equals("Choose ROM\nBack");
            }
            press(Input.B);
            assert cursor() == 4 : "Back lost Check installation";
        }
        tap(620);
        assert label(top).contains("may take longer") && label(bottom).equals("Cancel\n\t\tReset graphics cache");
        press(Input.A);
        assert !app.cleared && cursor() == 6;
        tap(620);
        warning();
        assert app.cleared && label(top).contains("cache cleared");
        press(Input.B);

        tap(700); // Saves & backups
        app.nextCallback();
        assert label(top).contains("In-game saves   1\nSave states   2");
        press(Input.A);
        app.nextCallback();
        press(Input.A);
        app.nextCallback();
        assert label(bottom).equals("Cancel\n\t\tReplace") && cursor() == 0;
        press(Input.A);
        app.nextCallback();
        assert label(bottom).startsWith("Back up") && app.launches == 0;

        // A missing executable must not make replacement look like a first install.
        launcher.open(folder, store, false, false);
        app.nextCallback();
        assert top.timer == null && label(bottom).contains("Check installation");
        launcher.documentPreview("other.3ds", "EUR", () -> { throw new AssertionError("no consent"); });
        press(Input.A);
        assert label(bottom).equals("Cancel\n\t\tReplace & Play");
        RomSource source = new RomSource(new File(folder, "ok.cci"));
        launcher.repairPreview(source, "USA");
        assert label(bottom).equals("Cancel\n\t\tRepair") && cursor() == 0 && label(top).contains("settings");
        press(Input.A);
        assert app.repairs == 0;
        launcher.repairPreview(source, "USA");
        warning();
        assert app.repairs == 1;
        launcher.checkingRepair();
        press(Input.B);
        assert app.cancellations == 1 && app.launches == 0;
        launcher.repairFailed("stopped", folder, true);
        assert label(bottom).equals("Choose ROM\nBack") && label(top).contains("Cancelled");
        int picks = app.repairPicks;
        press(Input.A);
        assert app.repairPicks == picks + 1 && app.pickers == 0 : "retry lost repair mode";
        launcher.repairFailed("write", folder, true);
        assert label(top).contains("487 MiB") && !label(bottom).contains("Play");
        launcher.repairFailed("write", folder, false);
        assert label(bottom).equals("Storage\nSearch again\nBack");
        launcher.repaired();
        assert label(bottom).equals("Play\nBack") : "repair offered to remove the ROM";
    }

    private void startPreferences(File folder) throws Exception {
        File data = new File(folder, "saves/savedata");
        assert data.mkdirs();
        File slot = new File(data, "save00.bin");
        File newer = new File(data, "save03.bin");
        File system = new File(data, "system.dat");
        for (File file : new File[] {slot, newer, system})
            java.nio.file.Files.write(file.toPath(), new byte[] {1});
        assert slot.setLastModified(1000000000000L);
        assert newer.setLastModified(1700000000000L);
        assert new File(data, "save02.bin").createNewFile(); // empty
        java.nio.file.Files.createSymbolicLink(new File(data, "save01.bin").toPath(), system.toPath());
        GameStore store = new GameStore(folder);
        launcher.open(folder, store, true, false);
        app.nextCallback();
        String[] home = (String[])field("home");
        String expected = java.time.Instant.ofEpochMilli(newer.lastModified())
                .atZone(java.time.ZoneId.systemDefault()).format(
                        java.time.format.DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm", java.util.Locale.ROOT));
        assert home[3].equals(expected) && !(boolean)field("card") : "wrong save or volume";
        Runnable start = top.timer;
        assert start != null;
        press(Input.SELECT);
        assert top.timer == null && cursor() == 0 && app.launches == 0 : "SELECT must pause in place";
        app.nextCallback();
        start.run();
        assert app.launches == 0 && field("update") == null : "late automatic work after SELECT";
        tap(220); // Options
        tap(380); // Automatic start
        assert cursor() == 3 && label(bottom).contains("Automatic start  Off");
        assert !app.prefs.getBoolean("autostart", true);
        press(Input.B);
        assert top.timer == null && cursor() == 1;
        launcher.hide();
        app.prefs.edit().putString("volume", "card-id").apply();
        File other = new File(folder, "card") {
            @Override public long getUsableSpace() { return 2500000000L; }
        };
        assert other.mkdir();
        launcher.open(other, new GameStore(other), true, true);
        app.nextCallback();
        assert top.timer == null && field("update") == null : "disabled startup still checks for updates";
        assert ((String[])field("home"))[3].isEmpty() && (boolean)field("card") : "stale save from internal storage";
        assert ((String[])field("home"))[4].equals("2.3 GiB free") : "wrong volume for available space";
        press(Input.A);
        assert app.launches == 1 : "disabled automatic start blocked Play";
        tap(220);
        tap(380);
        assert app.prefs.getBoolean("autostart", false);
        press(Input.B);
        assert top.timer == null : "returning from Options must stay paused";
        launcher.hide();
        launcher.open(other, new GameStore(other), true, true);
        app.nextCallback();
        assert top.timer != null : "automatic start should resume on the next launch";
        app.nextCallback();
    }

    private void returnFromGame(File folder) throws Exception {
        Files.createDirectories(folder.toPath());
        GameStore store = new GameStore(folder);
        launcher.open(folder, store, true, false);
        app.nextCallback();
        assert label(bottom).equals("Play\nOptions\nExit") && top.timer != null;
        press(Input.A);
        app.nextCallback(); // Ignore the update result from the first countdown.
        assert app.launches == 1;
        launcher.hide();
        Files.createDirectories(new File(folder, "states/quick").toPath());
        app.rescan = () -> {
            launcher.hide();
            launcher.open(folder, store, true, false);
        };
        launcher.scanPaused();
        app.nextCallback();
        assert label(bottom).equals("Play\nContinue\nOptions\nExit") && cursor() == 0;
        assert top.timer == null && field("update") == null : "returning from the game restarted the countdown";
        assert app.prefs.getBoolean("autostart", false) : "returning changed the saved preference";
        key(ACTION_UP, Input.A);
        assert app.launches == 1 : "the game's last key release started another run";
        press(Input.DOWN);
        assert cursor() == 1 && launcher.panelPicture(false) == null : "incomplete slot has no preview";
        tap(300); // Options with Continue available on Home.
        assert label(bottom).startsWith("Choose ROM\n") && !label(bottom).contains("Play")
                && !label(bottom).contains("Continue") : "Home actions duplicated in Options";
        press(Input.B);
        assert label(bottom).equals("Play\nContinue\nOptions\nExit") && cursor() == 2;
        tap(140); // Play
        assert app.launches == 2;
        app.scanAgain();
        app.nextCallback();
        assert top.timer != null : "a later launch must honor automatic start";
        app.nextCallback();
    }

    private void joystick(File folder) throws Exception {
        launcher.open(folder, new GameStore(folder), true, false);
        app.nextCallback();
        app.nextCallback();
        assert !launcher.motion(new MotionEvent(MotionEvent.ACTION_MOVE, 0));
        hats(0, .4f);
        assert top.timer != null && cursor() == 0;
        hats(-1, -1, 0);
        assert top.timer == null && cursor() == 2 : "batched Up must pause and wrap";
        hats(1, 1);
        hats(1);
        assert cursor() == 0 : "held hat repeated";
        hats(0, 1, 0);
        assert cursor() == 1;
        press(Input.A);
        assert label(bottom).endsWith("Saves & backups\n\tBack");
        hats(-1);
        bottom.onWindowFocusChanged(false);
        bottom.onWindowFocusChanged(true);
        hats(-1, 0);
        assert cursor() == 7;
        press(Input.B);
        assert top.timer == null && label(bottom).equals("Play\nOptions\nExit");
        press(Input.DOWN);
        press(Input.A);
        assert app.exits == 1;
    }

    private void heldDirections(File folder) throws Exception {
        launcher.open(folder, new GameStore(folder), true, false);
        app.nextCallback();
        key(ACTION_DOWN, Input.DOWN);
        assert bottom.timer == null && cursor() == 1 : "Home should move once";
        key(ACTION_UP, Input.DOWN);
        press(Input.A);
        key(ACTION_DOWN, Input.DOWN);
        assert bottom.timer != null && bottom.delay == 350 && cursor() == 1;
        launcher.key(new KeyEvent(ACTION_DOWN, Input.DOWN, 1, false));
        assert cursor() == 1 : "Android repeats must not double the launcher repeat rate";
        SystemClock.now += 350;
        bottom.timer.run();
        assert bottom.delay == 90 && cursor() == 2;
        SystemClock.now += 1200;
        bottom.timer.run();
        assert bottom.delay == 55 && cursor() == 3;
        Runnable late = bottom.timer;
        key(ACTION_UP, Input.DOWN);
        late.run();
        assert bottom.timer == null && cursor() == 3;
        press(Input.LEFT);
        assert app.prefs.getBoolean("autostart", false) && cursor() == 3;
        press(Input.RIGHT);
        assert !app.prefs.getBoolean("autostart", true);
        hats(-1, -1);
        assert cursor() == 2 && bottom.delay == 350;
        bottom.timer.run();
        hats(0);
        assert bottom.timer == null && cursor() == 1;
        hats(1);
        bottom.onWindowFocusChanged(false);
        assert bottom.timer == null;
        bottom.onWindowFocusChanged(true);
        hats(1);
        launcher.pause();
        assert bottom.timer == null;
        key(ACTION_DOWN, Input.UP);
        launcher.key(new KeyEvent(ACTION_UP, Input.UP, 0, true));
        assert bottom.timer == null;
        key(ACTION_DOWN, Input.DOWN);
        tap(620); // Reset graphics cache
        assert bottom.timer == null && cursor() == 0;
        late.run();
        key(ACTION_UP, Input.DOWN);
        press(Input.A);
        assert !app.cleared && cursor() == 6 : "a held direction crossed the confirmation";
        press(Input.B);
        addRom(new File(folder, "second.3ds"), "EUR");
        addRom(new File(folder, "third.3ds"), "JPN");
        tap(220); // Options
        tap(220); // Game
        assert cursor() == 1 && label(bottom).contains("Game  2/3");
        press(Input.LEFT);
        assert cursor() == 1 && label(bottom).contains("Game  1/3");
        assert launcher.motion(new MotionEvent(new float[]{-1, -1, 0}, new float[3]));
        assert cursor() == 1 && label(bottom).contains("Game  3/3");
        press(Input.RIGHT);
        assert cursor() == 1 && label(bottom).contains("Game  1/3");
    }

    private void localizedHome(File root) throws Exception {
        File folder = new File(root, "localized") {
            @Override public long getUsableSpace() { return 768L * 1024 * 1024; }
        };
        File save = new File(folder, "saves/savedata/save00.bin"), quick = new File(folder, "states/quick");
        assert save.getParentFile().mkdirs() && quick.mkdirs();
        Files.writeString(save.toPath(), "save");
        Files.createFile(new File(quick, "guest.bin").toPath());
        Files.createFile(new File(quick, "renderer.bin").toPath());
        long seconds = java.time.ZonedDateTime.of(2025, 3, 4, 13, 1, 0, 0, java.time.ZoneId.systemDefault())
                .toEpochSecond();
        assert save.setLastModified(seconds * 1000) && quick.setLastModified(seconds * 1000);
        app.offer = "quick|" + seconds + "|original";
        launcher.open(folder, new GameStore(folder), true, false);
        app.nextCallback();
        String[] languages = {"Language  English", "Sprache  Deutsch", "Langue  Français",
                              "Idioma  Español", "Lingua  Italiano"};
        String[] exits = {"Exit", "Verlassen", "Quitter", "Salir", "Esci"};
        for (int i = 0; i < languages.length; i++) {
            String date = (i == 0 ? "2025-03-04" : i == 1 ? "04.03.2025" : "04/03/2025") + " 13:01";
            String[] home = (String[])field("home");
            assert home[3].equals(date) && home[4].startsWith("768 MiB ");
            assert label(bottom).contains(date) && label(bottom).endsWith("\n" + exits[i]);
            tap(220); // Continue
            app.nextCallback();
            assert label(top).contains(date) && cursor() == 0;
            press(Input.B);
            assert cursor() == 1;
            tap(300); // Options
            assert label(bottom).contains(languages[i]);
            if (i == 0) {
                rows[0] = 140;
                rows[1] = 80;
                bottom.onTouchEvent(new MotionEvent(MotionEvent.ACTION_DOWN, 700, 300));
                bottom.onTouchEvent(new MotionEvent(MotionEvent.ACTION_UP, 700, 300));
                assert label(bottom).contains(languages[4]) && cursor() == 2;
                assert launcher.motion(new MotionEvent(new float[]{1, 1, 0}, new float[3]));
                assert label(bottom).contains(languages[0]) && cursor() == 2;
            }
            tap(300); // Next language
            press(Input.B);
            assert cursor() == 2 : "Back lost Options on Home";
        }
    }

    private void back(File folder) throws Exception {
        launcher.open(folder, new GameStore(folder), true, false);
        app.nextCallback();
        assert top.timer == null && field("update") == null && app.launches == 0 && cursor() == 0
                && label(bottom).equals("Play\nOptions\nExit")
                : "the default must wait for Play without checking for updates";
        press(Input.DOWN);
        press(Input.A);
        assert label(bottom).contains("Automatic start  Off");
        key(ACTION_DOWN, Input.B);
        top.onWindowFocusChanged(false);
        top.onWindowFocusChanged(true);
        key(ACTION_UP, Input.B);
        assert label(bottom).endsWith("Saves & backups\n\tBack") : "lost focus must cancel B";
        key(ACTION_DOWN, Input.A);
        press(Input.B);
        key(ACTION_UP, Input.A);
        assert app.exits == 0 && app.launches == 0 && top.timer == null;
        assert label(bottom).equals("Play\nOptions\nExit") : "B must leave options";
        press(Input.B);
        assert app.exits == 1 : "B on the home screen must exit";
    }

    private void storage(File folder) throws Exception {
        SharedFolder.Volumes volumes = new SharedFolder.Volumes(folder);
        volumes.addCard("sd", new File(folder, "SD"));
        launcher.open(folder, new GameStore(folder), true, false);
        app.nextCallback();
        app.nextCallback();
        addRom(new File(folder, "temporary.3ds"), "EUR"); // Gone after the next scan.
        tap(220); // Options
        tap(220); // Game
        tap(380); // Storage
        assert app.storage == 1;
        launcher.locations(volumes, true);
        assert label(bottom).equals("Confirm\nStorage\nRefresh\nLanguage  English\nBack");
        press(Input.DOWN);
        press(Input.A);
        assert label(top).contains("> SD card sd") && cursor() == 1;
        press(Input.A);
        assert label(top).contains("> Internal storage") && cursor() == 1;
        press(Input.DOWN);
        press(Input.A);
        assert app.storage == 2 : "Refresh must rescan storage";
        app.rescan = () -> {
            launcher.hide();
            launcher.open(folder, new GameStore(folder), true, false);
        };
        press(Input.B);
        app.nextCallback();
        assert top.timer == null && cursor() == 1 && label(bottom).endsWith("Saves & backups\n\tBack")
                : "B from storage must return to Options";
        press(Input.B);
        assert top.timer == null && label(bottom).equals("Play\nOptions\nExit");
    }

    private void updates(File folder) throws Exception {
        launcher.open(folder, new GameStore(folder), true, false);
        app.nextCallback(); // scan
        assert label(top).startsWith("OKARINA v0.0.1   /   RG DS\n") : "installed APK during countdown";
        app.nextCallback(); // automatic check
        tap(220); // Options
        assert label(bottom).endsWith("Saves & backups\n\tBack") && top.timer == null;
        assert label(top).startsWith("OKARINA v0.0.1   /   RG DS\n") : "installed APK after pause";
        press(Input.B); // Back to Options on the home screen.
        press(Input.UP); // Play
        key(ACTION_DOWN, Input.A);
        key(ACTION_UP, Input.A);
        assert app.launches == 1 : "pause tap opened the updater";

        launcher.open(folder, new GameStore(folder), true, true);
        app.nextCallback();
        app.nextCallback();
        key(ACTION_DOWN, Input.START); // not visible on the home screen
        key(ACTION_UP, Input.START);
        key(ACTION_DOWN, Input.A);
        key(ACTION_UP, Input.A);
        assert app.launches == 2 : "hidden START opened the updater";

        press(Input.DOWN);
        press(Input.A); // Options
        tap(540); // Check for updates
        assert label(bottom).equals("Back");
        key(ACTION_DOWN, Input.A); // Back during the check must not become Update now
        app.nextCallback(); // manual offer
        assert label(top).startsWith("OKARINA v0.0.1   /   RG DDS\n") && label(top).contains("v0.0.1 -> v0.0.2   (1 MiB)")
                : "the offered update must not replace the installed version";
        key(ACTION_UP, Input.A);
        assert app.launches == 2 && label(bottom).equals("Update now\nLater\nSkip version")
                : "old input crossed the offer";

        key(ACTION_DOWN, Input.A);
        tap(220); // Later
        key(ACTION_UP, Input.A);
        assert app.launches == 2 : "held Update now became Play";
        assert cursor() == 5 : "Later lost the update row";
        press(Input.B); // Leave Options.
        press(Input.UP); // Play
        key(ACTION_DOWN, Input.A);
        key(ACTION_UP, Input.A);
        assert app.launches == 3 : "fresh Play after Later";
        press(Input.DOWN);
        press(Input.A); // Options
        tap(540); // Check for updates
        app.nextCallback();
        assert label(bottom).startsWith("Update now");
        press(Input.B);
        assert label(bottom).endsWith("Saves & backups\n\tBack") && app.launches == 3
                : "B must return to Options after a manual update check";
        launcher.open(folder, new GameStore(folder), true, true);
        app.nextCallback();
        app.nextCallback();
        top.timer.run();
        press(Input.B);
        assert label(bottom).equals("Play\nOptions\nExit") && app.launches == 3 && top.timer == null
                : "B must pause an automatic update offer without launching";
        launcher.open(folder, new GameStore(folder), true, true);
        app.nextCallback();
        app.nextCallback();
        top.timer.run();
        assert field("home") == null && label(top).contains("v0.0.1 -> v0.0.2");
        press(Input.DOWN);
        press(Input.A);
        assert app.launches == 4 : "Later did not continue automatic start";
        launcher.graphics(true, 0, 0, 0);
        assert java.util.Arrays.equals((String[])field("home"), new String[]{"RG DDS", "v0.0.1", "", ""}) : "installed APK during graphics preparation";
    }

    private static void menuLanguage() {
        String[] devices = {"en", "de", "fr", "es", "it", "ja"};
        for (int i = 0; i < devices.length; ++i) {
            java.util.Locale.setDefault(java.util.Locale.forLanguageTag(devices[i]));
            int expected = i == 5 ? 0 : i;
            assert Launcher.menuLanguage(null) == expected : "device language without a launcher";
            assert Launcher.menuLanguage(new Launcher(new Main())) == expected : "first launcher start";
        }
        java.util.Locale.setDefault(java.util.Locale.GERMAN);
        Main app = new Main();
        app.prefs.edit().putInt("language", 3).apply();
        assert Launcher.menuLanguage(new Launcher(app)) == 3 : "launcher choice must override the device";
        app.prefs.edit().putInt("language", 5).apply();
        assert Launcher.menuLanguage(new Launcher(app)) == 0 : "unknown launcher language";
    }

    public static void main(String[] args) throws Exception {
        menuLanguage();
        java.util.Locale.setDefault(java.util.Locale.ENGLISH);
        new LauncherTest().run(File.createTempFile("source\n" + "W".repeat(180), ".cci", new File(args[0])));
        withAutomaticStart().importProgress(new File(args[0], "empty"));
        new LauncherTest().firstInstall(new File(args[0], "empty"));
        new LauncherTest().documentInstall(new File(args[0], "empty"));
        new LauncherTest().documentReplacement(new File(args[0], "empty"));
        new LauncherTest().recreatedPicker(new File(args[0], "empty"), false);
        withAutomaticStart().recreatedPicker(new File(args[0], "empty"), true);
        new LauncherTest().documentErrors(new File(args[0], "empty"));
        new LauncherTest().replacement(new File(args[0], "empty"), false);
        new LauncherTest().replacement(new File(args[0], "empty"), true);
        withAutomaticStart().interruptedReplacement(new File(args[0], "empty"));
        withAutomaticStart().home(new File(args[0], "empty"));
        withAutomaticStart().installation(new File(args[0], "empty"));
        withAutomaticStart().startPreferences(new File(args[0], "volume-test"));
        withAutomaticStart().returnFromGame(new File(args[0], "return-from-game"));
        withAutomaticStart().joystick(new File(args[0], "empty"));
        new LauncherTest().heldDirections(new File(args[0], "empty"));
        new LauncherTest().localizedHome(new File(args[0]));
        new LauncherTest().back(new File(args[0], "empty"));
        withAutomaticStart().storage(new File(args[0], "empty"));
        withAutomaticStart().updates(new File(args[0], "empty"));
        withAutomaticStart().continueState(new File(args[0], "resume"));
        System.out.println("PASS launcher gestures");
    }
}
