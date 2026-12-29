// One request. Only the staged session survives Android's uninstall dialog.
package dev.okarina.builder;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.Arrays;

public abstract class Installer {
    public interface Session {
        int id();
        void commit() throws IOException;
        void abandon();
    }

    /** Android returns asynchronously. Consume a staged session at most once. */
    public static final class Pending {
        private Session session;

        private Pending(Session session) {
            this.session = session;
        }

        public synchronized int id() {
            return session.id();
        }

        public synchronized void cancel() {
            if (session == null) return;
            final Session staged = session;
            session = null;
            staged.abandon();
        }

        public synchronized void install() throws IOException {
            if (session == null) throw new IOException("the install session has already ended");
            try {
                session.commit();
                session = null;
            } finally {
                cancel();
            }
        }
    }

    protected abstract void checked(Dump.Prepared dump);
    protected abstract void refused(Dump.Result result);
    protected abstract void ask();
    protected abstract Session stage(Dump.Prepared dump) throws Exception;
    protected abstract void uninstall(Pending pending) throws Exception;

    public final void run(BuildRequest r, InstallDecision.Action action, File work) throws Exception {
        final boolean replace = action == InstallDecision.Action.REINSTALL_NEEDED;
        // A driver-supplied ELF and range are assertions about the selected dump.
        final Dump.Prepared dump = Dump.prepare(r.rom, work, r.id);
        if (!dump.result.ok()) {
            refused(dump.result);
            return;
        }
        if (r.elf != null && (r.romfsOffset != dump.result.romfsOffset
                || r.romfsSize != dump.result.romfsSize || !Arrays.equals(dump.elf, Files.readAllBytes(Paths.get(r.elf))))) {
            throw new ApkException("the supplied ELF or RomFS range does not match the dump");
        }
        checked(dump);
        if (replace && r.command == BuildRequest.Command.BUILD) {
            dump.unchanged(r.rom);
            ask();
            return;
        }

        final Pending pending = new Pending(stage(dump));
        try {
            dump.unchanged(r.rom);
            if (replace) uninstall(pending);
            else pending.install();
        } catch (Throwable t) {
            pending.cancel();
            throw t;
        }
    }
}
