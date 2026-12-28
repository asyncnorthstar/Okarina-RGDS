package dev.okarina.builder;

import java.io.IOException;
import java.util.List;

final class ReinstallTest implements Reinstall.Backend {
    private static final String GAME = "dev.okarina.game";
    private String record;
    private boolean installed = true, failSave;
    private Reinstall.Session session = Reinstall.Session.WRITABLE;
    private int commits, abandons;

    @Override public void save(String value) throws IOException {
        if (failSave) throw new IOException("no space");
        record = value;
    }

    @Override public boolean installed() { return installed; }

    @Override public Reinstall.Session session(int id, String game) {
        return id == 17 && GAME.equals(game) ? session : Reinstall.Session.MISSING;
    }

    @Override public void commit(int id) {
        check(session(id, GAME) == Reinstall.Session.WRITABLE && !installed && restart().accepts(id, Reinstall.Phase.INSTALL));
        session = Reinstall.Session.IN_FLIGHT;
        commits++;
    }

    @Override public void abandon(int id) {
        check(session(id, GAME) == Reinstall.Session.WRITABLE);
        session = Reinstall.Session.MISSING;
        abandons++;
    }

    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    // Only the preferences record and the fake system installer survive.
    private Reinstall restart() {
        return Reinstall.restore(record, GAME);
    }

    private void start(boolean dialog) throws IOException {
        Reinstall.begin(this, 17, GAME);
        check(restart().accepts(17, Reinstall.Phase.UNINSTALL));
        if (dialog) restart().dialog(this);
        check(restart().accepts(17, dialog ? Reinstall.Phase.DELETE_DIALOG : Reinstall.Phase.UNINSTALL));
        check(!restart().accepts(18, restart().phase));
        check(Reinstall.restore(record, "other.game") == null);
    }

    private void removal(boolean dialog) throws IOException {
        start(dialog);
        installed = false;
        check(restart().reconcile(this) == Reinstall.Result.SUBMITTED);
        check(!restart().accepts(17, Reinstall.Phase.UNINSTALL));
        check(restart().reconcile(this) == Reinstall.Result.WAITING);
        check(restart().accepts(17, Reinstall.Phase.INSTALL));
        check(restart().reconcile(this) == Reinstall.Result.WAITING);
        check(commits == 1 && abandons == 0);
        session = Reinstall.Session.MISSING;
        check(restart().reconcile(this) == Reinstall.Result.RETRY);
        check(BuilderText.cancelled(installed, false).contains("not installed"));
        check(BuilderText.cancelled(installed, true).contains("nicht installiert"));
        installed = true;
        check(restart().reconcile(this) == Reinstall.Result.INSTALLED);
    }

    private void cancellation(boolean dialog) throws IOException {
        start(dialog);
        check(restart().reconcile(this) == Reinstall.Result.STILL_INSTALLED);
        restart().discard(this);
        check(commits == 0 && abandons == 1);
        check(BuilderText.cancelled(installed, false).contains("still installed"));
        check(BuilderText.cancelled(installed, true).contains("weiterhin installiert"));
    }

    public static void main(String[] args) throws IOException {
        for (boolean dialog : new boolean[]{false, true}) {
            new ReinstallTest().removal(dialog);
            new ReinstallTest().cancellation(dialog);
            ReinstallTest missing = new ReinstallTest();
            missing.start(dialog);
            missing.installed = false;
            missing.session = Reinstall.Session.MISSING;
            check(missing.restart().reconcile(missing) == Reinstall.Result.RETRY);
            check(missing.commits == 0);
        }
        Flow flow = new Flow();
        flow.report("WAITING_FOR_USER", "uninstall");
        flow.refresh(new Flow.Env(true, List.of("test.cci"), true, Flow.NEED_BYTES, false));
        flow.report("FAILED", "retry_install");
        check(flow.screen() == Flow.Screen.FAILED);
        check(flow.build() == Flow.Action.NONE && flow.screen() == Flow.Screen.READY);
        check(flow.build() == Flow.Action.START_BUILD);

        check(Reinstall.restore("invalid", GAME) == null);
        ReinstallTest unrelated = new ReinstallTest();
        unrelated.record = "18 " + GAME + " UNINSTALL";
        unrelated.installed = false;
        check(unrelated.restart().reconcile(unrelated) == Reinstall.Result.RETRY);
        unrelated.restart().discard(unrelated);
        check(unrelated.commits == 0 && unrelated.abandons == 0);
        ReinstallTest interrupted = new ReinstallTest();
        interrupted.installed = false;
        interrupted.record = "17 " + GAME + " INSTALL";
        check(interrupted.restart().reconcile(interrupted) == Reinstall.Result.SUBMITTED);
        ReinstallTest full = new ReinstallTest();
        full.failSave = true;
        try {
            full.start(false);
            throw new AssertionError();
        } catch (IOException expected) {
            check(full.record == null && full.commits == 0);
        }
        System.out.println("PASS reinstall");
    }
}
