// Built without Gradle (app/build.sh). One activity on display 0 and a Presentation on
// the presentation display (display 2 on the RG DS, docs/spikes/S13-display2-surface-touch.md)
// each hold a SurfaceView; topOnPresentation() says which of them shows the 3DS top screen. Once
// both surfaces exist the native library (app/jni/app.cpp) takes them, starts the guest and
// renders its frames.
// Defaults from the APK (item 138, docs/builder.md): assets/settings.properties, when
// present, gives the defaults of the extras native, lever, audio, gyro, gyrosens, gyroinvert,
// counter and lang below (Settings.java: extra > file > the constant named here; a bad value is refused by
// name, the run does not start). With assets/game/code.elf and assets/game/romfs.bin, and no
// `image` extra, the game is the one the APK carries: code.elf is unpacked once into files/
// (game-code.elf) and the guest reads the RomFS in place from the installed APK, which must hold
// romfs.bin STORED. That run has no frame limit unless a `frames` extra gives one.
// The imported game (item 144, D51; docs/builder.md "The second way"): the template
// dev.okarina.game without assets/game/ plays from files/game/ (romfs.bin, code.elf and the
// stamp GameImport.stampFor), which the import screen on the lower panel makes from the player's
// ROM in Okarina-RGDS/ (app/jni/import.cpp). The order: extras (image, romfs) > assets/game/ >
// files/game/ > the import screen. The developer build dev.okarina.app never imports.
// Vulkan prepares the game's graphics on the render thread before guest startup.
// Both launcher and import screen read the same progress counters.
// The shell's settings (item 144 slice 4): without assets/settings.properties the defaults come
// from files/settings.properties, which SettingsScreen.java writes. With it, the screen writes the
// player's changes to files/settings-override.properties, over the builder's values (item 155).
// Intent extras (am start ... --ei <name> <value>):
//   frames   the guest's --frames (default 600; 0 or less: no limit, the default of a packaged game)
//   interval presentation interval (default 1)
//   warmup   seconds before the measurement starts (default 0)
//   measure  seconds measured, then the guest is asked to stop; 0 measures nothing (default 0)
//   wait     the boundary's wait timeout in ms (default 1000, WAIT_MS; S11's 100)
//   profile  log measured frame times by stage, slow intervals and audio (default 0)
//   audio    1: play the guest's audio through an AAudio stream, which then paces the guest
//            (app/jni/audio.cpp); 0: no sound, the guest unpaced as before (default 1)
//   audiohw  audio ring target in 4.9 ms blocks, 1-32 (RG DS Vulkan at 60 FPS: 16, otherwise 8)
//   quiet    ms the app waits for the guest's next frame before it ends the run and the guest
//            (0 never; default 5000)
//   counter  1: show the frame counter from the start (app/jni/counter.h). Measurement runs
//            (--ei measure, --ei profile, --es input) otherwise ignore the shortcut. Default 0.
//   skip     which replayed frames are not presented (app/jni/app.cpp skip_present):
//            0 newest (not while a newer one is ready), 4 only a frame whose screens
//            changed since the last present (and not while two newer ones are ready) (default SKIP)
//   place    where the render thread and the guest run for the whole run (app.cpp
//            run_nice, run_cores), bits: 0 the nice value they inherit (-10; a wake raises it
//            for 3 s) and any core; 1 nice -16, the sink's AudioTrack thread's value; 2 the render
//            thread alone on core 3, the guest on cores 0-2; 3 both (default PLACE)
//   lever    the guest's experimental levers (D39, item 118), one bit each, passed on as
//            the guest's --lever <mask> (runtime/hle/ipc.h kLever*); 0 passes nothing. A mask given
//            is the whole mask and replaces the default (D46, D47): the default is 24 = 8
//            (the top on the whole panel, item 111 (b)) + 16 (bit 4, the renderer's: the top's 2D
//            draws back to 1:1, only with bit 8); --ei lever 8 is the stretched HUD, --ei lever 0
//            the letterboxed top (default 24)
//   vulkan   1 prepares pipelines before play (default), 2 compiles during play.
//            Synthetic runs have no catalogue and always use 2.
//   native   0 for 1x, 1 for panel size, 2 for 2x. Panel size is 3x on RG DDS.
//   gyro     item 128: 1 aims by motion, the gyroscope's turn given to the game
//            (app/jni/motion.cpp); 0 off, the angles stay 0 (default 1)
//   gyrosens the turn given per turn of the device in percent, 1-1000; out of range: off for the
//            run, by name (default 100, as the device turns)
//   gyroinvert bit 0 turns yaw, bit 1 pitch the other way (default 0)
//   stop_frame item 126: the guest's --stop-at-frame: at that frame the guest stops as at
//            a request the port has not implemented ("guest: STOP forced at frame N (test)"), to
//            try the end screen and the end log in Okarina-RGDS/logs; in every build; 0 or less
//            passes nothing (default 0)
//   pica_stop_frame item 158: the renderer's test hook: the first draw at or after that
//            frame stops as one the renderer cannot draw - in a release build (the player's mode)
//            it is left out, told once and the game plays on; in the developer build the run ends
//            with "pica: STOP DRAWELEMENTS (0x22F) forced by the test hook ..."; 0 or less: none
// and (am start ... --es <name> <value>), each a plain file or directory name in the
// app's private files directory, never a path (AGENTS.md section 1, Device; app/push-game.sh puts
// the files there):
//   image    the program the guest runs, e.g. code.elf (default: the synthetic program
//            f_boundary_draw from the native-library directory)
//   romfs    the guest's --romfs, <name>:<offset>:<size>, e.g. oot3d.cci:0x2fd800:0x1c00c3f0
//            (default: none)
//   save     the guest's --save-dir (default save); a new name gives a run without save files.
//            A packaged game without this extra keeps its saves in shared storage instead,
//            Okarina-RGDS/saves (item 140; sharedSaves() below)
//   input    the guest's --input-script, e.g. walk.input (default: none, the buttons
//            are the player's). With a script the guest takes no input from the app.
//   fault    a start-up failure to force on the device: session (no replay
//            session) or spawn (posix_spawn fails); the run ends by name (default: none)
//   language item 145: the guest's --language, the language the game is asked for when
//            it has it (runtime/guest/title.h), e.g. de (default: settings' lang, 1-5 one
//            the builder chose, 0 the system's, Locale.getDefault().getLanguage()). The in-game
//            menu's choice (app/jni/menu.h, files/settings.txt) wins over both (app.cpp)
//   state    the run starts from the savestate states/<state> (Quick save
//            saves into states/quick; docs/savestate.md, "In the app"), with the save as it is
//            in `save` (default: none, the run starts from the beginning). A packaged game with
//            its saves in shared storage keeps its states there too, Okarina-RGDS/states
//            (item 140)
package dev.okarina.app;

import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.AssetFileDescriptor;
import android.net.Uri;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.hardware.display.DisplayManager;
import android.media.AudioManager;
import android.graphics.Color;
import android.widget.ImageView;
import android.view.Gravity;
import android.text.style.TypefaceSpan;
import android.text.style.RelativeSizeSpan;
import android.text.style.ForegroundColorSpan;
import android.text.SpannableStringBuilder;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.BatteryManager;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.PowerManager;
import android.util.Log;
import android.view.Display;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.Window;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.view.WindowManager;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Properties;
import java.util.concurrent.atomic.AtomicLong;
import java.util.zip.CRC32;

public final class Main extends Activity {
    private static final String TAG = "OOT3D";

    // On the RG DS, display 0 has the lower touch panel and the presentation
    // display has the top panel (observed on the device on 2026-11-26).
    // The RG DDS has it the other way round, and its panels tell: display 0 is 1200x720 (5:3, three
    // times the 3DS top screen), display 2 is 960x720 (4:3, three times the bottom one), read with
    // dumpsys display on 2026-12-16. So the top screen goes to the activity's display when that one
    // is the longer shape, and to the presentation otherwise (the RG DS: both 640x480).
    private static boolean topOnPresentation(Display activity, Display other) {
        final Display.Mode a = activity.getMode(), p = other.getMode();
        // A mode is the panel's own, upright on the RG DDS (720x1200): long side against short side.
        final long al = Math.max(a.getPhysicalWidth(), a.getPhysicalHeight());
        final long as = Math.min(a.getPhysicalWidth(), a.getPhysicalHeight());
        final long pl = Math.max(p.getPhysicalWidth(), p.getPhysicalHeight());
        final long ps = Math.min(p.getPhysicalWidth(), p.getPhysicalHeight());
        return al * ps <= pl * as;
    }

    // The boundary's wait timeout by default, ms (the "wait" extra). S11's 100 ms is
    // shorter than waits that are no stall: on the RG DS the first frame's wait (the guest's
    // start, 200-262 ms) and the app's slowest title frames (a shader compile: frame work up to
    // 142 ms, while the guest waits on the full frame queue) timed out in every title run
    // ("timeouts guest 0-1 app 2"), so a timeout said nothing was wrong. At 1000 ms a timeout
    // means one side gave no sign for a second. The cost: the guest notices a dead app, and the
    // app a guest that exits without a word, up to a second later (each named when it happens);
    // a quiet guest is still ended by its own limit (quiet), checked once per timeout.
    private static final int WAIT_MS = 1000;

    // The skip rule by default (the "skip" extra; app/jni/app.cpp skip_present): 4,
    // only a frame whose screens changed is presented. Measured on the RG DS title
    // (docs/architecture/07-audio.md): it keeps the sound in real time (204.43 audio frames/s, 0.06 %
    // silence) and shows 89 % of the new pictures exactly two refreshes after the one before,
    // against 83 % (rule 1) and 67 % (rule 0).
    private static final int SKIP = 4;
    // The threads' placement unless --ei place says otherwise (app.cpp Place): both
    // levers. Measured on the RG DS (docs/architecture/09-performance.md): late pictures -48 % over the sword
    // route and the village walk; either lever alone did not meet the threshold.
    private static final int PLACE = 3;

    static {
        System.loadLibrary("oot3d");
    }

