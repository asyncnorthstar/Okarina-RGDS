// The builder's work behind both of its faces: the screens
// (dev.okarina.app.BuilderScreen) and the adb driver (Drive) make the same BuildRequest and
// hand it here. One build at a time in the process; it builds the game from the player's dump with
// the core and streams it straight into a PackageInstaller session (spike S36: no intermediate
// file), and answers the installer's status intents, which come back to the activity that started
// the build (singleTop) and are passed to status().
// Every state goes to logcat as "builder: <STATE> ..." (tag OoT3DBuilder), to the builder's
// preferences (the last one) and to the driver. BuildEvents feeds the screen:
//   KEY made|reused sha256=<certificate fingerprint>
//   DECISION install|update|reinstall-needed game=<package>
//   NEEDS-STORAGE              the dump cannot be read without all files access: its switch is opened
//   NO-SPACE free=<bytes> need=<bytes>   less free space than a build needs (Flow.NEED_BYTES)
//   NEEDS-INSTALL-PERMISSION   "install unknown apps" is off: the system's switch is opened, and
//                              nothing is written - S36: a session committed without the grant
//                              ends "User rejected permissions" even after the switch is turned on
//   REINSTALL-NEEDED en=... de=...   (cmd build) the installed game has another signer; dump checked
//   UNINSTALLING               (cmd reinstall) replacement staged, Android asks
//   CHECKING rom=<path>        the dump's check runs (Dump)
//   CHECKED romfs=<offset>:<size> icon=dump|placeholder ms=<ms>
//   REFUSED <kind> <detail>    the dump failed its check (romcore's kind); nothing was built
//   BUILDING / SESSION written=<bytes> ms=<ms>
//   WAITING-FOR-USER install|uninstall ...   Android's dialog is up
//   INSTALLED <package> versionCode=<n> firstInstall=<ms> lastUpdate=<ms>
//   CANCELLED <what>           the player cancelled Android's install or uninstall dialog
//   FAILED <reason>            IGNORED <why>
package dev.okarina.builder.app;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.IntentSender;
import android.content.SharedPreferences;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.net.Uri;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.util.Log;

import dev.okarina.builder.BuildEvents;
import dev.okarina.builder.BuildRequest;
import dev.okarina.builder.BuilderText;
import dev.okarina.builder.Dump;
import dev.okarina.builder.Flow;
import dev.okarina.builder.GameApk;
import dev.okarina.builder.GameTarget;
import dev.okarina.builder.InstallDecision;
import dev.okarina.builder.Installer;
import dev.okarina.builder.PlayerKey;
import dev.okarina.builder.Reinstall;
import dev.okarina.builder.V2Signer;

import java.io.BufferedOutputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FilterOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.Arrays;

public final class Engine {
    static final String TAG = "OoT3DBuilder";
    static final String PREFS = "builder";
    static final String LAST_REQUEST = "lastRequest", LAST_STATE = "lastState";
    static final String ACTION_INSTALLED = "dev.okarina.builder.INSTALL_STATUS";
    static final String ACTION_UNINSTALLED = "dev.okarina.builder.UNINSTALL_STATUS";

    /** A state; its log word is the name with '-' for '_'. Flow.report takes the name. */
    public enum Ev {
        KEY, DECISION, NEEDS_STORAGE, NO_SPACE, NEEDS_INSTALL_PERMISSION, REINSTALL_NEEDED, UNINSTALLING,
        CHECKING, CHECKED, REFUSED, BUILDING, SESSION, WAITING_FOR_USER, INSTALLED, CANCELLED, FAILED, IGNORED
    }

    /** The adb driver observes the log without consuming screen transitions. */
    public interface Sink {
        void state(Ev ev, String rest);
    }

    private Engine() {}

    // One build at a time. Android owns the staged APK across process restarts.
    static final Object LOCK = new Object();
    static boolean busy;
    private static long activeRequest;
    private static final String INSTALL_REQUEST = "dev.okarina.builder.INSTALL_REQUEST";
    private static final String REINSTALL = "reinstall";
    private static final String SESSION_ID = "dev.okarina.builder.REINSTALL_SESSION";
    private static Reinstall polling;
    private static Sink sink;
    private static final BuildEvents EVENTS = new BuildEvents(new Handler(Looper.getMainLooper())::post);

