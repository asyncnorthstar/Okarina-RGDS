package dev.okarina.app;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.attribute.BasicFileAttributes;
import java.nio.file.attribute.FileTime;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;

// The guest requires files/game. Only swap a fully stamped import into
// that location. Shared saves and states never enter this directory.
final class GameStore {
    // Keep this only for the current import. A remembered filename is never
    // enough to authorize removal after a rescan or a card swap.
    static final class Original {
        final File file;
        private final BasicFileAttributes before;
        private final byte[] fingerprint;
        private final FileTime changed;

        private Original(File file, BasicFileAttributes before) throws IOException {
            this.file = file;
            this.before = before;
            changed = changeTime(file);
            fingerprint = digest();
        }

        // Run on the import worker. Native validation only reads selected
        // regions, but removal would discard every byte of the file.
        static Original capture(File file) {
            try {
                BasicFileAttributes attrs = Files.readAttributes(file.toPath(),
                        BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS);
                if (attrs.isRegularFile() && attrs.fileKey() != null) {
                    Original source = new Original(file, attrs);
                    if (source.unchanged()) return source;
                }
            } catch (IOException | SecurityException | UnsupportedOperationException ignored) {
                // Import can still proceed without offering deletion.
            }
            return null;
        }

        long size() { return before.size(); }

        // An edit to an already hashed block can restore mtime. Where the
        // provider exposes Unix ctime, check it across each full read too.
        private static FileTime changeTime(File file) throws IOException {
            try {
                return (FileTime) Files.getAttribute(file.toPath(), "unix:ctime", LinkOption.NOFOLLOW_LINKS);
            } catch (UnsupportedOperationException | IllegalArgumentException unsupported) {
                return null;
            }
        }

        boolean unchanged() {
            try {
                return matches(changed);
            } catch (IOException | SecurityException | UnsupportedOperationException e) {
                return false;
            }
        }

        private boolean matches(FileTime start) throws IOException {
            if (start != null && !start.equals(changeTime(file))) return false;
            BasicFileAttributes now = Files.readAttributes(file.toPath(),
                    BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS);
            return now.isRegularFile() && before.fileKey().equals(now.fileKey())
                    && size() == now.size() && before.lastModifiedTime().equals(now.lastModifiedTime());
        }

        private byte[] digest() throws IOException {
            MessageDigest hash;
            try {
                hash = MessageDigest.getInstance("SHA-256");
            } catch (NoSuchAlgorithmException e) {
                throw new IOException(e);
            }
            byte[] buffer = new byte[128 * 1024];
            try (InputStream input = Files.newInputStream(file.toPath(), LinkOption.NOFOLLOW_LINKS)) {
                long remaining = size();
                while (remaining > 0) {
                    if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
                    int n = input.read(buffer, 0, (int) Math.min(remaining, buffer.length));
                    if (n <= 0) throw new IOException("Short ROM read");
                    hash.update(buffer, 0, n);
                    remaining -= n;
                }
                if (input.read() != -1) throw new IOException("ROM grew during verification");
            }
            return hash.digest();
        }

        interface Installation {
            boolean current() throws IOException;
        }

        boolean deleteIfUnchanged() {
            return deleteIfUnchanged(() -> true);
        }

        boolean deleteIfUnchanged(Installation installation) {
            try {
                if (!matches(null)) return false;
                FileTime start = changeTime(file);
                if (!MessageDigest.isEqual(fingerprint, digest()) || !installation.current()
                        || !matches(start) || Thread.currentThread().isInterrupted()) return false;
                Files.delete(file.toPath());
                return true;
            } catch (IOException | SecurityException | UnsupportedOperationException ignored) {
                return false;
            }
        }
    }

    final File files;
    private final File game, previous, card;
    final File staging;

    GameStore(File files) {
        this(files, null);
    }

    GameStore(File files, File card) {
        this.files = files;
        this.card = card;
        game = new File(files, "game");
        previous = new File(files, "game.previous");
        staging = new File(files, "game.next");
    }

    // A private link travels with the executable and stamp in the same
    // atomic rename. Only the large read-only RomFS lives on the card.
    // Never use a path read from the card to choose a file to overwrite.
    private File slot(int index) {
        return new File(card, "game-" + index);
    }

    private int activeSlot() throws IOException {
        Path link = new File(game, "romfs.bin").toPath();
        if (!Files.isSymbolicLink(link)) {
            if (!game.exists()) return -1;
            throw new IOException("Missing private SD installation link");
        }
        Path target = Files.readSymbolicLink(link);
        for (int i = 0; i < 2; i++)
            if (new File(slot(i), "romfs.bin").toPath().equals(target)) return i;
        throw new IOException("Installation belongs to another SD card");
    }

    File prepareData() throws IOException {
        if (card == null) return staging;
        File data = slot(activeSlot() == 0 ? 1 : 0);
        if (!data.isDirectory() && !data.mkdirs()) throw new IOException("Cannot create " + data);
        for (String file : new String[] {"romfs.bin", "romfs.bin.part"})
            Files.deleteIfExists(new File(data, file).toPath());
        Path link = new File(staging, "romfs.bin").toPath();
        Files.deleteIfExists(link);
        Files.createSymbolicLink(link, new File(data, "romfs.bin").toPath());
        return data;
    }

    void recover() throws IOException {
        if (previous.exists() && !game.exists() && !previous.renameTo(game))
            throw new IOException("Cannot restore " + game);
        if (card != null && game.isDirectory()) {
            int active = activeSlot();
            if (previous.isDirectory())
                Files.deleteIfExists(new File(slot(1 - active), "romfs.bin").toPath());
        }
        if (previous.isDirectory()) {
            for (String file : new String[] {"romfs.bin", "code.elf", "stamp", "stamp.tmp",
                                            "romfs.bin.part", "code.elf.part"})
                new File(previous, file).delete();
            if (!previous.delete()) throw new IOException("Cannot clean up " + previous);
        }
    }

    // The worker has finished but the UI thread may have been queued while
    // the player changed the selection. Only discard the inactive files.
    boolean publish(Original source) throws IOException {
        if (source != null && !source.unchanged()) {
            if (card != null)
                Files.deleteIfExists(new File(slot(activeSlot() == 0 ? 1 : 0), "romfs.bin").toPath());
            for (String file : new String[] {"stamp", "code.elf", "romfs.bin"})
                Files.deleteIfExists(new File(staging, file).toPath());
            return false;
        }
        publish();
        return true;
    }

    void publish() throws IOException {
        if (!new File(staging, "stamp").isFile()) throw new IOException("Missing import stamp");
        recover();
        if (game.exists() && !game.renameTo(previous)) throw new IOException("Cannot move " + game);
        if (!staging.renameTo(game)) {
            recover();
            throw new IOException("Cannot install " + game);
        }
        recover();
    }
}