    // Start() returns the run's number (0: none), and the calls below take it, so an
    // activity that a newer one has replaced acts on nothing (app/jni/app.cpp).
    private static native long start(Surface top, Surface bottom, int topDisplay,
                                     int bottomDisplay, String files, String libs,
                                     int frames, int interval, int warmup, int measure, int wait,
                                     int profile, int audio, int audioHw,
                                     String image, String romfs, String save, String input,
                                     String fault, int quiet, int skip, int counter,
                                     int place, int lever, int nativeRes, String state,
                                     int gyro, int gyroSens, int gyroInvert,
                                     String apkRomfs, String sourceDir, String sharedSave,
                                     String gameRomfs, String language, int menuLanguage,
                                     int vulkan, int stopFrame, int picaStopFrame);
    // item 144 (app/jni/import.cpp): the import into files/game/, blocking (run on a
    // thread of its own). GameImport.parse reads the result. importStop(id)
    // stops import `id` and any earlier one; the progress is the running import's bytes hashed.
    private static native String importGame(String rom, String outDir, String dataDir, long id);
    private static native String identifyDocument(int fd);
    private static native String documentVersion(int fd);
    private static native String importDocument(int fd, String outDir, String dataDir, long id);
    private static native long importDone();
    private static native long importTotal();
    private static native void importStop(long id);
    private static final AtomicLong IMPORT_IDS = new AtomicLong();
    private static native long vulkanProgress();
    // Whether the run is still going on; and the activity's end, which ends a run
    // that still goes on and releases what the run left (app/jni/app.cpp). pause()
    // when the activity leaves the screen (it returns once the render thread no longer touches
    // either surface), resume() when it is back with both.
    private static native boolean running(long run);
    private static native void pause(long run);
    private static native void resume(long run, Surface top, Surface bottom);
    private static native String stop(long run);
    // How the run ended, a line for the player; null while it goes on.
    private static native String ended(long run);
    // The destination selected in the in-game menu, once the run ends successfully.
    private static native boolean returnToLauncher(long run);
    private static native boolean playerQuit(long run);
    // Item 131: the newest line about a savestate ("saved: ...", "load refused: ..."), once;
    // null when there is no new one. Shown over the lower panel for NOTE_MS.
    private static native String note(long run);
    // The launcher and the game menu share the same battery reading.
    private static native void menuStatus(int battery, boolean charging);
    // The lower screen's Display.getRotation() (app/jni/motion_core.h, to_screen), before start():
    // the sensors' axes do not turn with the picture.
    private static native void motionRotation(int rotation);
    private static final int NOTE_MS = 3000;
    // Item 74: a system event for the game, written into the boundary's
    // app_event word (runtime/shared/boundary.h, "System events"; app/jni/input.cpp): HOME (1) or
    // SLEEP (2), boundary::kEventHome and kEventSleep.
    private static native void system(int event);
    private static final int EVENT_HOME = 1, EVENT_SLEEP = 2;

    private static String text(Intent i, String name, String otherwise) {
        final String v = i.getStringExtra(name);
        return v != null ? v : otherwise;
    }

    // item 138: the game the APK carries. The name of the unpacked code.elf in files/ (a
    // plain name, app.cpp plain_name) and its stamp.
    private static final String PACKED_IMAGE = "game-code.elf";
    private static final String PACKED_STAMP = "game-code.elf.stamp";

    private boolean hasAsset(String dir, String name) throws IOException {
        for (String f : getAssets().list(dir)) if (f.equals(name)) return true;
        return false;
    }

    // assets/settings.properties (built: a built APK, the builder's choice), else
    // files/settings.properties (the shell: the settings screen's, item 144 slice 4), else
    // null.
    private Properties settingsFile(boolean built) throws IOException {
        final Properties p = new Properties();
        if (built) {
            try (InputStream in = getAssets().open(SettingsScreen.FILE)) {
                p.load(in);
            }
            return p;
        }
        // Only the shell: the developer build's runs take their values from extras and constants.
        final File own = new File(getFilesDir(), SettingsScreen.FILE);
        if ((launcher == null && !IMPORT_PACKAGE.equals(getPackageName())) || !own.isFile()) return null;
        try (InputStream in = new FileInputStream(own)) {
            p.load(in);
        }
        return p;
    }

    // The settings of this start (Settings.forStart): the extras, and in a built APK the player's
    // overrides over the builder's file (item 155 step 5, D58). Any package that carries
    // assets/settings.properties reads its overrides, so dev.okarina.s36game (the builder's
    // development package) behaves as dev.okarina.game. A refused override file does not stop
    // the start (Settings.forStart says why not); one line here names it.
    private Settings settings(Intent i) throws IOException, Settings.Refused {
        // The standalone app ignores the old settings screen, including files left by updates.
        if (launcher != null) {
            return Settings.launcher(Launcher.displaySettings(
                    new File(runtimeFiles(), "settings.txt").getPath(), Settings.rgDds(panelSize)));
        }
        final boolean built = hasAsset("", SettingsScreen.FILE);
        final Properties file = settingsFile(built);
        final File own = new File(getFilesDir(), Settings.OVERRIDE_FILE);
        final StringBuilder refused = new StringBuilder();
        InputStream in = null;
        if (built && own.isFile()) {
            try {
                in = new FileInputStream(own);
            } catch (IOException x) {
                refused.append(Settings.OVERRIDE_FILE + ": cannot be opened: " + x.getMessage());
            }
        }
        try {
            final Settings s = Settings.forStart(extrasOf(i), built, file, in, refused);
            if (refused.length() > 0) {
                Log.e(TAG, "settings: override refused: " + refused + "; the builder's values are used, "
                           + Settings.OVERRIDE_FILE + " is kept");
            }
            return s;
        } finally {
            if (in != null) in.close();
        }
    }

    private static long[] sizeAndCrc(File f) throws IOException {
        final CRC32 crc = new CRC32();
        long size = 0;
        final byte[] buf = new byte[1 << 16];
        try (InputStream in = new FileInputStream(f)) {
            for (int n; (n = in.read(buf)) > 0; size += n) crc.update(buf, 0, n);
        }
        return new long[] {size, crc.getValue()};
    }

    private static String readStamp(File f) {
        try (InputStream in = new FileInputStream(f)) {
            final byte[] buf = new byte[256];
            final int n = in.read(buf);
            return n > 0 ? new String(buf, 0, n, StandardCharsets.UTF_8) : null;
        } catch (IOException x) {
            return null;
        }
    }

    // code.elf from the APK into files/PACKED_IMAGE, once: it is unpacked again when the package
    // was updated (a new APK) or the file on disk is not the one the stamp describes.
    private void unpackCode() throws IOException, PackageManager.NameNotFoundException {
        final File dir = getFilesDir();
        final File elf = new File(dir, PACKED_IMAGE), stamp = new File(dir, PACKED_STAMP);
        final long updated = getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime;
        if (elf.isFile()) {
            final long[] have = sizeAndCrc(elf);
            if (Settings.unpackedCurrent(readStamp(stamp), updated, have[0], have[1])) {
                Log.i(TAG, "game: " + PACKED_IMAGE + " is current (" + have[0] + " bytes)");
                return;
            }
        }
        final File tmp = new File(dir, PACKED_IMAGE + ".tmp");
        stamp.delete();
        try (InputStream in = getAssets().open("game/code.elf");
             OutputStream out = new FileOutputStream(tmp)) {
            final byte[] buf = new byte[1 << 16];
            for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
        }
        if (!tmp.renameTo(elf)) throw new IOException("cannot rename " + tmp + " to " + elf);
        final long[] now = sizeAndCrc(elf);
        try (OutputStream out = new FileOutputStream(stamp)) {
            out.write(Settings.stampFor(updated, now[0], now[1]).getBytes(StandardCharsets.UTF_8));
        }
        Log.i(TAG, "game: " + PACKED_IMAGE + " unpacked (" + now[0] + " bytes)");
    }

    // item 140 (owner 2026-12-05, option B): a packaged game's saves live in a folder of
    // the shared storage, Okarina-RGDS/saves, which an uninstall keeps: a build signed with
    // another key (a lost key) installs only after an uninstall, and finds the saves again. On
    // API 30+ the app needs "all files access" (MANAGE_EXTERNAL_STORAGE), which the player grants
    // once in the system's settings; before 30, WRITE_EXTERNAL_STORAGE (the manifest's
    // requestLegacyExternalStorage keeps the plain paths on 29). The native side checks the path's
    // shape and that the folder is a real directory (app/jni/shared_save.h).
    static final String SHARED_SAVES = SharedFolder.NAME + "/saves";
    static final String SHARED_STATES = SharedFolder.NAME + "/states";
    private static final int ASK_STORAGE = 1;
    private boolean askedStorage;  // the settings screen was opened once by this activity

