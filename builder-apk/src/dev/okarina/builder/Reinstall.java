// The durable handoff between a staged APK, Android's two uninstall routes and commit.
package dev.okarina.builder;

import java.io.IOException;

public final class Reinstall {
    public enum Phase { UNINSTALL, DELETE_DIALOG, INSTALL }
    public enum Session { WRITABLE, IN_FLIGHT, MISSING }
    public enum Result { STILL_INSTALLED, SUBMITTED, WAITING, INSTALLED, RETRY }

    public interface Backend {
        void save(String record) throws IOException;
        boolean installed();
        Session session(int id, String game);
        void commit(int id) throws IOException;
        void abandon(int id);
    }

    public final int id;
    public final String game;
    public final Phase phase;

    private Reinstall(int id, String game, Phase phase) {
        this.id = id;
        this.game = game;
        this.phase = phase;
    }

    public static Reinstall begin(Backend backend, int id, String game) throws IOException {
        return new Reinstall(id, game, Phase.UNINSTALL).persist(backend);
    }

    private Reinstall persist(Backend backend) throws IOException {
        backend.save(id + " " + game + " " + phase.name());
        return this;
    }

    public Reinstall dialog(Backend backend) throws IOException {
        return new Reinstall(id, game, Phase.DELETE_DIALOG).persist(backend);
    }

    public static Reinstall restore(String record, String target) {
        if (record == null) return null;
        final String[] fields = record.split(" ", -1);
        if (fields.length != 3 || !target.equals(fields[1])) return null;
        try {
            int id = Integer.parseInt(fields[0]);
            return id < 0 ? null : new Reinstall(id, target, Phase.valueOf(fields[2]));
        } catch (IllegalArgumentException invalid) {
            return null;
        }
    }

    public boolean accepts(int session, Phase expected) {
        return id == session && phase == expected;
    }

    public void discard(Backend backend) {
        if (backend.session(id, game) == Session.WRITABLE) backend.abandon(id);
    }

    // Only resume an unsealed session owned by this builder. A crash between saving
    // INSTALL and commit leaves it writable. Once sealed, never submit it twice.
    public Result reconcile(Backend backend) throws IOException {
        if (backend.installed()) {
            return phase == Phase.INSTALL ? Result.INSTALLED : Result.STILL_INSTALLED;
        }
        final Session session = backend.session(id, game);
        if (session == Session.MISSING) return Result.RETRY;
        if (session == Session.IN_FLIGHT) return Result.WAITING;
        new Reinstall(id, game, Phase.INSTALL).persist(backend);
        backend.commit(id);
        return Result.SUBMITTED;
    }
}