    public static void attachScreen(BuildEvents.Screen screen) {
        EVENTS.attach(screen);
    }

    public static void detachScreen(BuildEvents.Screen screen) {
        EVENTS.detach(screen);
    }

    // The build's progress for the screens: its phase (Flow's words: checking, building, writing)
    // and how far, in per mille of the whole (check 0-500, the RomFS's CRC 500-600, the write
    // 600-1000: a rough split of the build, not measured per phase; display only).
    private static volatile String phase = "checking";
    private static volatile long written, size;

    public static void attach(Sink s) {
        synchronized (LOCK) {
            sink = s;
        }
    }

    public static void detach(Sink s) {
        synchronized (LOCK) {
            if (sink == s) sink = null;
        }
    }

    public static String phase() {
        return phase;
    }

    public static int permille() {
        switch (phase) {
            case "checking": {
                final long t = Dump.total();
                return t <= 0 ? 0 : (int) (500 * Math.min(1.0, Dump.done() / (double) t));
            }
            case "building":
                return 500;
            default: {
                final long s = size;
                return s <= 0 ? 600 : 600 + (int) (400 * Math.min(1.0, written / (double) s));
            }
        }
    }

    private static void state(Context c, Ev ev, String rest) {
        final String line = ev.name().replace('_', '-') + (rest.isEmpty() ? "" : " " + rest);
        Log.i(TAG, "builder: " + line);
        final SharedPreferences prefs = c.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        prefs.edit().putString(LAST_STATE, line).apply();
        final Sink s;
        synchronized (LOCK) {
            // A rejected request must not overwrite the running job's result.
            if (ev != Ev.IGNORED) EVENTS.publish(activeRequest, ev.name(), rest);
            s = sink;
        }
        if (s != null) s.state(ev, rest);
    }

    /**
     * Takes request r for a build if its number is above the last one run (BuildRequest.fresh) and
     * no build runs; the number is stored synchronously before the work starts, so a crash or a
     * kill mid-build never lets the same request run again. Then the work starts on its thread.
     */
    public static boolean start(Activity a, BuildRequest r) {
        final SharedPreferences p = a.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        synchronized (LOCK) {
            final long last = p.getLong(LAST_REQUEST, 0);
            final boolean stale = !BuildRequest.fresh(r.id, last);
            if (stale || busy || p.contains(REINSTALL)) {
                final String reason = "request " + r.id + (stale
                        ? ": not above the last one run (" + last + ")" : ": a build is running");
                state(a, Ev.IGNORED, reason);
                if (a instanceof BuildEvents.Screen) EVENTS.rejected(reason);
                return false;
            }
            if (!p.edit().remove(INSTALL_REQUEST).putLong(LAST_REQUEST, r.id).commit()) {
                state(a, Ev.FAILED, "request " + r.id + ": its number could not be stored");
                return false;
            }
            activeRequest = r.id;
            EVENTS.begin(r.id);
            busy = true;
        }
        work(a, () -> run(a, r));
        return true;
    }

    interface Job {
        void run() throws Exception;
    }

    private static void work(Activity a, Job job) {
        new Thread(() -> {
            try {
                job.run();
            } catch (Throwable t) {
                failed(a, t);
            }
        }, "builder").start();
    }

    private static void failed(Activity a, Throwable t) {
        Log.e(TAG, "builder: FAILED", t);
        state(a, Ev.FAILED, t.getClass().getSimpleName() + ": " + t.getMessage());
        done(a);
    }

    private static void done(Activity a) {
        synchronized (LOCK) {
            final AndroidInstaller installer = new AndroidInstaller(a);
            final Reinstall pending = installer.pending();
            try {
                if (pending != null) pending.discard(installer);
            } catch (RuntimeException e) {
                Log.w(TAG, "could not abandon reinstall session", e);
            } finally {
                installer.prefs.edit().remove(REINSTALL).remove(INSTALL_REQUEST).apply();
                polling = null;
                busy = false;
            }
        }
    }