    private boolean hasStorage() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return checkSelfPermission(android.Manifest.permission.WRITE_EXTERNAL_STORAGE)
               == PackageManager.PERMISSION_GRANTED;
    }

    @SuppressWarnings("deprecation")
    private void askStorage() {
        askedStorage = true;
        if (Build.VERSION.SDK_INT >= 30) {
            try {
                startActivity(new Intent(
                        android.provider.Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                        Uri.parse("package:" + getPackageName())));
            } catch (android.content.ActivityNotFoundException x) {
                startActivity(new Intent(
                        android.provider.Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            }
        } else {
            requestPermissions(new String[] {android.Manifest.permission.WRITE_EXTERNAL_STORAGE},
                               ASK_STORAGE);
        }
    }

    @Override
    public void onRequestPermissionsResult(int code, String[] names, int[] results) {
        if (code == ASK_STORAGE) update();  // before API 30: granted or not, update() decides
    }

    private File selectedRoot;

    @SuppressWarnings("deprecation")
    private File storageRoot() {
        return selectedRoot != null ? selectedRoot : Environment.getExternalStorageDirectory();
    }

    @SuppressWarnings("deprecation")
    private SharedFolder.Volumes volumes() {
        SharedFolder.Volumes result = new SharedFolder.Volumes(Environment.getExternalStorageDirectory());
        if (Build.VERSION.SDK_INT >= 30) {
            for (StorageVolume volume : getSystemService(StorageManager.class).getStorageVolumes()) {
                if (!volume.isPrimary() && volume.isRemovable()
                        && Environment.MEDIA_MOUNTED.equals(volume.getState()))
                    result.addCard(volume.getUuid(), volume.getDirectory());
            }
        }
        return result;
    }

    private File runtimeFiles() {
        return store == null ? getFilesDir() : store.files;
    }

    private GameStore selectedStore() throws IOException {
        String id = launcher.volumeId();
        if (id == null || SharedFolder.Volumes.INTERNAL.equals(id))
            return new GameStore(getFilesDir());
        // Only accept a single directory component supplied by Android.
        if (!id.matches("[A-Za-z0-9_-]+")) throw new IOException("Invalid volume ID");
        StorageManager manager = getSystemService(StorageManager.class);
        for (File dir : getExternalFilesDirs(null)) {
            if (dir == null) continue;
            StorageVolume volume = manager.getStorageVolume(dir);
            if (volume == null || !id.equals(volume.getUuid()) || volume.isPrimary()
                    || !Environment.MEDIA_MOUNTED.equals(volume.getState())) continue;
            File files = new File(getFilesDir(), "card-" + id);
            if (!files.isDirectory() && !files.mkdirs()) throw new IOException("Cannot create " + files);
            return new GameStore(files, dir);
        }
        throw new IOException("SD card app storage unavailable: " + id);
    }

    void chooseStorage() {
        chosen = false;
        importing = true;
        launcher.locations(volumes(), Settings.rgDds(panelSize));
    }

    // Migrate the old folder only on the selected volume, before creating anything.
    private boolean settleFolder() {
        final File root = storageRoot();
        final SharedFolder.Outcome o = SharedFolder.settle(root);
        Log.i(TAG, "folder: " + o + " (" + new File(root, SharedFolder.NAME) + ")");
        final String why = SharedFolder.refusal(o, root, de);
        if (why == null) return true;
        answeredStorage();  // the storage line's tap goes; the refusal takes its place
        refuse(why);
        return false;
    }

    private static native String nextScreenshot();

    private void scanScreenshot(String path) {
        try {
            android.media.MediaScannerConnection.scanFile(getApplicationContext(),
                    new String[]{path}, new String[]{"image/png"}, null);
        } catch (RuntimeException e) {
            Log.w(TAG, "Cannot scan " + path, e);
        }
    }

    private void scanScreenshots() {
        String path;
        while ((path = nextScreenshot()) != null) scanScreenshot(path);
    }

    private void exportScreenshots() {
        final File files = runtimeFiles();
        final File folder = new File(storageRoot(), SharedFolder.NAME);
        if (!new File(files, "screenshots").isDirectory()) return;
        new Thread(() -> {
            try {
                Screenshots.export(files, folder, this::scanScreenshot);
            } catch (IOException | SecurityException e) {
                Log.w(TAG, "Cannot copy screenshots to " + folder, e);
            }
        }, "Screenshot export").start();
    }

    private File sharedSaves() {
        return new File(storageRoot(), SHARED_SAVES);
    }

    // Item 140: the savestates beside the saves (app.cpp shared_states_path makes the same path).
    private File sharedStates() {
        return new File(storageRoot(), SHARED_STATES);
    }

    // What a packaged game kept in its private storage before item 140 moves over once: `from`
    // (files/save/savedata, files/states) is copied to `to` in the shared folder (`to`.tmp first,
    // each file synced, renamed in place when whole), then `keep` (files/save, files/states) is
    // renamed to <name>-moved and kept, never deleted. When `to` already holds something, nothing
    // is copied and the private files stay where they are (logged).
    private void moveOnce(File from, File to, File keep) throws IOException {
        if (!from.isDirectory()) return;
        final String[] in = from.list();
        if (in == null || in.length == 0) return;
        final String[] there = to.list();
        if (there != null && there.length > 0) {
            Log.i(TAG, "saves: " + keep + " is kept; " + to + " already holds files, they are used");
            return;
        }
        if (to.isDirectory() && !to.delete()) throw new IOException("cannot replace empty " + to);
        final File tmp = new File(to.getPath() + ".tmp");
        deleteTree(tmp);
        final long[] n = copyTree(from, tmp);
        if (!tmp.renameTo(to)) throw new IOException("cannot rename " + tmp + " to " + to);
        final File moved = new File(keep.getPath() + "-moved");
        if (!moved.exists() && keep.renameTo(moved)) {
            Log.i(TAG, "saves: moved " + n[0] + " files (" + n[1] + " bytes) from " + from + " to "
                       + to + "; the old ones kept as " + moved);
        } else {
            Log.i(TAG, "saves: copied " + n[0] + " files (" + n[1] + " bytes) from " + from + " to "
                       + to + "; " + keep + " stays (" + moved.getName()
                       + " exists or the rename failed)");
        }
    }

    // {files, bytes}; each file synced before the copy counts as whole.
    private static long[] copyTree(File from, File to) throws IOException {
        if (!to.mkdirs() && !to.isDirectory()) throw new IOException("cannot make " + to);
        final long[] n = {0, 0};
        final File[] list = from.listFiles();
        if (list == null) throw new IOException("cannot list " + from);
        for (File f : list) {
            final File t = new File(to, f.getName());
            if (f.isDirectory()) {
                final long[] m = copyTree(f, t);
                n[0] += m[0];
                n[1] += m[1];
                continue;
            }
            try (FileInputStream in = new FileInputStream(f);
                 FileOutputStream out = new FileOutputStream(t)) {
                final byte[] buf = new byte[1 << 16];
                for (int k; (k = in.read(buf)) > 0; ) {
                    out.write(buf, 0, k);
                    n[1] += k;
                }
                out.getFD().sync();
            }
            ++n[0];
        }
        return n;
    }

    private static void deleteTree(File f) {
        final File[] list = f.listFiles();
        if (list != null) for (File c : list) deleteTree(c);
        f.delete();
    }

    // "<sourceDir>:<offset>:<size>" for romfs.bin in the installed APK. openFd works only for an
    // asset stored uncompressed (docs/builder.md: the builder stores it, 4-byte aligned).
    private String packedRomfs() throws IOException {
        try (AssetFileDescriptor fd = getAssets().openFd("game/romfs.bin")) {
            return getApplicationInfo().sourceDir + ":" + fd.getStartOffset() + ":"
                   + fd.getDeclaredLength();
        } catch (FileNotFoundException x) {
            throw new IOException("game/romfs.bin is compressed in the APK; it must be STORED", x);
        }
    }

    // The standalone launcher and the game template import files. The developer build uses extras.
    private Launcher launcher;
    private GameStore store;
    private boolean chosen;
    static final String IMPORT_PACKAGE = "dev.okarina.game";
    private static final String GAME_DIR = "game", GAME_STAMP = "stamp";

    private File gameDir() {
        return new File(runtimeFiles(), GAME_DIR);
    }

    // "<files>/game/romfs.bin:0:<size>" when files/game/ holds a whole import (its stamp matches
    // the files as they are), else null (app.cpp game_romfs_ok checks the same shape).
    private String importedRomfs() throws IOException {
        final File dir = gameDir(), romfs = new File(dir, "romfs.bin"), elf = new File(dir, "code.elf");
        if (!romfs.isFile() || !elf.isFile()) return null;
        final long[] e = sizeAndCrc(elf);
        final long size = GameImport.romfsIfCurrent(readStamp(new File(dir, GAME_STAMP)),
                                                    romfs.length(), e[0], e[1]);
        if (size <= 0) {
            Log.i(TAG, "import: files/game/ does not match its stamp; the import screen shows");
            return null;
        }
        Log.i(TAG, "import: files/game/ is current (romfs.bin " + size + " bytes)");
        return romfs.getPath() + ":0:" + size;
    }

    // The stamp after import_romfs has synced and renamed both files: through stamp.tmp, synced,
    // renamed; only then does the import count.
    private void writeStamp(File dir, String expectedSize) throws IOException {
        long size = new File(dir, "romfs.bin").length();
        if (size <= 0 || !Long.toString(size).equals(expectedSize))
            throw new IOException("Imported RomFS missing or incomplete");
        final File elf = new File(dir, "code.elf");
        final long[] e = sizeAndCrc(elf);
        final String text = GameImport.stampFor(size, e[0], e[1]);
        final File tmp = new File(dir, GAME_STAMP + ".tmp");
        try (FileOutputStream out = new FileOutputStream(tmp)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
            out.getFD().sync();
        }
        if (!tmp.renameTo(new File(dir, GAME_STAMP))) throw new IOException("cannot rename " + tmp);
    }

    // Item 140's shared saves for a packaged or imported game: the folder made, the private
    // saves and states moved over once; its path for the native side.
    private String sharedSaveDir() throws IOException {
        final File shared = sharedSaves();
        if (!shared.mkdirs() && !shared.isDirectory()) {
            throw new IOException("the save folder " + shared + " cannot be made");
        }
        final File files = getFilesDir(), save = new File(files, "save");
        moveOnce(new File(save, "savedata"), new File(shared, "savedata"), save);
        final File states = new File(files, "states");
        moveOnce(states, sharedStates(), states);
        return shared.getPath();
    }

    private static Map<String, Object> extrasOf(Intent i) {
        final Map<String, Object> m = new HashMap<>();
        final Bundle b = i.getExtras();
        if (b != null) for (String k : b.keySet()) m.put(k, b.get(k));
        return m;
    }

    private final Surface[] surface = new Surface[2];  // [0] the 3DS top screen, [1] the bottom
    private final int[] displayId = new int[2];
    private Presentation presentation;
    private boolean started;
    private boolean refused;   // item 138: a start-up refusal was shown; the run never starts
    private long run;          // the native run this activity started (0: none)
    private boolean resumed;   // between onResume and onPause
    private boolean shown;     // the run has the two surfaces (not paused)
    // The owner took a renderer's stop, whose screens stay frozen, for a hang. Once a
    // second the activity asks whether the run has ended; when it has, the line ended() gives is
    // shown over the lower panel (and logged), and the screens keep their last frame below it.
    private TextView endText;
    private TextView noteText;  // item 131: a savestate's line, for NOTE_MS
    private final Runnable hideNote = () -> noteText.setVisibility(View.GONE);
    private final Handler poll = new Handler(Looper.getMainLooper());
    private final Runnable batteryStatus = new Runnable() {
        @Override public void run() {
            if (!resumed) return;
            final BatteryManager bm = getSystemService(BatteryManager.class);
            final int p = bm == null ? -1 : bm.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY);
            menuStatus(p, bm != null && bm.isCharging());
            poll.postDelayed(this, 5000);
        }
    };

    private void reopenLauncher() {
        final String warning = stop(run);
        scanScreenshots();
        run = 0;
        started = shown = chosen = false;
        // The launcher receives key releases from now on. Clear the game's
        // held input before the player can start another run in this activity.
        Input.focusLost();
        Input.cancelTouch();
        poll.removeCallbacks(hideNote);
        noteText.setVisibility(View.GONE);
        if (warning != null) {
            refuse(warning);
            return;
        }
        endText.setVisibility(View.GONE);
        shownEnd = null;
        launcher.scanPaused();
    }

    private final Runnable check = new Runnable() {
        @Override public void run() {
            if (!started) return;
            scanScreenshots();
            final String why = running(run) ? null : ended(run);
            if (vulkan == Shaders.PREPARE) showVulkanProgress(why == null);
            if (why != null && launcher != null && returnToLauncher(run)) {
                reopenLauncher();
                return;
            }
            if (why != null && playerQuit(run)) {
                Log.i(TAG, "the player quit the game: the app closes");
                finishAndRemoveTask();
                return;
            }
            final String n = note(run);
            if (n != null) {
                noteText.setText(n);
                noteText.setVisibility(View.VISIBLE);
                poll.removeCallbacks(hideNote);
                poll.postDelayed(hideNote, NOTE_MS);
            }
            // After its end the run may start again from Quick (menu key, app.cpp
            // wait_for_load()): the end line goes, and the polling never stops.
            if (why == null) {
                if (shownEnd != null) {
                    Log.i(TAG, "shown: the end line is gone, a run from the state goes on");
                    endText.setVisibility(View.GONE);
                    shownEnd = null;
                }
            } else if (!why.equals(shownEnd)) {
                Log.i(TAG, "shown: " + why);
                endText.setText(why);
                endText.setVisibility(View.VISIBLE);
                shownEnd = why;
            }
            poll.postDelayed(this, 250);
        }
    };
    private String shownEnd;  // the end line shown (null: none)

    private final class Holder implements SurfaceHolder.Callback {
        private final int screen;
        private int pixelFormat;
        private boolean created;

        Holder(int screen) {
            this.screen = screen;
        }

        @Override public void surfaceCreated(SurfaceHolder h) { created = true; }

        @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int hh) {
            Log.i(TAG, "surface " + screen + " " + w + "x" + hh);
            // Android can reuse the Java Surface for a new native window. Detach
            // both swapchains before handing the updated pair back to the renderer.
            final Surface next = h.getSurface();
            if (shown && (created || next != surface[screen] || pixelFormat != format
                    || panelSize[screen][0] != w || panelSize[screen][1] != hh)) {
                pause(run);
                shown = false;
            }
            created = false;
            pixelFormat = format;
            surface[screen] = next;
            panelSize[screen][0] = w;
            panelSize[screen][1] = hh;
            // The game draws 30 pictures a second. Android 16 on the RG DDS takes that for a reason
            // to compose at 30 Hz too: after some 14 s of the title the compositor's interval went
            // from 16.7 to 33.3 ms, and the app, which places each picture two intervals after the
            // last (app.cpp picture_refresh), showed 15 a second (2026-12-16). So both windows ask
            // for 60 Hz, what every panel here has.
            // The RG DS (Android 14, the one rate) is the same with and without it: the boss replay
            // three times each on 2026-12-16, 30.1 pictures a second and 98.9-99.4 % on time both.
            if (Build.VERSION.SDK_INT >= 30)
                surface[screen].setFrameRate(60f, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
            update();
        }

        // SurfaceHolder.Callback: "If you have a rendering thread that directly accesses the
        // surface, you must ensure that thread is no longer touching the Surface before returning
        // from this function" (docs/reference/SurfaceHolder.Callback - Android Developers.txt):
        // update() pauses the run, and the native pause() returns only then.
        @Override public void surfaceDestroyed(SurfaceHolder h) {
            Log.i(TAG, "surface " + screen + " destroyed");
            surface[screen] = null;
            update();
        }
    }

    // HOME on the RG DS destroys only the activity surface. Resume once
    // both screens are ready, including after a resize in the foreground.
    private void update() {
        final boolean want = resumed && surface[0] != null && surface[1] != null;
        if (!started) {
            if (want && !refused && !importing) startRun();
            return;
        }
        if (want == shown) return;
        shown = want;
        if (want) resume(run, surface[0], surface[1]);
        else pause(run);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (launcher != null && requestCode == Launcher.INSTALL_ACCESS) launcher.installAccessResult();
        if (launcher != null && (requestCode == CHOOSE_ROM || requestCode == REPAIR_ROM)) {
            boolean repair = requestCode == REPAIR_ROM;
            Uri uri = resultCode == RESULT_OK && data != null ? data.getData() : null;
            if (store == null) {
                // Android recreated the activity while DocumentsUI was open.
                // Recover the selected volume before offering to replace anything.
                launcher.afterDocumentScan(() -> documentResult(uri, repair));
            } else documentResult(uri, repair);
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        resumed = true;
        batteryStatus.run();
        // The player may have copied the ROM in a file manager. Leave an
        // existing selection, an import in progress or its refusal alone.
        if (launcher != null && launcher.waitingForRom()) {
            scanAgain();
            return;
        }
        update();
    }

    // Item 74: leaving the app is also told to the game, as the 3DS tells an
    // application: the screen going off (the power key, the shell closed) as SLEEP, everything
    // else (HOME, the recents list, another app on top) as HOME; the guest queues it with APT at
    // its next frame (runtime/hle/ipc_hid.cpp) and the game pauses and resumes itself as it does
    // on a 3DS. PowerManager.isInteractive(): "When this method returns false, the device is
    // dozing or asleep ... The main screen is usually turned off while in this state"
    // (docs/reference/PowerManager - Android Developers.txt); the activity lifecycle page names
    // "the device screen turning off" among what pauses an activity (docs/reference/The activity
    // lifecycle - Android Developers.txt). ASSUMPTION: when the power key turns the screen off,
    // isInteractive() is already false in onPause; flips if the RG DS logs "event HOME" for a
    // screen-off (the log line below names which was sent). An activity that is finishing (BACK)
    // ends the run instead, and sends nothing; so does recreate() or a configuration change
    // (item 99): isChangingConfigurations() is true for an activity being torn down to
    // be recreated (docs/reference/Activity.isChangingConfigurations - Android Developers.txt),
    // and the run ends with it. ASSUMPTION: it is already true in onPause of a recreate() on the
    // RG DS; flips if logcat shows "pause: event HOME" at a recreate.
    @Override
    protected void onPause() {
        if (started && !isFinishing() && !isChangingConfigurations()) {
            final PowerManager pm = (PowerManager) getSystemService(Context.POWER_SERVICE);
            final boolean asleep = pm != null && !pm.isInteractive();
            Log.i(TAG, "pause: event " + (asleep ? "SLEEP" : "HOME") + " for the game");
            system(asleep ? EVENT_SLEEP : EVENT_HOME);
        }
        if (launcher != null) launcher.pause();
        resumed = false;
        poll.removeCallbacks(batteryStatus);
        update();
        super.onPause();
    }

    // Item 140: the line while the run waits for the storage access, and the settings screen
    // opened once by itself; a tap on the line opens it again.
    private void waitForStorage(boolean rom) {
        Log.i(TAG, "saves: waiting for all files access (" + SHARED_SAVES + ")");
        if (launcher != null) {
            launcher.storage(Settings.rgDds(panelSize), this::askStorage);
            if (!askedStorage) askStorage();
            return;
        }
        endText.setText(rom ? GameImport.text("storage", de)
                : "Your saves go to the folder " + SHARED_SAVES + ", which stays when the "
                  + "app is removed. Allow \"All files access\" for this app, then come "
                  + "back. Tap here to open the setting.");
        endText.setVisibility(View.VISIBLE);
        endText.setOnClickListener(v -> askStorage());
        if (!askedStorage) askStorage();
    }

    // A start-up refusal named on the lower panel and in logcat; nothing is started.
    private void refuse(String why) {
        Log.e(TAG, "FAIL start-up: " + why);
        refused = true;
        endText.setText(why);
        endText.setVisibility(View.VISIBLE);
    }

    private void answeredStorage() {
        if (endText.getVisibility() == View.VISIBLE && shownEnd == null) {
            endText.setVisibility(View.GONE);  // the storage line, now answered
            endText.setOnClickListener(null);
            endText.setClickable(false);
        }
    }

    // --- item 144: the import screen on the lower panel (touch and gamepad) ------------
    // In the device screens' look (Look.java, Ui.java; docs/builder.md "The look on the device"):
    // the stone, a header, one card with the title, what the state shows and its buttons below.
    private LinearLayout importView;   // over the lower panel while no game is there
    private TextView importTitle, importBody, importCount, importPercent;
    private ImageView importDoneMark;  // the check beside the title once the game is imported
    private LinearLayout alertBox;     // a refusal's two lines
    private TextView alertOne, alertTwo, alertRom;
    private LinearLayout folderChip;   // where the ROM goes (no ROM found)
    private LinearLayout romList;      // the ROMs to pick from (several found)
    private LinearLayout progressBox;  // percent, MB and the bar while importing
    private ProgressBar importBar;
    private ScrollView importScroll;
    private LinearLayout importButtons;
    private boolean importing;        // the screen is up: update() starts no run
    private long importId;            // the running import's id (0: none)
    // The button A presses while nothing has the focus: a launch by touch leaves the window in
    // touch mode, and the gamepad's buttons do not leave it (only the d-pad does). None while an
    // import runs, so A never cancels it by accident.
    private Button importDefault;
    private final boolean de = GameImport.german(Locale.getDefault());
    private final Runnable importPoll = new Runnable() {
        @Override public void run() {
            if (importId == 0) return;
            final long total = importTotal(), done = importDone();
            if (total > 0) {
                final int permille = (int) (done * 1000 / total);
                if (launcher != null) {
                    launcher.progress(permille / 10);
                    poll.postDelayed(this, 200);
                    return;
                }
                if (done >= total) {
                    importBar.setIndeterminate(true);
                    importPercent.setText("");
                    importCount.setText(de ? "Installiere Spiel …" : "Installing game …");
                } else {
                    importBar.setIndeterminate(false);
                    importBar.setProgress(permille);
                    importPercent.setText(permille / 10 + " %");
                    importCount.setText(GameImport.progress(done, total, de));
                }
            }
            poll.postDelayed(this, 200);
        }
    };

    private File romFolder() {
        return new File(storageRoot(), GameImport.FOLDER);
    }

    private Button importButton(CharSequence label, boolean primary, LinearLayout to,
                                View.OnClickListener click) {
        final Button b = Ui.button(this, label, primary);
        b.setOnClickListener(click);
        to.addView(b, new LinearLayout.LayoutParams(Ui.MATCH, Ui.WRAP));
        return b;
    }

    private Button importButton(CharSequence label, boolean primary, View.OnClickListener click) {
        return importButton(label, primary, importButtons, click);
    }

    // A fresh state of the screen: its title and sentence, everything else hidden.
    private void importScreen(String title, String body) {
        importing = true;
        if (importView.getBackground() == null) importView.setBackground(Ui.stone(this));
        importView.setVisibility(View.VISIBLE);
        importTitle.setText(title);
        importBody.setText(body);
        importBody.setVisibility(body.isEmpty() ? View.GONE : View.VISIBLE);
        importDoneMark.setVisibility(View.GONE);
        alertBox.setVisibility(View.GONE);
        alertRom.setVisibility(View.GONE);
        folderChip.setVisibility(View.GONE);
        romList.removeAllViews();
        romList.setVisibility(View.GONE);
        progressBox.setVisibility(View.GONE);
        importButtons.removeAllViews();
        importScroll.scrollTo(0, 0);
        importDefault = null;
    }

    // Looks for ROMs in Okarina-RGDS/: none, one (imported at once) or several (the player picks).
    private void showImport() {
        final File folder = romFolder();
        if (!folder.isDirectory() && !folder.mkdirs()) {
            Log.i(TAG, "import: " + folder + " cannot be made");
        }
        final List<String> roms = GameImport.roms(folder.list());
        Log.i(TAG, "import: " + roms.size() + " ROM(s) in " + folder);
        if (roms.size() == 1) {
            startImport(new File(folder, roms.get(0)));
            return;
        }
        importScreen(GameImport.text("title", de),
                     GameImport.text(roms.isEmpty() ? "none" : "choose", de));
        Button first = null;
        if (roms.isEmpty()) folderChip.setVisibility(View.VISIBLE);
        else romList.setVisibility(View.VISIBLE);
        for (String n : roms) {
            final File f = new File(folder, n);
            // The name in mono, its size dimmer beside it.
            final SpannableStringBuilder s = new SpannableStringBuilder(n);
            s.setSpan(new TypefaceSpan("monospace"), 0, n.length(), 0);
            final int at = s.length();
            s.append("   ").append(String.valueOf(f.length() / 1000000)).append(" MB");
            s.setSpan(new ForegroundColorSpan(Look.DIM), at, s.length(), 0);
            s.setSpan(new RelativeSizeSpan(0.85f), at, s.length(), 0);
            final Button b = importButton(s, false, romList, v -> startImport(f));
            b.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            if (first == null) first = b;
        }
        final Button again = importButton(GameImport.text("search", de), roms.isEmpty(),
                                          v -> showImport());
        importDefault = first != null ? first : again;
        importDefault.requestFocus();
    }

    boolean isResumedForLauncher() { return resumed; }

    void scanAgain() {
        importing = false;
        launcher.hide();
        update();
    }

    private static final int CHOOSE_ROM = 702, REPAIR_ROM = 703;
    private CancellationSignal romRead;

    void chooseRom() { pickRom(CHOOSE_ROM); }

    void chooseRepairRom() { pickRom(REPAIR_ROM); }

    private void pickRom(int request) {
        Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE)
                .setType("*/*")
                .putExtra(Intent.EXTRA_LOCAL_ONLY, true)
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        try {
            startActivityForResult(pick, request);
        } catch (android.content.ActivityNotFoundException | SecurityException e) {
            importFailure("picker", request == REPAIR_ROM);
        }
    }

    private void documentResult(Uri uri, boolean repair) {
        if (uri == null) {
            launcher.documentCancelled();
            return;
        }
        final CancellationSignal cancel = new CancellationSignal();
        romRead = cancel;
        launcher.readingRom(() -> {
            romRead = null;
            cancel.cancel();
            launcher.documentCancelled();
        });
        new Thread(() -> {
            RomSource selection = null;
            String failure = null;
            try {
                selection = RomSource.inspect(getContentResolver(), uri, cancel,
                        Main::documentVersion, Main::identifyDocument);
            } catch (IOException | RuntimeException e) {
                // The provider may go away, deny access or cancel a pending request.
                failure = e instanceof RomSource.Changed ? "changed" : "unreadable";
            }
            final RomSource rom = selection;
            final String id = rom == null ? failure : rom.identification;
            runOnUiThread(() -> {
                if (romRead != cancel || cancel.isCanceled() || isFinishing() || isDestroyed()) return;
                romRead = null;
                if (!sameStorage()) importFailure("write", repair);
                else if (!Launcher.supported(id)) importFailure(id, repair);
                else if (repair) launcher.repairPreview(rom, id);
                else launcher.documentPreview(rom.name, id, () -> startImport(rom));
            });
        }, "rom-headers").start();
    }

    void cancelImport() {
        if (romRead != null) romRead.cancel();
        if (importId != 0) {
            importCancelled = true;
            importStop(importId);
        }
        if (importWorker != null) importWorker.interrupt();
    }

    private static native String progressPage(String[] config, int language, boolean card,
            int resolution, int tw, int th, int bw, int bh, java.util.function.BooleanSupplier connected);

    String progress(String request, String region, int language) {
        try {
            if (!sameStorage()) return null;
            final String active = launcher.volumeId();
            final boolean card = !SharedFolder.Volumes.INTERNAL.equals(active);
            final SharedFolder.Volumes mounted = volumes();
            String other = "";
            for (String id : mounted.ids()) {
                if (card ? id.equals(SharedFolder.Volumes.INTERNAL) : !id.equals(active)) {
                    other = id;
                    break;
                }
            }
            final String id = other;
            final File source = mounted.resolve(id);
            final String folder = source == null ? "" : new File(source, SharedFolder.NAME).getPath();
            final boolean checkState = request.startsWith("states:restore:") || request.startsWith("states:copy:");
            final String romfs = checkState ? importedRomfs() : "";
            if (romfs == null) return null;
            final int resolution = Launcher.displaySettings(new File(runtimeFiles(), "settings.txt").getPath(),
                                                           Settings.rgDds(panelSize))[0];
            final String[] config = {request, romFolder().getPath(), folder,
                    region.equals("USA") ? "USA Rev 1" : region, card ? active : id,
                    getApplicationInfo().nativeLibraryDir, new File(gameDir(), "code.elf").getPath(), romfs};
            return progressPage(config, language, card, resolution, panelSize[0][0], panelSize[0][1],
                    panelSize[1][0], panelSize[1][1], () -> !Thread.currentThread().isInterrupted()
                            && sameStorage() && (!request.contains(":copy") || source == null
                            || source.equals(volumes().resolve(id))));
        } catch (IOException | SecurityException e) {
            Log.w(TAG, "Cannot access progress", e);
            return null;
        }
    }

    private String pendingState;
    private static native String findState(String[] paths, Thread worker, int resolution,
                                           int tw, int th, int bw, int bh);

    String checkState(String pin) {
        try {
            if (!sameStorage()) return "";
            String romfs = importedRomfs();
            if (romfs == null) return "";
            int resolution = Launcher.displaySettings(new File(runtimeFiles(), "settings.txt").getPath(),
                                                      Settings.rgDds(panelSize))[0];
            String[] paths = {sharedStates().getPath(), getApplicationInfo().nativeLibraryDir,
                    new File(gameDir(), "code.elf").getPath(), romfs, sharedSaves().getPath(), pin};
            String token = findState(paths, Thread.currentThread(), resolution, panelSize[0][0], panelSize[0][1],
                                     panelSize[1][0], panelSize[1][1]);
            if (token != null && sameStorage()) return token;
        } catch (IOException | SecurityException e) {
            Log.w(TAG, "Cannot check state", e);
        }
        return "";
    }

    void resumeState(String name) {
        pendingState = name;
        launchChoice(null);
    }

    void launchChoice(File rom) {
        if (rom != null) {
            startImport(rom);
        } else {
            chosen = true;
            scanAgain();
        }
    }

    private Thread importWorker;
    private boolean importCancelled;

    private boolean sameStorage() {
        return hasStorage() && storageRoot().equals(volumes().resolve(launcher.volumeId()));
    }

    // Full reads are for explicit checks and recovery after replacement.
    // A normal start checks the stamp and executable without reading the whole RomFS.
    Launcher.Check checkInstallation(String expected, java.util.function.IntConsumer progress) {
        try {
            if (!sameStorage() || !romFolder().canRead() || !romFolder().canWrite())
                return Launcher.Check.STORAGE;
            if (!Installation.app(getApplicationInfo().sourceDir, getApplicationInfo().nativeLibraryDir))
                return Launcher.Check.APP;
            File dir = gameDir();
            File data = new File(dir, "romfs.bin"), code = new File(dir, "code.elf");
            if (!data.isFile() || !code.isFile() || !new File(dir, GAME_STAMP).isFile())
                return Launcher.Check.MISSING;
            if (importedRomfs() == null)
                return sameStorage() ? Launcher.Check.DAMAGED : Launcher.Check.STORAGE;
            long total = data.length() + code.length();
            int[] percent = {-1};
            String region = Installation.game(dir, bytes -> {
                int next = (int) Math.min(100, 100 * bytes / Math.max(1, total));
                if (next != percent[0]) progress.accept(percent[0] = next);
            });
            if (!sameStorage()) return Launcher.Check.STORAGE;
            return region != null && (!Launcher.supported(expected) || region.equals(expected))
                    ? Launcher.Check.OK : Launcher.Check.DAMAGED;
        } catch (IOException | SecurityException e) {
            return Launcher.Check.STORAGE;
        }
    }

    boolean resetGraphics() {
        return sameStorage() && Installation.resetGraphics(runtimeFiles());
    }

    private void importFailure(String kind, boolean repair) {
        boolean current = false;
        try {
            if (sameStorage()) {
                store.recover();
                if (!repair && gameDir().isDirectory() && store.pendingImport()) {
                    // Use the same full check as a restart during replacement.
                    launcher.open(romFolder(), store, false, Settings.rgDds(panelSize), kind);
                    return;
                }
                store.discardStaging();
                current = importedRomfs() != null;
            }
        } catch (IOException | SecurityException e) {
            Log.w(TAG, "Cannot recover the installed game", e);
        }
        // A stamp can still match a damaged RomFS. Keep a repair retry
        // in the same region and recheck the data before offering Play.
        if (repair) launcher.repairFailed(kind, storageRoot(), sameStorage());
        else launcher.refusal(kind, storageRoot(), current);
    }

    boolean removeOriginal(GameStore.Original original) {
        // A card may disappear during confirmation or the full ROM read.
        return original.deleteIfUnchanged(() -> sameStorage() && importedRomfs() != null);
    }

    private void startImport(File rom) {
        startImport(new RomSource(rom));
    }

    private void startImport(RomSource rom) {
        startImport(rom, null);
    }

    void repair(RomSource rom, String region) {
        startImport(rom, region);
    }

    private void startImport(RomSource rom, String repairRegion) {
        importCancelled = false;
        if (launcher != null) launcher.progress(-1);
        else importScreen(GameImport.text("title", de), GameImport.importing(rom.name, de));
        if (launcher != null && !sameStorage()) {
            importFinished(rom, "write\n0\nstorage unavailable", null, repairRegion);
            return;
        }
        final File dir = launcher != null ? store.staging : gameDir();
        File importData = dir;
        new File(dir, GAME_STAMP).delete();  // the files below do not count until it is back
        if (!dir.isDirectory() && !dir.mkdirs()) {
            importFinished(rom, "write\n0\ncannot make " + dir, null, repairRegion);
            return;
        }
        // Clear an unfinished import before checking the free space.
        for (String n : new String[] {"romfs.bin", "romfs.bin.part", "code.elf", "code.elf.part"}) {
            new File(dir, n).delete();
        }
        try {
            if (store != null) importData = store.prepareData();
        } catch (IOException | SecurityException x) {
            Log.e(TAG, "Cannot stage game data", x);
            importFinished(rom, "write\n0\n" + x.getMessage(), null, repairRegion);
            return;
        }
        boolean onCard = !importData.equals(dir);
        if (!GameImport.hasRoom(onCard, dir.getUsableSpace(), onCard ? importData.getUsableSpace() : 0)) {
            importFinished(rom, "write\n0\ninsufficient installation space", null, repairRegion);
            return;
        }
        if (launcher == null) {
            progressBox.setVisibility(View.VISIBLE);
            importBar.setMax(1000);
            importBar.setIndeterminate(true);
            importPercent.setText("");
            importCount.setText(GameImport.text("headers", de));
            importButton(GameImport.text("cancel", de), false, v -> importStop(importId)).requestFocus();
        }
        final boolean standalone = launcher != null;
        final long id = IMPORT_IDS.incrementAndGet();
        importId = id;
        final CancellationSignal cancel = new CancellationSignal();
        romRead = cancel;
        final String out = dir.getPath(), data = importData.getPath();
        importWorker = new Thread(() -> {
            GameStore.Original source = standalone && repairRegion == null && rom.file != null
                    ? GameStore.Original.capture(rom.file) : null;
            String outcome;
            try {
                outcome = rom.read(getContentResolver(), cancel, (path, fd) -> {
                    runOnUiThread(() -> {
                        if (!isDestroyed() && importId == id) poll.postDelayed(importPoll, 200);
                    });
                    return path == null ? importDocument(fd, out, data, id) : importGame(path, out, data, id);
                });
            } catch (RomSource.Changed e) {
                outcome = "changed\n0\nSelected document changed";
            } catch (IOException | RuntimeException e) {
                outcome = "unreadable\n0\nCannot reopen the selected ROM";
            }
            if (repairRegion != null && "ok".equals(GameImport.parse(outcome)[0])) {
                // Check the bytes on disk before publishing. Until the rename,
                // the old game (including its SD slot) is still available.
                runOnUiThread(() -> {
                    if (isDestroyed() || isFinishing() || importId != id) return;
                    poll.removeCallbacks(importPoll);
                    launcher.checkingRepair();
                });
                if (!repairRegion.equals(Installation.game(dir, null)))
                    outcome = "verif\n0\nRebuilt game did not match the selected region";
            }
            final String result = outcome;
            runOnUiThread(() -> {
                if (!isDestroyed() && !isFinishing() && importId == id)
                    importFinished(rom, result, source, repairRegion);
            });
        }, "import");
        importWorker.start();
    }

    private void importFinished(RomSource rom, String result, GameStore.Original source,
                                String repairRegion) {
        importId = 0;
        romRead = null;
        importWorker = null;
        poll.removeCallbacks(importPoll);
        final String[] r = GameImport.parse(result);
        // Cancel can arrive after the native worker queued its successful result.
        if (launcher != null && importCancelled) {
            r[0] = "stopped";
            r[2] = "Cancelled before publication";
        } else if (launcher != null && r[0].equals("ok")
                && (repairRegion == null ? !launcher.matchesSelection(rom, r[2]) : !repairRegion.equals(r[2]))) {
            r[0] = "verif";
            r[2] = "ROM changed since selection";
        }
        if (r[0].equals("ok")) {
            try {
                if (launcher != null) {
                    if (!sameStorage()) throw new IOException("Storage unavailable");
                    store.stageTitle(rom.name, r[2]);
                }
                writeStamp(launcher == null ? gameDir() : store.staging, r[1]);
                if (launcher != null && !store.publish(source)) {
                    r[0] = "verif";
                    r[2] = "ROM changed before installation";
                }
            } catch (IOException | SecurityException x) {
                Log.e(TAG, "import: cannot publish the game: " + x.getMessage());
                r[0] = "write";
                r[2] = x.getMessage();
            }
        }
        if (!r[0].equals("ok")) {
            Log.i(TAG, "import: refused " + rom.name + ": " + r[0] + " " + r[2]);
            if (launcher != null) {
                importFailure(r[0], repairRegion != null);
                return;
            }
            final String[] words = GameImport.refusal(r[0], r[2], de);
            importScreen(GameImport.refusalTitle(r[0], de), "");
            alertBox.setVisibility(View.VISIBLE);
            alertOne.setText(words[0]);
            alertTwo.setText(words[1]);
            alertTwo.setVisibility(words[1].isEmpty() ? View.GONE : View.VISIBLE);
            alertRom.setText(rom.name);
            alertRom.setVisibility(View.VISIBLE);
            importDefault = importButton(GameImport.text("search", de), true, v -> showImport());
            importDefault.requestFocus();
            return;
        }
        Log.i(TAG, "import: done, " + rom.name);
        if (launcher != null) {
            if (repairRegion != null) launcher.repaired();
            else if (source == null) launchChoice(null);
            else launcher.afterInstall(source, false);
            return;
        }
        importScreen(GameImport.text("title", de), GameImport.done(rom.name, de));
        importDoneMark.setVisibility(View.VISIBLE);
        importDefault = importButton(GameImport.text("play", de), true, v -> {
            importing = false;
            importView.setVisibility(View.GONE);
            update();
        });
        // Item 144 slice 4: the settings before the first start (also in the app list later).
        importButton(SettingsText.get("title", de), false,
                     v -> startActivity(new Intent(this, SettingsScreen.class)));
        importDefault.requestFocus();
    }

    // The screen's views, once (onCreate). Sizes are the approved mockup's (dp; Look.java).
    private View makeImportView() {
        importView = new LinearLayout(this);
        importView.setOrientation(LinearLayout.VERTICAL);
        // The stone (about 4 MB decoded) is set in importScreen, the first time the screen shows:
        // a start with its game never decodes it.
        importView.setClickable(true);
        // Clickable makes a view focusable on API 26+ (FOCUSABLE_AUTO): the d-pad then moved the
        // focus onto the background instead of the buttons (RG DS, 2026-12-05).
        importView.setFocusable(false);
        importView.setVisibility(View.GONE);
        importView.addView(Ui.header(this, "Okarina RGDS", Look.HEADER_SP),
                           new LinearLayout.LayoutParams(Ui.MATCH, Ui.dp(this, Look.HEADER_H)));
        importView.addView(Ui.line(this, Look.HEADER_LINE),
                           new LinearLayout.LayoutParams(Ui.MATCH, Ui.dp(this, 1)));

        // The card: its text 24 dp in, the buttons' bodies too (their ring's room is the rest).
        final int ring = Ui.ringInset(this), gap = Ui.dp(this, 14);
        final LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setBackground(Ui.rect(this, Look.CARD, 0, 1, Look.ACCENT_EDGE));
        card.setPadding(Ui.dp(this, 24) - ring, Ui.dp(this, 20) - ring, Ui.dp(this, 24) - ring,
                        Ui.dp(this, 20) - ring);
        final LinearLayout.LayoutParams cardLp = new LinearLayout.LayoutParams(Ui.MATCH, 0, 1f);
        cardLp.setMargins(Ui.dp(this, 16), Ui.dp(this, 16), Ui.dp(this, 16), Ui.dp(this, 16));
        importView.addView(card, cardLp);

        final LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(ring, ring, ring, 0);
        // The ROMs' buttons reach into this padding with their ring: a view group clips its
        // children to its padding by default, which cut the ring's sides (RG DS, 2026-12-05).
        content.setClipToPadding(false);
        importScroll = new ScrollView(this);
        importScroll.setFocusable(false);
        importScroll.addView(content);
        card.addView(importScroll, new LinearLayout.LayoutParams(Ui.MATCH, 0, 1f));

        final LinearLayout titleRow = new LinearLayout(this);
        titleRow.setOrientation(LinearLayout.HORIZONTAL);
        titleRow.setGravity(Gravity.CENTER_VERTICAL);
        importDoneMark = new ImageView(this);
        importDoneMark.setImageDrawable(new Ui.Glyph(this, Ui.Glyph.CHECK));
        final LinearLayout.LayoutParams markLp = new LinearLayout.LayoutParams(Ui.WRAP, Ui.WRAP);
        markLp.rightMargin = Ui.dp(this, 12);
        titleRow.addView(importDoneMark, markLp);
        importTitle = Ui.text(this, "", Look.TITLE_SP, Look.TEXT, Ui.SANS_BOLD);
        titleRow.addView(importTitle, new LinearLayout.LayoutParams(0, Ui.WRAP, 1f));
        content.addView(titleRow);

        alertBox = new LinearLayout(this);
        alertBox.setOrientation(LinearLayout.VERTICAL);
        alertBox.setBackground(Ui.rect(this, Look.RED_FILL, 0, 1, Look.RED_BORDER));
        alertBox.setPadding(Ui.dp(this, 16), Ui.dp(this, 12), Ui.dp(this, 16), Ui.dp(this, 12));
        alertOne = Ui.text(this, "", 17, Look.RED, Ui.SANS_BOLD);
        alertTwo = Ui.text(this, "", 15, Look.BODY, Ui.SANS);
        alertTwo.setLineSpacing(0, 1.25f);
        alertBox.addView(alertOne);
        alertBox.addView(alertTwo, Ui.lp(Ui.MATCH, Ui.WRAP, Ui.dp(this, 6)));
        content.addView(alertBox, Ui.lp(Ui.MATCH, Ui.WRAP, gap));
        alertRom = Ui.text(this, "", 14, Look.DIM, Ui.MONO);
        content.addView(alertRom, Ui.lp(Ui.MATCH, Ui.WRAP, gap));

        importBody = Ui.text(this, "", Look.BODY_SP, Look.BODY, Ui.SANS);
        importBody.setLineSpacing(0, 1.3f);
        content.addView(importBody, Ui.lp(Ui.MATCH, Ui.WRAP, gap));

        folderChip = new LinearLayout(this);
        folderChip.setOrientation(LinearLayout.HORIZONTAL);
        folderChip.setGravity(Gravity.CENTER_VERTICAL);
        final GradientDrawable dashed = Ui.rect(this, Look.ACCENT_CHIP, 0, 0, 0);
        dashed.setStroke(Ui.dp(this, 1), Look.alpha(Look.ACCENT, 0.55), Ui.dp(this, 4), Ui.dp(this, 3));
        folderChip.setBackground(dashed);
        folderChip.setPadding(Ui.dp(this, 16), Ui.dp(this, 14), Ui.dp(this, 16), Ui.dp(this, 14));
        final ImageView folderIcon = new ImageView(this);
        folderIcon.setImageDrawable(new Ui.Glyph(this, Ui.Glyph.FOLDER));
        folderChip.addView(folderIcon);
        final TextView folderName = Ui.text(this, GameImport.FOLDER + "/", 17, Look.TEXT, Ui.MONO);
        final LinearLayout.LayoutParams nameLp = new LinearLayout.LayoutParams(0, Ui.WRAP, 1f);
        nameLp.leftMargin = Ui.dp(this, 12);
        folderChip.addView(folderName, nameLp);
        folderChip.addView(Ui.text(this, ".cci · .3ds", 14, Look.DIM, Ui.MONO));
        content.addView(folderChip, Ui.lp(Ui.MATCH, Ui.WRAP, gap));

        // The ROMs: buttons, their ring's room outside the text's column.
        romList = new LinearLayout(this);
        romList.setOrientation(LinearLayout.VERTICAL);
        final LinearLayout.LayoutParams romLp = Ui.lp(Ui.MATCH, Ui.WRAP, gap - ring);
        romLp.leftMargin = romLp.rightMargin = -ring;
        content.addView(romList, romLp);

        progressBox = new LinearLayout(this);
        progressBox.setOrientation(LinearLayout.VERTICAL);
        final LinearLayout numbers = new LinearLayout(this);
        numbers.setOrientation(LinearLayout.HORIZONTAL);
        numbers.setBaselineAligned(true);
        importPercent = Ui.text(this, "", Look.PERCENT_SP, Look.ACCENT_DARK, Ui.MONO);
        numbers.addView(importPercent, new LinearLayout.LayoutParams(0, Ui.WRAP, 1f));
        importCount = Ui.text(this, "", 15, Look.DIM, Ui.MONO);
        numbers.addView(importCount);
        progressBox.addView(numbers);
        importBar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        importBar.setProgressDrawable(Ui.barDrawable(this));
        importBar.setIndeterminate(false);
        if (Build.VERSION.SDK_INT >= 29) {
            importBar.setMinHeight(Ui.dp(this, 4));
            importBar.setMaxHeight(Ui.dp(this, 4));
        }
        progressBox.addView(importBar, Ui.lp(Ui.MATCH, Ui.dp(this, 4), Ui.dp(this, 10)));
        content.addView(progressBox, Ui.lp(Ui.MATCH, Ui.WRAP, Ui.dp(this, 20)));

        importButtons = new LinearLayout(this);
        importButtons.setOrientation(LinearLayout.VERTICAL);
        card.addView(importButtons, new LinearLayout.LayoutParams(Ui.MATCH, Ui.WRAP));
        return importView;
    }

    // Vulkan prepares the pipelines on the render thread before guest startup.
    // Reuse the import card and poll the native counters with the run status.
    private final int[][] panelSize = new int[2][2];
    private int vulkan;
    private boolean preparingVulkan;

    private void showVulkanProgress(boolean active) {
        long progress = active ? vulkanProgress() : -1;
        if (progress < 0) {
            if (!preparingVulkan) return;
            preparingVulkan = false;
            if (active && launcher != null) launcher.finishGraphics(() -> importing = false);
            else {
                importing = false;
                if (launcher != null) launcher.hide();
                else importView.setVisibility(View.GONE);
            }
            return;
        }
        Shaders.Progress current = new Shaders.Progress(progress);
        if (launcher != null) {
            preparingVulkan = importing = true;
            launcher.graphics(Settings.rgDds(panelSize), current.phase, current.done, current.total);
            return;
        }
        if (!preparingVulkan) {
            preparingVulkan = true;
            importScreen(Shaders.text("title", de), Shaders.text("vulkan", de));
            progressBox.setVisibility(View.VISIBLE);
            importBar.setMax(1000);
        }
        int step = current.step();
        importBar.setIndeterminate(step < 0);
        if (step >= 0) importBar.setProgress(step);
        importPercent.setText(step < 0 ? "" : step / 10 + " %");
        importCount.setText(Shaders.text(current.label(), de));
    }

    private void startRun() {
        final String state = pendingState;
        pendingState = null;
        final Intent i = getIntent();
        final Settings cfg;
        String image = text(i, "image", ""), romfs = text(i, "romfs", ""), apkRomfs = "";
        String sharedSave = "", gameRomfs = "";
        boolean packaged = false;
        try {
            if (image.isEmpty() && hasAsset("game", "code.elf") && hasAsset("game", "romfs.bin")) {
                // Item 140: the saves in shared storage need its access first. Without it the run
                // waits (it never starts with the saves elsewhere): the settings screen opens
                // once, then a tap on the line opens it again; coming back starts the run.
                if (romfs.isEmpty() && !i.hasExtra("save")) {
                    if (!hasStorage()) {
                        waitForStorage(false);
                        return;
                    }
                    if (!settleFolder()) return;
                    sharedSave = sharedSaveDir();
                    exportScreenshots();
                }
                unpackCode();
                image = PACKED_IMAGE;
                if (romfs.isEmpty()) apkRomfs = packedRomfs();
                packaged = true;
            } else if (image.isEmpty() && romfs.isEmpty()
                       && (launcher != null || IMPORT_PACKAGE.equals(getPackageName()))) {
                // Item 144: the ROM is read from Okarina-RGDS/ and the saves go there, so the
                // storage access comes first here too (item 140's wait).
                if (!hasStorage()) {
                    waitForStorage(true);
                    return;
                }
                if (launcher != null) {
                    if (launcher.visible()) launcher.hide();
                    SharedFolder.Volumes available = volumes();
                    selectedRoot = available.resolve(launcher.volumeId());
                    if (selectedRoot == null) {
                        answeredStorage();
                        chosen = false;
                        importing = true;
                        launcher.locations(available, Settings.rgDds(panelSize));
                        return;
                    }
                }
                if (!settleFolder()) return;
                if (launcher != null) {
                    try {
                        store = selectedStore();
                        store.recover();
                        if (!gameDir().exists()) store.discardStaging();
                    } catch (IOException | SecurityException x) {
                        Log.e(TAG, "Installation storage unavailable", x);
                        chosen = false;
                        importing = true;
                        launcher.storageError(Settings.rgDds(panelSize), x.getMessage());
                        return;
                    }
                }
                if (!i.hasExtra("save")) exportScreenshots();
                // A pending replacement needs more than the normal stamp
                // check. The scan worker verifies the installed files.
                gameRomfs = launcher != null && store.pendingImport() ? null : importedRomfs();
                if (launcher != null && (!chosen || gameRomfs == null)) {
                    answeredStorage();
                    importing = true;
                    chosen = false;
                    launcher.open(romFolder(), gameDir().exists() ? store : null,
                            gameRomfs != null, Settings.rgDds(panelSize));
                    return;
                }
                if (gameRomfs == null) {
                    answeredStorage();
                    showImport();
                    return;
                }
                if (!i.hasExtra("save")) sharedSave = sharedSaveDir();
                packaged = true;
            }
            cfg = settings(i);
        } catch (Settings.Refused | IOException | PackageManager.NameNotFoundException x) {
            refuse(x.getMessage());
            return;
        }
        answeredStorage();
        int choice = i.getIntExtra("vulkan", -1);
        boolean hasGame = !gameRomfs.isEmpty() || (!image.isEmpty()
                && (!apkRomfs.isEmpty() || !romfs.isEmpty()));
        try {
            vulkan = Shaders.mode(choice, hasGame);
        } catch (IllegalArgumentException x) {
            refuse(x.getMessage());
            return;
        }
        if (choice == 0) Log.i(TAG, "legacy vulkan=0, using Vulkan mode " + vulkan);
        // A player's run has no frame limit (frames 0, app.cpp play()); an extra still gives one.
        final int frames = i.hasExtra("frames") ? i.getIntExtra("frames", 600)
                                                : (packaged ? 0 : 600);
        Log.i(TAG, cfg.describe() + "; romfs " + (!apkRomfs.isEmpty() ? "apk" : !gameRomfs.isEmpty()
                ? "imported" : !romfs.isEmpty() ? "files" : "none") + "; image "
                + (!gameRomfs.isEmpty() ? "imported" : packaged ? "apk" : image.isEmpty()
                ? "synthetic" : "files") + "; frames " + (frames > 0 ? frames : "no limit"));
        started = true;
        shown = true;
        if (launcher != null && vulkan == Shaders.PREPARE) {
            // Cover the transition to the first native progress report, even
            // when the cache loads before the first poll.
            preparingVulkan = importing = true;
            launcher.graphics(Settings.rgDds(panelSize), 0, 0, 0);
        }
        final Display lower = getSystemService(DisplayManager.class).getDisplay(displayId[1]);
        motionRotation(lower != null ? lower.getRotation() : 0);
        run = start(surface[0], surface[1], displayId[0], displayId[1], runtimeFiles().getPath(),
              getApplicationInfo().nativeLibraryDir, frames,
              i.getIntExtra("interval", 1), i.getIntExtra("warmup", 0),
              i.getIntExtra("measure", 0), i.getIntExtra("wait", WAIT_MS),
              i.getIntExtra("profile", 0),
              cfg.get("audio"), i.getIntExtra("audiohw", -1),
              image,
              romfs, text(i, "save", "save"), text(i, "input", ""),
              text(i, "fault", ""), i.getIntExtra("quiet", 5000), i.getIntExtra("skip", SKIP),
              cfg.get("counter"), i.getIntExtra("place", PLACE),
              cfg.forStart("lever"), cfg.forStart("native"), state == null ? text(i, "state", "") : state,
              cfg.get("gyro"), cfg.get("gyrosens"), cfg.get("gyroinvert"), apkRomfs,
              getApplicationInfo().sourceDir, sharedSave, gameRomfs,
              text(i, "language", Settings.languageCode(cfg.get("lang"),
                                                        Locale.getDefault().getLanguage())),
              Launcher.menuLanguage(launcher), vulkan,
              i.getIntExtra("stop_frame", 0), i.getIntExtra("pica_stop_frame", 0));
        poll.postDelayed(check, launcher != null && vulkan == Shaders.PREPARE ? 100 : 1000);
    }

    @SuppressWarnings("deprecation")
    private static void fullscreen(Window w) {
        w.addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN
                   | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    @Override
    @SuppressWarnings("deprecation")
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        fullscreen(getWindow());
        final DisplayManager dm = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        final Display[] ds = dm.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION);
        final boolean topOnPresentation = ds.length == 0
                || topOnPresentation(getWindowManager().getDefaultDisplay(), ds[0]);
        final int onActivity = topOnPresentation ? 1 : 0, onPresentation = 1 - onActivity;
        SurfaceView own = new SurfaceView(this);
        own.getHolder().addCallback(new Holder(onActivity));
        // The line of how the run ended, over the picture, hidden until then.
        endText = new TextView(this);
        endText.setTextColor(Color.WHITE);
        endText.setBackgroundColor(0xC0000000);
        endText.setTextSize(16);
        endText.setPadding(16, 16, 16, 16);
        endText.setVisibility(View.GONE);
        noteText = new TextView(this);
        noteText.setTextColor(Color.WHITE);
        noteText.setBackgroundColor(0xC0000000);
        noteText.setTextSize(16);
        noteText.setPadding(16, 16, 16, 16);
        noteText.setVisibility(View.GONE);
        FrameLayout layout = new FrameLayout(this);
        layout.addView(own);
        layout.addView(noteText, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.WRAP_CONTENT, android.view.Gravity.TOP));
        layout.addView(endText, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.WRAP_CONTENT, android.view.Gravity.BOTTOM));
        if (getPackageName().equals("dev.okarina.launcher")) {
            launcher = new Launcher(this);
            layout.addView(launcher.panel(this, onActivity));
        } else {
            layout.addView(makeImportView(), new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        }
        setContentView(layout);
        if (onActivity == 1) own.setOnTouchListener(Input.TOUCH);  // the bottom screen's touches
        if (Build.VERSION.SDK_INT >= 33) {
            final OnBackInvokedCallback cb = this::back;
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    OnBackInvokedDispatcher.PRIORITY_DEFAULT, cb);
        }
        displayId[onActivity] = getWindowManager().getDefaultDisplay().getDisplayId();  // API 26
        if (ds.length == 0) {
            Log.i(TAG, "FAIL no presentation display: one screen has nowhere to go");
            return;
        }
        // The RG DS's system moves the key focus to the other display at every press of the key
        // with Anbernic's mark (system_server's "KEYCODE_F10: switchFocusedScreen" in logcat,
        // 2026-12-14), also when the app consumes the key. So the presentation takes the focus
        // too and hands its keys and joystick events to the activity: the buttons arrive
        // whichever display has the focus.
        presentation = new Presentation(this, ds[0]) {
            @Override
            public boolean dispatchKeyEvent(KeyEvent key) {
                return Main.this.dispatchKeyEvent(key);
            }

            @Override
            public boolean dispatchGenericMotionEvent(MotionEvent motion) {
                return Main.this.dispatchGenericMotionEvent(motion);
            }
        };
        SurfaceView other = new SurfaceView(presentation.getContext());
        other.getHolder().addCallback(new Holder(onPresentation));
        if (onPresentation == 1) other.setOnTouchListener(Input.TOUCH);
        if (launcher == null) {
            presentation.setContentView(other);
        } else {
            FrameLayout second = new FrameLayout(presentation.getContext());
            second.addView(other);
            second.addView(launcher.panel(presentation.getContext(), onPresentation));
            presentation.setContentView(second);
        }
        presentation.show();
        displayId[onPresentation] = ds[0].getDisplayId();
        Log.i(TAG, "presentation on display " + ds[0].getDisplayId() + "; top screen on display "
                   + displayId[0] + ", bottom screen on display " + displayId[1]);
    }

    // On 2026-11-29, the RG DS's one Back/Home key ended the run (Android took it
    // as BACK and finished the activity, so the game could not be resumed). Decision: BACK during
    // a run is HOME - the task moves to the back (moveTaskToBack), onPause sends HOME to the game
    // as for any other leaving, and the app comes back through the recents list or am start into
    // the paused run. The run ends from the in-game menu (see check), by the
    // recents list's swipe (onDestroy: stop(), END ok) or when it has ended already (BACK then
    // finishes as usual). API 33+ delivers BACK to an
    // OnBackInvokedCallback registered on the activity's dispatcher, and only when the manifest
    // opts in (android:enableOnBackInvokedCallback="true"; false makes the system ignore it,
    // docs/reference/Predictive back - Android Developers.txt); before 33 onBackPressed gets it.
    private void back() {
        if (!started && launcher != null && launcher.visible() && launcher.goBack()) return;
        if (started && running(run)) {
            Log.i(TAG, "back: the run goes on, the task moves to the back (as HOME)");
            moveTaskToBack(true);
        } else {
            Log.i(TAG, "back: no run, the activity finishes");
            finish();
        }
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        back();
    }

    // The RG DS's buttons and d-pad go to the guest (Input.java); others to Android.
    // Every other key is logged once (which code does the RG DS's Back/Home key send?).
    // The volume keys are the app's: STREAM_MUSIC is stepped with flags 0 (no FLAG_SHOW_UI), so
    // SystemUI's panel does not draw over the game (Volume.java has the measurement). Their press
    // and release are both consumed, so the pair stays together; key chords with them
    // (screenshot, accessibility) are taken by the system before the app sees the keys.
    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (Input.bit(e.getKeyCode()) == 0 && e.getAction() == KeyEvent.ACTION_DOWN
                && e.getRepeatCount() == 0) {
            Log.i(TAG, "key: " + KeyEvent.keyCodeToString(e.getKeyCode()) + " down, device "
                       + e.getDeviceId());
        }
        if (Volume.isVolumeKey(e.getKeyCode())) {
            final int s = volume.step(e.getKeyCode(), e.getAction(), e.getRepeatCount(),
                                      e.getEventTime());
            if (s != 0) stepVolume(s, e.getDownTime());
            return true;
        }
        if (launcher != null && launcher.visible()) return launcher.key(e) || super.dispatchKeyEvent(e);
        if (importing) return importKey(e) || super.dispatchKeyEvent(e);
        return Input.key(e) || super.dispatchKeyEvent(e);
    }

    // Item 144: on the import screen the gamepad moves the focus (the d-pad, as Android does) and
    // A presses the focused button; the game's buttons reach no guest (none runs yet).
    private boolean importKey(KeyEvent e) {
        if (e.getKeyCode() != KeyEvent.KEYCODE_BUTTON_A) return false;
        if (e.getAction() == KeyEvent.ACTION_UP) {
            final View f = getCurrentFocus();
            // Only a button: a focused container (a ScrollView, a clickable background) ignores
            // the click, and A then did nothing (RG DS, 2026-12-05).
            if (f instanceof Button) f.performClick();
            else if (importDefault != null) importDefault.performClick();
        }
        return true;
    }

    private final Volume volume = new Volume();
    // AudioManager's calls are binder calls of 40-90 ms each on the RG DS (key line to volume
    // line in build/logs/r142/devfix1.txt); off the UI thread, they do not hold back the game's
    // buttons (Input.key), which arrive on the UI thread.
    private HandlerThread volumeThread;
    private Handler volumeHandler;
    // The down time of the press whose refused step last asked with the panel; read and written on
    // the volume thread only.
    private long lastAskedDown = Long.MIN_VALUE;

    private void stepVolume(int s, long downTime) {
        final AudioManager am = getSystemService(AudioManager.class);
        if (am == null) return;
        if (volumeHandler == null) {
            volumeThread = new HandlerThread("volume");
            volumeThread.start();
            volumeHandler = new Handler(volumeThread.getLooper());
        }
        volumeHandler.post(() -> {
            final int m = AudioManager.STREAM_MUSIC;
            final int before = am.getStreamVolume(m);
            am.adjustStreamVolume(m, s > 0 ? AudioManager.ADJUST_RAISE : AudioManager.ADJUST_LOWER,
                                  0);
            final int after = am.getStreamVolume(m);
            final int max = am.getStreamMaxVolume(m);
            if (Volume.refused(s, before, after, max)) {
                if (Volume.askWithPanel(downTime, lastAskedDown)) {
                    lastAskedDown = downTime;
                    Log.i(TAG, "volume: music " + after + "/" + max
                               + " up refused (safe level?), asked again with the panel");
                    am.adjustStreamVolume(m, AudioManager.ADJUST_RAISE, AudioManager.FLAG_SHOW_UI);
                    return;
                }
                Log.i(TAG, "volume: music " + after + "/" + max
                           + " up refused (safe level?), this press asked already");
                return;
            }
            Log.i(TAG, "volume: music " + after + "/" + max + " (" + (s > 0 ? "up" : "down")
                       + ", no panel)");
        });
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (launcher != null && launcher.visible()) return launcher.motion(e) || super.dispatchGenericMotionEvent(e);
        return Input.motion(e) || super.dispatchGenericMotionEvent(e);
    }

    // Item 146: once the window has lost the focus (a system panel, another activity, HOME) its
    // key-up events go elsewhere, so the game's held buttons are released here
    // (docs/reference/Activity.onWindowFocusChanged - Android Developers.txt: the callback fires
    // when the window "gains or loses focus", independently of onPause).
    @Override
    public void onWindowFocusChanged(boolean has) {
        super.onWindowFocusChanged(has);
        if (!has) Input.focusLost();
    }

    // singleTop can deliver the new intent before onResume. Keep an active run
    // and its options. Once the guest has ended, recreate with the new options.
    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        if (started && running(run)) {
            Log.i(TAG, "new intent while the run goes on: ignored (the run resumes when shown)");
            return;
        }
        Log.i(TAG, "new intent after the run: the activity starts again with it");
        setIntent(i);
        recreate();
    }

    @Override
    protected void onDestroy() {
        poll.removeCallbacks(batteryStatus);
        poll.removeCallbacks(check);
        poll.removeCallbacks(hideNote);
        poll.removeCallbacks(importPoll);
        cancelImport();
        if (started) {
            String warning = stop(run);
            scanScreenshots();
            if (warning != null)
                android.widget.Toast.makeText(getApplicationContext(), warning,
                        android.widget.Toast.LENGTH_LONG).show();
        }
        if (presentation != null && launcher != null) launcher.hide();
        if (presentation != null) presentation.dismiss();
        if (volumeThread != null) volumeThread.quitSafely();
        super.onDestroy();
    }
}