    static boolean debuggable(Context c) {
        return (c.getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
    }

    /** The game package this builder builds (GameTarget, pinned by the builder's own flag). */
    public static String game(Context c) {
        return GameTarget.gamePackage(debuggable(c));
    }

    private static void run(Activity a, BuildRequest r) throws Exception {
        final String game = game(a);
        final PlayerKey key = PlayerKey.loadOrMake(new PlayerKey.FileStorage(a.getNoBackupFilesDir().toPath()),
                System.currentTimeMillis(), new SecureRandom());
        state(a, Ev.KEY, (key.made ? "made" : "reused") + " sha256=" + hex(MessageDigest.getInstance("SHA-256").digest(key.cert)));

        // Probe for the storage switch only. Installer validates the dump before either dialog.
        try (InputStream in = new FileInputStream(r.rom)) {
            in.read();
        } catch (IOException e) {
            if (!Environment.isExternalStorageManager()) {
                state(a, Ev.NEEDS_STORAGE, "the dump " + r.rom + " cannot be read without all files access;"
                        + " turn it on, then ask again");
                a.startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                        Uri.parse("package:" + a.getPackageName())));
                done(a);
                return;
            }
            throw e;
        }

        final byte[][] installed = signers(a, game);
        final InstallDecision.Action d = InstallDecision.decide(key.cert, installed);
        state(a, Ev.DECISION, d.name().toLowerCase().replace('_', '-') + " game=" + game);
        final long free = a.getFilesDir().getUsableSpace();
        if (free < Flow.NEED_BYTES) {
            state(a, Ev.NO_SPACE, "free=" + free + " need=" + Flow.NEED_BYTES);
            done(a);
            return;
        }
        if (!a.getPackageManager().canRequestPackageInstalls()) {
            state(a, Ev.NEEDS_INSTALL_PERMISSION, "allow \"install unknown apps\" for the builder, then ask again");
            a.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + a.getPackageName())));
            done(a);
            return;
        }
        final long t0 = System.nanoTime();
        if (r.elf == null || d == InstallDecision.Action.REINSTALL_NEEDED) {
            phase = "checking";
            state(a, Ev.CHECKING, "rom=" + r.rom);
        }
        new Installer() {
            @Override
            protected void checked(Dump.Prepared p) {
                state(a, Ev.CHECKED, "romfs=" + p.result.romfsOffset + ":" + p.result.romfsSize + " icon="
                        + (p.iconPng != null ? "dump" : "placeholder") + " ms=" + ms(t0));
            }

            @Override
            protected void refused(Dump.Result result) {
                state(a, Ev.REFUSED, result.kind + " " + result.detail);
                done(a);
            }

            @Override
            protected void ask() {
                state(a, Ev.REINSTALL_NEEDED, "en=" + InstallDecision.REINSTALL_EN + " de=" + InstallDecision.REINSTALL_DE);
                done(a);
            }

            @Override
            protected Session stage(Dump.Prepared dump) throws Exception {
                return build(a, r, game, key, dump, t0);
            }

            @Override
            protected void uninstall(Pending session) throws Exception {
                if (!a.getPackageManager().canRequestPackageInstalls() ||
                        !Arrays.deepEquals(installed, signers(a, game))) {
                    throw new IOException("install permission or installed game changed; try again");
                }
                Engine.uninstall(a, game, session);
            }
        }.run(r, d, new File(a.getCacheDir(), "dump"));
    }

    private static Installer.Session build(Activity a, BuildRequest r, String game, PlayerKey key,
                                           Dump.Prepared p, long t0) throws Exception {
        written = 0;
        size = 0;
        final byte[] template;
        try (InputStream in = a.getAssets().open("template.apk")) {
            template = readAll(in);
        }
        final GameApk apk;
        final long crcMs, planMs;
        phase = "building";
        state(a, Ev.BUILDING, "game=" + game + " rom=" + r.rom);
        if (p != null) {
            final long c0 = System.nanoTime();
            apk = Dump.plan(template, game, r.settings, r.rom, p, new V2Signer(key.key, key.cert));
            crcMs = ms(c0);
            planMs = 0;
        } else {
            final byte[] elf = Files.readAllBytes(Paths.get(r.elf));
            final GameApk.Source romfs = new GameApk.FileRange(r.rom, r.romfsOffset, r.romfsSize);
            final long crc = GameApk.crc32(romfs);
            crcMs = ms(t0);
            apk = GameApk.plan(template, game, r.settings, elf, romfs, crc, null, new V2Signer(key.key, key.cert));
            planMs = ms(t0) - crcMs;
        }

        final PackageInstaller pi = a.getPackageManager().getPackageInstaller();
        final PackageInstaller.SessionParams sp = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        sp.setAppPackageName(game);
        sp.setSize(apk.size());
        // An update by this builder (the update owner) goes through without a dialog; a first
        // install still asks once (S36, docs/reference/PackageInstaller.SessionParams - developer.android.com.txt).
        sp.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED);
        final int id = pi.createSession(sp);
        try (PackageInstaller.Session s = pi.openSession(id)) {
            phase = "writing";
            size = apk.size();
            final long w0 = System.nanoTime();
            try (OutputStream o = s.openWrite("base.apk", 0, apk.size())) {
                final BufferedOutputStream b = new BufferedOutputStream(new FilterOutputStream(o) {
                    @Override
                    public void write(byte[] buf, int off, int len) throws IOException {
                        out.write(buf, off, len);
                        written += len;
                    }
                }, 1 << 20);
                apk.write(b);
                b.flush();
                s.fsync(o);
            }
            state(a, Ev.SESSION, "written=" + apk.size() + " ms=" + ms(w0) + " (crc " + crcMs + " plan " + planMs
                    + ", build in all " + ms(t0) + ")");
        } catch (Throwable t) {
            pi.abandonSession(id);
            throw t;
        }

        return new Installer.Session() {
            @Override
            public int id() { return id; }

            @Override
            public void commit() throws IOException {
                // Bind a normal install to the originating job across process loss.
                if (!a.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
                        .putLong(INSTALL_REQUEST, r.id).commit())
                    throw new IOException("could not save install request");
                submit(pi, id, status(a, ACTION_INSTALLED, id, r.id));
            }

            @Override
            public void abandon() {
                pi.abandonSession(id);
            }
        };
    }

    private static void submit(PackageInstaller pi, int id, IntentSender receiver) throws IOException {
        try (PackageInstaller.Session session = pi.openSession(id)) {
            session.commit(receiver);
        }
    }

    private static IntentSender status(Activity a, String action, int id, long request) {
        final Intent intent = new Intent(a, a.getClass()).setAction(action);
        if (request > 0) intent.putExtra(INSTALL_REQUEST, request);
        else intent.putExtra(SESSION_ID, id);
        return PendingIntent.getActivity(a, id, intent,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_MUTABLE).getIntentSender();
    }

    /** Ignore late callbacks from a different session or an earlier phase. */
    public static boolean status(Activity a, Intent i) {
        final boolean install = ACTION_INSTALLED.equals(i.getAction());
        if (!install && !ACTION_UNINSTALLED.equals(i.getAction())) return false;
        final AndroidInstaller installer = new AndroidInstaller(a);
        final Reinstall pending = installer.pending();
        if (pending != null) {
            if (!pending.accepts(i.getIntExtra(SESSION_ID, -1),
                    install ? Reinstall.Phase.INSTALL : Reinstall.Phase.UNINSTALL)) return true;
        } else if (!install || i.hasExtra(SESSION_ID) || installer.prefs.contains(REINSTALL)
                || !BuildEvents.acceptsInstall(i.getLongExtra(INSTALL_REQUEST, 0),
                        installer.prefs.getLong(INSTALL_REQUEST, 0))) {
            return true;
        }
        synchronized (LOCK) {
            activeRequest = pending == null ? i.getLongExtra(INSTALL_REQUEST, 0)
                    : installer.prefs.getLong(LAST_REQUEST, 0);
            busy = true;
            polling = null;
        }
        try {
            if (install) installStatus(a, i);
            else uninstallStatus(a, i, installer, pending);
        } catch (IOException | RuntimeException e) {
            failed(a, e);
        }
        return true;
    }

    @SuppressWarnings("deprecation")  // getParcelableExtra(String, Class) is API 33, the same here
    private static void userAction(Activity a, Intent i, String what) {
        final Intent ui = i.getParcelableExtra(Intent.EXTRA_INTENT);
        state(a, Ev.WAITING_FOR_USER, what);
        if (ui == null) throw new IllegalStateException("missing " + what + " dialog");
        a.startActivity(ui);
    }

    private static void installStatus(Activity a, Intent i) {
        final int st = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        if (st == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            userAction(a, i, "install");
            return;
        }
        final String game = game(a);
        if (st == PackageInstaller.STATUS_SUCCESS) {
            try {
                final PackageInfo info = a.getPackageManager().getPackageInfo(game, 0);
                state(a, Ev.INSTALLED, game + " versionCode=" + info.getLongVersionCode() + " firstInstall="
                        + info.firstInstallTime + " lastUpdate=" + info.lastUpdateTime);
            } catch (PackageManager.NameNotFoundException e) {
                state(a, Ev.FAILED, "install reported success, but " + game + " is not installed");
            }
        } else if (st == PackageInstaller.STATUS_FAILURE_ABORTED) {
            // The player's Cancel on Android's Install dialog: STATUS_FAILURE_ABORTED, "The operation
            // failed because it was actively aborted" (docs/reference/PackageInstaller -
            // developer.android.com.txt); nothing was installed.
            state(a, Ev.CANCELLED, "install: " + game + (gameInstalled(a) ? " is installed" : " is not installed"));
        } else {
            state(a, Ev.FAILED, "install status " + st + ": " + i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
        }
        done(a);
    }

    // ---- the reinstall: uninstall, then commit the staged session ----

    private static final class AndroidInstaller implements Reinstall.Backend {
        final Activity activity;
        final PackageInstaller pi;
        final SharedPreferences prefs;

        AndroidInstaller(Activity a) {
            activity = a;
            pi = a.getPackageManager().getPackageInstaller();
            prefs = a.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        }

        Reinstall pending() {
            return Reinstall.restore(prefs.getString(REINSTALL, null), game(activity));
        }

        @Override public void save(String record) throws IOException {
            if (!prefs.edit().putString(REINSTALL, record).commit())
                throw new IOException("could not save reinstall session");
        }

        @Override public boolean installed() { return gameInstalled(activity); }

        @Override public Reinstall.Session session(int id, String game) {
            for (PackageInstaller.SessionInfo info : pi.getMySessions()) {
                if (id == info.getSessionId() && game.equals(info.getAppPackageName())) {
                    // ASSUMPTION: our fully written session can reopen until sealed or committed.
                    // A restart where both flags are false but openSession or commit rejects
                    // the staged session would disprove this. Report failure and offer a rebuild.
                    return info.isSealed() || info.isCommitted()
                            ? Reinstall.Session.IN_FLIGHT : Reinstall.Session.WRITABLE;
                }
            }
            return Reinstall.Session.MISSING;
        }

        @Override public void commit(int id) throws IOException {
            submit(pi, id, status(activity, ACTION_INSTALLED, id, 0));
        }
        @Override public void abandon(int id) { pi.abandonSession(id); }
    }

    private static void uninstall(Activity a, String game, Installer.Pending session) throws IOException {
        final AndroidInstaller installer = new AndroidInstaller(a);
        final Reinstall pending = Reinstall.begin(installer, session.id(), game);
        state(a, Ev.UNINSTALLING, game + " (the saves in " + BuilderText.FOLDER + "/saves stay)");
        try {
            installer.pi.uninstall(game, status(a, ACTION_UNINSTALLED, pending.id, 0));
        } catch (SecurityException e) {
            // A reinstalled builder may no longer be the installer of record.
            deleteDialog(a, installer, pending);
        }
    }

    private static void deleteDialog(Activity a, AndroidInstaller installer, Reinstall pending) throws IOException {
        pending.dialog(installer);
        a.startActivity(new Intent(Intent.ACTION_DELETE, Uri.parse("package:" + pending.game)));
        state(a, Ev.WAITING_FOR_USER, "uninstall (system dialog)");
    }

    private static void uninstallStatus(Activity a, Intent i, AndroidInstaller installer, Reinstall pending)
            throws IOException {
        final int st = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        if (st == PackageInstaller.STATUS_FAILURE_ABORTED) {
            state(a, Ev.CANCELLED, "uninstall: " + pending.game
                    + (installer.installed() ? " is still installed" : " is not installed"));
            done(a);
        } else if (st == PackageInstaller.STATUS_SUCCESS || !installer.installed()) {
            reconcile(a, installer, pending);
        } else if (installer.session(pending.id, pending.game) != Reinstall.Session.WRITABLE) {
            // A delayed callback must never prompt removal after the staged APK expired.
            throw new IOException("replacement unavailable; game still installed; try again");
        } else if (st == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            userAction(a, i, "uninstall");
        } else {
            deleteDialog(a, installer, pending);
        }
    }

    /** onResume can run behind Android's dialog. Only poll while the builder has focus. */
    public static void focused(Activity a) {
        final AndroidInstaller installer = new AndroidInstaller(a);
        final Reinstall pending;
        synchronized (LOCK) {
            if (!installer.prefs.contains(REINSTALL)) return;
            pending = installer.pending();
            if (pending == null) {
                failed(a, new IOException("invalid reinstall record; try again"));
                return;
            }
            // Live PackageInstaller requests have callbacks. The system delete dialog
            // has none. A new process must also handle a callback it missed.
            if (busy && polling == null && pending.phase != Reinstall.Phase.DELETE_DIALOG) return;
            activeRequest = installer.prefs.getLong(LAST_REQUEST, 0);
            busy = true;
            polling = pending;
        }
        state(a, Ev.WAITING_FOR_USER, pending.phase == Reinstall.Phase.INSTALL ? "install" : "uninstall");
        poll(a, installer, pending, 60);
    }

    private static void poll(Activity a, AndroidInstaller installer, Reinstall pending, int remaining) {
        // Each focus gain creates a fresh token. A callback or a replacement activity
        // invalidates the old poll, even if the session ID has not changed.
        synchronized (LOCK) { if (polling != pending) return; }
        if (!a.hasWindowFocus() || a.isFinishing() || a.isDestroyed()) return;
        try {
            // The uninstaller can finish shortly after its dialog closes.
            if (pending.phase != Reinstall.Phase.INSTALL && remaining > 0 && installer.installed()) {
                a.getWindow().getDecorView().postDelayed(
                        () -> poll(a, installer, pending, remaining - 1), 250);
                return;
            }
            reconcile(a, installer, pending);
        } catch (IOException | RuntimeException e) {
            failed(a, e);
        }
    }

    private static void reconcile(Activity a, AndroidInstaller installer, Reinstall pending) throws IOException {
        synchronized (LOCK) { polling = null; }
        switch (pending.reconcile(installer)) {
            case WAITING:
                // Keep the receiver's session ID until Android sends the result or
                // the session disappears. A missed callback must not strand the UI.
                synchronized (LOCK) { polling = pending; }
                a.getWindow().getDecorView().postDelayed(() -> poll(a, installer, pending, 0), 1000);
                return;
            case SUBMITTED:
                state(a, Ev.WAITING_FOR_USER, "install");
                return;
            case STILL_INSTALLED:
                state(a, Ev.CANCELLED, "uninstall: " + pending.game + " is still installed");
                break;
            case INSTALLED:
                state(a, Ev.INSTALLED, pending.game);
                break;
            case RETRY:
                state(a, Ev.FAILED, "retry_install");
                break;
        }
        done(a);
    }

    // ---- helpers ----

    /** Whether the game this builder builds is installed (any signer). */
    public static boolean gameInstalled(Context c) {
        return signers(c, game(c)) != null;
    }

    /** A number for the screens' next request: now, or above the last one run if the clock went back. */
    public static long nextRequestId(Context c) {
        return Math.max(System.currentTimeMillis(), c.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getLong(LAST_REQUEST, 0) + 1);
    }

    /** The installed game's signer certificates (DER), or null if it is not installed. */
    static byte[][] signers(Context c, String game) {
        try {
            final PackageInfo info = c.getPackageManager().getPackageInfo(game, PackageManager.GET_SIGNING_CERTIFICATES);
            if (info.signingInfo == null) return new byte[0][];
            final Signature[] s = info.signingInfo.getApkContentsSigners();
            final byte[][] der = new byte[s == null ? 0 : s.length][];
            for (int k = 0; k < der.length; k++) der[k] = s[k].toByteArray();
            return der;
        } catch (PackageManager.NameNotFoundException e) {
            return null;
        }
    }

    static long ms(long t0) {
        return (System.nanoTime() - t0) / 1000000;
    }

    static String hex(byte[] b) {
        final StringBuilder s = new StringBuilder();
        for (byte x : b) s.append(String.format("%02x", x & 0xff));
        return s.toString();
    }

    static byte[] readAll(InputStream in) throws IOException {
        final ByteArrayOutputStream b = new ByteArrayOutputStream();
        final byte[] buf = new byte[1 << 16];
        for (int n; (n = in.read(buf)) > 0; ) b.write(buf, 0, n);
        return b.toByteArray();
    }
}
